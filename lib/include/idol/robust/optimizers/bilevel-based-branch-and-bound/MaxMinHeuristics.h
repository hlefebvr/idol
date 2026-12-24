//
// Created by henri on 16.12.26.
//

#ifndef IDOL_ROBUST_MAXMIN_HEURISTICS_H
#define IDOL_ROBUST_MAXMIN_HEURISTICS_H

#include <algorithm>
#include <list>
#include <memory>
#include "MaxMinBranching.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallbackFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallback.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/mixed-integer/modeling/constraints/TempCtr.h"

namespace idol::Robust::MaxMin {
    class FirstStageEvaluator;
    class ConsensusHeuristic;
    class FixedFirstStageHeuristic;
    class RoundingHeuristic;
}

/**
 * Evaluates first-stage decisions of a branch-and-bound with the max-min relaxation: the relaxation of a copy of the
 * node with the first-stage variables fixed. With x fixed, the max-min relaxation is the robust value of x, and it is
 * infeasible if x has no recourse in some scenario. A robust feasible x is submitted with its robust value.
 */
class idol::Robust::MaxMin::FirstStageEvaluator : public BranchAndBoundCallback<NodeInfo> {
    std::list<PrimalPoint> m_evaluated;
protected:
    [[nodiscard]] const Optimizers::Robust::MaxMinRelaxation& max_min_relaxation() const {
        return this->relaxation().optimizer().template as<Optimizers::Robust::MaxMinRelaxation>();
    }

    /** Evaluates x (once), and submits it if it is robust feasible. */
    void evaluate(const PrimalPoint& t_first_stage) {

        const auto& first_stage_variables = max_min_relaxation().first_stage_variables();
        const double tol_integer = this->relaxation().optimizer().get_tol_integer();

        for (const auto& evaluated : m_evaluated) {
            bool same = true;
            for (const auto& var : first_stage_variables) {
                if (std::abs(evaluated.get(var) - t_first_stage.get(var)) > tol_integer) { same = false; break; }
            }
            if (same) { return; }
        }
        m_evaluated.push_back(t_first_stage);

        PrimalPoint rounded;
        auto fixed = this->relaxation().copy();
        for (const auto& var : first_stage_variables) {
            const double value = std::round(t_first_stage.get(var));
            rounded.set(var, value);
            fixed.set_var_lb(var, value);
            fixed.set_var_ub(var, value);
        }
        fixed.optimizer().set_param_time_limit(this->original_model().optimizer().get_remaining_time());
        fixed.optimize();

        // Optimal: the relaxation is solved, and its value (an upper bound within the tolerances) is the robust value.
        if (fixed.get_status() != Optimal) {
            return;
        }

        auto* info = new NodeInfo();
        info->set_first_stage_solution({ first_stage_variables.begin(), first_stage_variables.end() }, rounded, fixed.get_best_obj());
        this->submit_heuristic_solution(info);
    }
};

/**
 * Candidate first-stage decisions by a consensus problem: the decision of the node closest (in normalized L1 distance)
 * to the branching point that has a recourse in at most max_scenarios scenarios of the uncertainty set, met as worst
 * cases of the relaxation (the last one first, then by largest Hamming distance to the chosen ones). The candidate is
 * evaluated exactly (FirstStageEvaluator); the consensus problem itself proves nothing but its own infeasibility.
 */
class idol::Robust::MaxMin::ConsensusHeuristic : public BranchAndBoundCallbackFactory<NodeInfo> {
    std::unique_ptr<OptimizerFactory> m_optimizer_factory;
    unsigned int m_max_scenarios = 7;
public:
    ConsensusHeuristic() = default;

    ConsensusHeuristic(const ConsensusHeuristic& t_src)
        : m_optimizer_factory(t_src.m_optimizer_factory ? t_src.m_optimizer_factory->clone() : nullptr),
          m_max_scenarios(t_src.m_max_scenarios) {}

    ConsensusHeuristic& with_optimizer(const OptimizerFactory& t_optimizer) {
        if (m_optimizer_factory) {
            throw Exception("An optimizer for the consensus problem has already been configured.");
        }
        m_optimizer_factory.reset(t_optimizer.clone());
        return *this;
    }

    ConsensusHeuristic& with_max_scenarios(unsigned int t_value) {
        m_max_scenarios = t_value;
        return *this;
    }

    class Strategy : public FirstStageEvaluator {
        std::unique_ptr<OptimizerFactory> m_optimizer_factory;
        const unsigned int m_max_scenarios;
        std::list<PrimalPoint> m_pool;

        void add_to_pool(PrimalPoint t_scenario) {
            const auto& uncertainty_set = max_min_relaxation().description().uncertainty_set();
            for (auto it = m_pool.begin(); it != m_pool.end(); ++it) {
                bool same = true;
                for (const auto& var : uncertainty_set.vars()) {
                    if (std::abs(it->get(var) - t_scenario.get(var)) > .5) { same = false; break; }
                }
                if (same) { m_pool.erase(it); break; }
            }
            m_pool.push_front(std::move(t_scenario)); // the last worst case first
        }

        [[nodiscard]] std::vector<const PrimalPoint*> select_scenarios() const {
            const auto& uncertainty_set = max_min_relaxation().description().uncertainty_set();
            std::vector<const PrimalPoint*> result;
            if (m_pool.empty() || m_max_scenarios == 0) { return result; }
            result.push_back(&m_pool.front());
            while (result.size() < std::min<std::size_t>(m_max_scenarios, m_pool.size())) {
                const PrimalPoint* farthest = nullptr;
                double max_distance = -1.;
                for (const auto& scenario : m_pool) {
                    if (std::find(result.begin(), result.end(), &scenario) != result.end()) { continue; }
                    double distance = Inf;
                    for (const auto* chosen : result) {
                        double hamming = 0.;
                        for (const auto& var : uncertainty_set.vars()) { hamming += std::abs(scenario.get(var) - chosen->get(var)); }
                        distance = std::min(distance, hamming);
                    }
                    if (distance > max_distance) { max_distance = distance; farthest = &scenario; }
                }
                result.push_back(farthest);
            }
            return result;
        }

        // min sum_i a_i |x_i - x̄_i| over the decisions x of the node that have a recourse in every chosen scenario.
        std::optional<PrimalPoint> solve_consensus(const PrimalPoint& t_branching_point) {

            const auto& relaxation = max_min_relaxation();
            const auto& node_model = this->relaxation();
            const auto& original = this->original_model();
            const auto& stages = relaxation.bilevel_description();
            const auto& description = relaxation.description();

            if (description.uncertain_mat_coeffs().size() > 0) {
                return std::nullopt; // not supported by the consensus problem
            }

            Model consensus(original.env());
            AffExpr<Var> distance;
            for (const auto& x : relaxation.first_stage_variables()) {
                consensus.add(x, TempVar(node_model.get_var_lb(x), node_model.get_var_ub(x), node_model.get_var_type(x), 0., LinExpr<Ctr>()));
                const double width = original.get_var_ub(x) - original.get_var_lb(x);
                if (width <= 0.) { continue; }
                const auto t = consensus.add_var(0., Inf, Continuous, 0.);
                consensus.add_ctr(t >= x - t_branching_point.get(x));
                consensus.add_ctr(t >= t_branching_point.get(x) - x);
                distance += (1. / std::max(1., width)) * t;
            }
            consensus.set_obj_expr(std::move(distance));

            auto scenarios = select_scenarios();
            const PrimalPoint no_uncertainty;
            if (scenarios.empty()) { scenarios.push_back(&no_uncertainty); }

            for (const auto* scenario : scenarios) {
                // A copy of the recourse for this scenario; the first-stage decisions are shared.
                std::vector<std::optional<Var>> copies(original.vars().size());
                for (const auto& var : original.vars()) {
                    if (stages.is_upper(var)) { continue; }
                    copies[original.get_var_index(var)] = consensus.add_var(original.get_var_lb(var), original.get_var_ub(var), original.get_var_type(var), 0.);
                }
                for (const auto& ctr : original.ctrs()) {
                    LinExpr<Var> row;
                    for (const auto& [var, coefficient] : original.get_ctr_row(ctr)) {
                        row += coefficient * copies[original.get_var_index(var)].value_or(var);
                    }
                    const double rhs = original.get_ctr_rhs(ctr) + idol::evaluate(description.uncertain_rhs(ctr), *scenario);
                    consensus.add_ctr(TempCtr(std::move(row), original.get_ctr_type(ctr), rhs));
                }
            }

            consensus.use(*m_optimizer_factory);
            consensus.optimizer().set_param_time_limit(this->original_model().optimizer().get_remaining_time());
            consensus.optimize();

            const auto status = consensus.get_status();
            if (status != Optimal && status != Feasible) {
                return std::nullopt;
            }
            return save_primal(consensus);
        }
    protected:
        void operator()(CallbackEvent t_event) override {
            if (t_event != InvalidSolution) {
                return;
            }
            add_to_pool(max_min_relaxation().worst_case_scenario());
            const auto candidate = solve_consensus(this->node().info().primal_solution());
            if (candidate) {
                evaluate(*candidate);
            }
        }
    public:
        Strategy(const OptimizerFactory& t_optimizer, unsigned int t_max_scenarios)
            : m_optimizer_factory(t_optimizer.clone()), m_max_scenarios(t_max_scenarios) {}
    };

    BranchAndBoundCallback<NodeInfo>* operator()() override {
        if (!m_optimizer_factory) {
            throw Exception("No optimizer for the consensus problem was configured.");
        }
        return new Strategy(*m_optimizer_factory, m_max_scenarios);
    }

    [[nodiscard]] BranchAndBoundCallbackFactory<NodeInfo>* clone() const override { return new ConsensusHeuristic(*this); }
};

/**
 * Evaluates the first-stage decisions of the active cuts of each node. With objective uncertainty only (Kurtz et al.),
 * the constraints do not depend on u, and these decisions are robust feasible: their exact evaluation gives upper bounds.
 */
class idol::Robust::MaxMin::FixedFirstStageHeuristic : public BranchAndBoundCallbackFactory<NodeInfo> {
    unsigned int m_max_evaluations_per_node = 5;
public:
    FixedFirstStageHeuristic& with_max_evaluations_per_node(unsigned int t_value) {
        m_max_evaluations_per_node = t_value;
        return *this;
    }

    class Strategy : public FirstStageEvaluator {
        const unsigned int m_max_evaluations_per_node;
    protected:
        void operator()(CallbackEvent t_event) override {
            if (t_event != InvalidSolution) {
                return;
            }
            unsigned int n_evaluations = 0;
            for (const auto& cut : max_min_relaxation().first_stage_cuts()) {
                if (n_evaluations++ >= m_max_evaluations_per_node) { break; }
                evaluate(cut.scenario);
            }
        }
    public:
        explicit Strategy(unsigned int t_max_evaluations_per_node) : m_max_evaluations_per_node(t_max_evaluations_per_node) {}
    };

    BranchAndBoundCallback<NodeInfo>* operator()() override { return new Strategy(m_max_evaluations_per_node); }

    [[nodiscard]] BranchAndBoundCallbackFactory<NodeInfo>* clone() const override { return new FixedFirstStageHeuristic(*this); }
};

/**
 * Evaluates, at each node, the rounding of its branching point (the average of the first-stage decisions of the cuts),
 * as the rounding heuristic of Lefebvre, Malaguti and Monaci (2024).
 */
class idol::Robust::MaxMin::RoundingHeuristic : public BranchAndBoundCallbackFactory<NodeInfo> {
public:
    class Strategy : public FirstStageEvaluator {
    protected:
        void operator()(CallbackEvent t_event) override {
            if (t_event != InvalidSolution) {
                return;
            }
            evaluate(this->node().info().primal_solution());
        }
    };

    BranchAndBoundCallback<NodeInfo>* operator()() override { return new Strategy(); }

    [[nodiscard]] BranchAndBoundCallbackFactory<NodeInfo>* clone() const override { return new RoundingHeuristic(*this); }
};

#endif //IDOL_ROBUST_MAXMIN_HEURISTICS_H
