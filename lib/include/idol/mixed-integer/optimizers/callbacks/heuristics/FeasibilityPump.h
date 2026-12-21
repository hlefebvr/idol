#ifndef IDOL_FEASIBILITY_PUMP_H
#define IDOL_FEASIBILITY_PUMP_H

#include <algorithm>
#include <cmath>
#include <memory>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallbackFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallback.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/Optimizers_DantzigWolfeDecomposition.h"

namespace idol::Heuristics {

namespace impl {

inline void reuse_present_columns(const Model& t_source, Model& t_target, double t_tolerance) {
    const auto* source = dynamic_cast<const Optimizers::DantzigWolfeDecomposition*>(&t_source.optimizer());
    if (!source) { return; }
    auto* target = dynamic_cast<Optimizers::DantzigWolfeDecomposition*>(&t_target.optimizer());
    if (!target) { return; }

    const auto& source_formulation = source->formulation();
    auto& target_formulation = target->formulation();
    if (source_formulation.n_sub_problems() != target_formulation.n_sub_problems()) {
        throw Exception("Feasibility pump cannot reuse columns across different decompositions.");
    }

    for (unsigned int k = 0; k < source_formulation.n_sub_problems(); ++k) {
        const auto& sub_problem = target_formulation.sub_problem(k);
        for (const auto& [column, generator] : source_formulation.present_generators(k)) {
            bool compatible = true;
            for (const auto& var : sub_problem.vars()) {
                const double value = generator.get(var);
                if (generator.status() == Unbounded) {
                    // A fixed variable cannot move along a recession ray.
                    if (sub_problem.get_var_lb(var) == sub_problem.get_var_ub(var) &&
                        std::abs(value) > t_tolerance) { compatible = false; break; }
                } else if (value < sub_problem.get_var_lb(var) - t_tolerance ||
                           value > sub_problem.get_var_ub(var) + t_tolerance) {
                    compatible = false;
                    break;
                }
            }
            if (!compatible) { continue; }
            if (generator.status() == Unbounded) {
                if (target_formulation.is_recession_direction(generator, k)) {
                    target_formulation.generate_ray(k, generator);
                }
            } else {
                target_formulation.generate_column(k, generator);
            }
        }
    }
}

}

/**
 * Alternates rounding with L1 projection onto the node relaxation.
 * Integer targets are repaired by fixing them and solving the
 * node model with its configured optimizer. Only the outer search accepts points.
 */
template<class NodeInfoT = DefaultNodeInfo>
class FeasibilityPump : public BranchAndBoundCallbackFactory<NodeInfoT> {
    double m_time_limit = 5.;
    unsigned int m_max_rounds = 5;
    unsigned int m_frequency = 50;
    double m_node_time_budget_fraction = .05;
    bool m_skip_if_incumbent = false;
public:
    class Strategy : public BranchAndBoundCallback<NodeInfoT> {
        double m_time_limit;
        unsigned int m_max_rounds;
        unsigned int m_frequency;
        double m_node_time_budget_fraction;
        bool m_skip_if_incumbent;
        double m_node_time_used = 0.;
        bool m_root_attempted = false;

        using Target = std::vector<std::pair<Var, double>>;

        [[nodiscard]] Target round(const PrimalPoint& t_point) const {
            Target result;
            const auto& model = this->relaxation();
            for (const auto& var : model.vars()) {
                if (model.get_var_type(var) == Continuous) { continue; }
                const double value = t_point.get(var);
                if (!std::isfinite(value)) { return {}; }
                const double lower = std::ceil(model.get_var_lb(var));
                const double upper = std::floor(model.get_var_ub(var));
                if (lower > upper) { return {}; }
                result.emplace_back(var, std::clamp(std::round(value), lower, upper));
            }
            return result;
        }

        [[nodiscard]] bool solve(Model& t_model, double t_start_time, double t_call_limit) const {
            const double remaining = t_call_limit - (this->time().count() - t_start_time);
            if (remaining <= 0. || this->original_model().optimizer().get_remaining_time() <= 0.) {
                return false;
            }
            auto& optimizer = t_model.optimizer();
            const auto& parent = this->original_model().optimizer();
            with_nested_resource_limits(parent, optimizer, parent.get_param_thread_limit(), remaining,
                                        [&] { t_model.optimize(); });
            return (t_model.get_status() == Optimal || t_model.get_status() == Feasible) &&
                   t_model.get_n_solutions() > 0;
        }

        [[nodiscard]] std::unique_ptr<Model> make_model() const {
            auto result = std::unique_ptr<Model>(this->relaxation().clone());
            result->unuse();
            return result;
        }

        [[nodiscard]] bool repair(const Target& t_target, const OptimizerFactory& t_factory,
                                  double t_start_time, double t_call_limit) {
            auto model = make_model();
            for (const auto& [var, value] : t_target) {
                model->set_var_lb(var, value);
                model->set_var_ub(var, value);
            }
            model->use(t_factory);
            impl::reuse_present_columns(this->relaxation(), *model,
                                        this->original_model().optimizer().get_tol_feasibility());
            if (!solve(*model, t_start_time, t_call_limit)) { return false; }

            const double incumbent = this->best_obj();
            auto info = std::make_unique<NodeInfoT>();
            info->save(this->original_model(), *model);
            this->submit_heuristic_solution(info.release());
            return this->best_obj() < incumbent;
        }

        [[nodiscard]] std::optional<PrimalPoint> project(const Target& t_target,
                                                          const OptimizerFactory& t_factory,
                                                          double t_start_time,
                                                          double t_call_limit) const {
            auto model = make_model();
            LinExpr<Var> distance;
            for (const auto& [var, value] : t_target) {
                model->set_var_type(var, Continuous);
                // At a bound, the absolute distance is affine. This covers
                // binary targets without adding variables or rows to a CG master.
                if (value == model->get_var_lb(var)) {
                    distance.set(var, 1.);
                    continue;
                }
                if (value == model->get_var_ub(var)) {
                    distance.set(var, -1.);
                    continue;
                }
                const auto deviation = model->add_var(0., Inf, Continuous);
                model->add_ctr(var - deviation <= value);
                model->add_ctr(-var - deviation <= -value);
                distance.set(deviation, 1.);
            }
            model->set_obj_expr(QuadExpr<Var>(distance));
            model->use(t_factory);
            impl::reuse_present_columns(this->relaxation(), *model,
                                        this->original_model().optimizer().get_tol_feasibility());
            if (!solve(*model, t_start_time, t_call_limit)) { return std::nullopt; }
            return save_primal(*model);
        }

        void attempt(double t_call_limit) {
            const auto& relaxation = this->relaxation();
            auto target = round(save_primal(relaxation));
            if (target.empty()) { return; }
            const auto& factory = relaxation.optimizer_factory();
            const double start_time = this->time().count();
            std::vector<Target> visited;
            visited.push_back(target);
            for (unsigned int iteration = 0; iteration < m_max_rounds; ++iteration) {
                if (repair(target, factory, start_time, t_call_limit)) { return; }
                auto projected = project(target, factory, start_time, t_call_limit);
                if (!projected) { return; }
                target = round(*projected);
                if (target.empty()) { return; }

                const bool repeated = std::any_of(visited.begin(), visited.end(), [&](const Target& previous) {
                    return previous.size() == target.size() &&
                           std::equal(previous.begin(), previous.end(), target.begin(),
                                      [](const auto& a, const auto& b) { return a.second == b.second; });
                });
                if (repeated) {
                    // A deterministic flip breaks the common two-point cycle.
                    const unsigned int index = iteration % target.size();
                    auto& [var, value] = target[index];
                    const auto& node = this->relaxation();
                    if (value + 1. <= node.get_var_ub(var)) { value += 1.; }
                    else if (value - 1. >= node.get_var_lb(var)) { value -= 1.; }
                    else { return; }
                }
                visited.push_back(target);
            }
        }
        void initialize() override {
            m_root_attempted = false;
            m_node_time_used = 0.;
        }

        void operator()(CallbackEvent t_event) override {
            if (t_event != InvalidSolution || m_time_limit <= 0. || m_max_rounds == 0) { return; }
            const auto& parent = this->original_model().optimizer();
            if (parent.get_remaining_time() <= 0.) { return; }
            if (m_skip_if_incumbent && this->best_obj() < Inf) { return; }

            const bool root = this->node().level() == 0;
            if (root) {
                if (m_root_attempted) { return; }
                m_root_attempted = true;
            } else if (this->node_count() % m_frequency != 0) {
                return;
            }

            double call_limit = m_time_limit;
            if (!root) {
                const double outer_limit = parent.get_param_time_limit();
                if (m_node_time_budget_fraction == 0.) { return; }
                if (outer_limit < std::numeric_limits<double>::max()) {
                    call_limit = std::min(call_limit,
                        outer_limit * m_node_time_budget_fraction - m_node_time_used);
                }
            }
            if (call_limit <= 0.) { return; }

            const double start_time = this->time().count();
            attempt(call_limit);
            if (!root) { m_node_time_used += std::max(0., this->time().count() - start_time); }
        }
    public:
        Strategy(double t_time_limit, unsigned int t_max_rounds, unsigned int t_frequency,
                 double t_node_time_budget_fraction, bool t_skip_if_incumbent)
            : m_time_limit(t_time_limit), m_max_rounds(t_max_rounds), m_frequency(t_frequency),
              m_node_time_budget_fraction(t_node_time_budget_fraction),
              m_skip_if_incumbent(t_skip_if_incumbent) {}
    };

    FeasibilityPump& with_time_limit(double t_seconds) {
        m_time_limit = std::max(0., t_seconds);
        return *this;
    }

    FeasibilityPump& with_max_rounds(unsigned int t_rounds) {
        m_max_rounds = t_rounds;
        return *this;
    }

    FeasibilityPump& with_frequency(unsigned int t_frequency) {
        if (t_frequency == 0) { throw Exception("FeasibilityPump frequency must be positive."); }
        m_frequency = t_frequency;
        return *this;
    }

    FeasibilityPump& with_node_time_budget_fraction(double t_fraction) {
        if (!(t_fraction >= 0. && t_fraction <= 1.)) {
            throw Exception("FeasibilityPump node time budget fraction must be in [0, 1].");
        }
        m_node_time_budget_fraction = t_fraction;
        return *this;
    }

    FeasibilityPump& with_skip_if_incumbent(bool t_value) {
        m_skip_if_incumbent = t_value;
        return *this;
    }

    BranchAndBoundCallback<NodeInfoT>* operator()() override {
        return new Strategy(m_time_limit, m_max_rounds, m_frequency,
                            m_node_time_budget_fraction, m_skip_if_incumbent);
    }

    [[nodiscard]] BranchAndBoundCallbackFactory<NodeInfoT>* clone() const override {
        return new FeasibilityPump(*this);
    }
};

}

#endif // IDOL_FEASIBILITY_PUMP_H
