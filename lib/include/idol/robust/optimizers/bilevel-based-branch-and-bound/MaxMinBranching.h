//
// Created by henri on 16.12.26.
//

#ifndef IDOL_ROBUST_MAXMIN_BRANCHING_H
#define IDOL_ROBUST_MAXMIN_BRANCHING_H

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <deque>
#include <fstream>
#include <map>
#include <cmath>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <array>
#include <vector>
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/BranchingRule.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/BranchingRuleFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/Optimizers_BranchAndBound.h"
#include "Optimizers_MaxMinRelaxation.h"

namespace idol::Robust::MaxMin {
    enum class BranchMode { Centroid, MinimumExclusion, MaximumDiscrimination };
    class NodeInfo;
    class CutBranching;
    class ConvexCombination;
    class Centroid;
    class MinimumExclusion;
    class MaximumDiscrimination;
}

/**
 * The information of a node of a branch-and-bound with the max-min relaxation: the first-stage decisions of the node
 * (the recourse decisions depend on the uncertainty and have no value), and the first-stage decisions of the active
 * cuts of the node optimizer, with their dual values when the master problem is continuous.
 */
class idol::Robust::MaxMin::NodeInfo : public DefaultNodeInfo {
    std::vector<Var> m_first_stage_variables;
    std::vector<Optimizers::Robust::CutGenerationInterface::ActiveCut> m_cuts;
public:
    NodeInfo() = default;

    void save(const Model& t_original_formulation, const Model& t_model) override {

        const auto& relaxation = t_model.optimizer().as<Optimizers::Robust::MaxMinRelaxation>();
        const auto status = t_model.get_status();

        m_cuts.clear();
        m_first_stage_variables.assign(relaxation.first_stage_variables().begin(), relaxation.first_stage_variables().end());

        if (status != Optimal && status != Feasible) {
            DefaultNodeInfo::save(t_original_formulation, t_model);
            return;
        }

        // Only the first-stage decisions have a value.
        m_primal_solution = PrimalPoint();
        m_primal_solution.set_status(status);
        m_primal_solution.set_reason(t_model.get_reason());
        m_primal_solution.set_objective_value(t_model.get_best_obj());
        for (const auto& var : m_first_stage_variables) {
            m_primal_solution.set(var, t_model.get_var_primal(var));
        }
        m_best_bound = std::max(m_best_bound, t_model.get_best_bound());
        compute_sum_of_infeasibilities(t_original_formulation);

        m_cuts = relaxation.first_stage_cuts();
    }

    /** A solution given by its first-stage decisions and their robust value (e.g., for a heuristic). */
    void set_first_stage_solution(std::vector<Var> t_first_stage_variables, const PrimalPoint& t_values, double t_robust_value) {
        m_first_stage_variables = std::move(t_first_stage_variables);
        m_primal_solution = PrimalPoint();
        m_primal_solution.set_status(Feasible);
        m_primal_solution.set_reason(Proved);
        m_primal_solution.set_objective_value(t_robust_value);
        for (const auto& var : m_first_stage_variables) {
            m_primal_solution.set(var, t_values.get(var));
        }
    }

    [[nodiscard]] bool has_complete_solution() const override { return false; }

    [[nodiscard]] bool has_value(const Var& t_var) const override {
        return std::any_of(m_first_stage_variables.begin(), m_first_stage_variables.end(),
                           [&](const Var& t_first_stage_var) { return t_first_stage_var.id() == t_var.id(); });
    }

    [[nodiscard]] const std::vector<Optimizers::Robust::CutGenerationInterface::ActiveCut>& cuts() const { return m_cuts; }

    [[nodiscard]] const std::vector<Var>& first_stage_variables() const { return m_first_stage_variables; }

    [[nodiscard]] NodeInfo* clone() const override { return new NodeInfo(*this); }

    [[nodiscard]] NodeInfo* create_child() const override { return new NodeInfo(); }

    static DefaultNodeUpdator<NodeInfo>* create_updator(const Model& t_src_model, Model& t_relaxation) {
        return new DefaultNodeUpdator<NodeInfo>(t_src_model, t_relaxation);
    }
};

/**
 * Branching on a combination of the first-stage decisions of the active cuts of a node.
 *
 * A node is valid (its first-stage decision is certified robust optimal, with the relaxation value) when it is solved
 * and the cuts considered all share one first-stage decision. Otherwise, the rule branches on the combination
 * x̄ = sum_k w_k x^k: on the coordinate whose fractional part is closest to 1/2; if x̄ is integral (general-integer
 * decisions that disagree), on the coordinate of largest disagreement, at a threshold that leaves some cut on each side.
 */
class idol::Robust::MaxMin::CutBranching : public BranchingRule<NodeInfo> {
    const bool m_weighted_by_duals;
    const bool m_use_iis;

    // Adaptive use of IIS (TODO-Robust-IIS.txt, section 10): a rolling window of attempts with their time relative to
    // the solve time of the node and whether they were usable; IIS is switched off when too slow or rarely usable, and
    // probed every fifth eligible node while off.
    struct IISAttempt { double relative_time; bool is_usable; };
    bool m_iis_is_on = true;
    BranchMode m_mode = BranchMode::Centroid;
    std::string m_diagnostics_path;
    std::deque<IISAttempt> m_iis_window;
    unsigned int m_n_eligible_nodes = 0;
    std::map<unsigned int, std::vector<unsigned int>> m_iis_by_node;

    [[nodiscard]] static double median_relative_time(const std::deque<IISAttempt>& t_window) {
        std::vector<double> values;
        for (const auto& attempt : t_window) { values.push_back(attempt.relative_time); }
        std::sort(values.begin(), values.end());
        return values[values.size() / 2];
    }

    [[nodiscard]] static double usable_fraction(const std::deque<IISAttempt>& t_window) {
        double n = 0.;
        for (const auto& attempt : t_window) { n += attempt.is_usable; }
        return n / (double) t_window.size();
    }

    [[nodiscard]] bool share_first_stage(const Node<NodeInfo>& t_node, const std::vector<std::pair<double, const PrimalPoint*>>& t_cuts) const {
        const double tol_integer = this->parent().get_tol_integer();
        for (const auto& var : t_node.info().first_stage_variables()) {
            for (const auto& [weight, point] : t_cuts) {
                if (std::abs(point->get(var) - t_cuts.front().second->get(var)) > tol_integer) { return false; }
            }
        }
        return true;
    }

    void record_iis_attempt(IISAttempt t_attempt) {
        m_iis_window.push_back(t_attempt);
        if (m_iis_window.size() > 20) { m_iis_window.pop_front(); }
        if (m_iis_window.size() < 5) { return; }
        const double ratio = median_relative_time(m_iis_window), usable = usable_fraction(m_iis_window);
        if (m_iis_is_on && (ratio > .20 || usable < .25)) {
            m_iis_is_on = false;
            m_iis_window.clear();
        } else if (!m_iis_is_on && ratio < .10 && usable >= .50) {
            m_iis_is_on = true;
            m_iis_window.clear();
        }
    }

    [[nodiscard]] std::vector<std::pair<double, const PrimalPoint*>> weighted_cuts(const Node<NodeInfo>& t_node,
                                                                                    const std::vector<unsigned int>* t_subset = nullptr) const {
        const auto& all_cuts = t_node.info().cuts();
        std::vector<const Optimizers::Robust::CutGenerationInterface::ActiveCut*> cuts;
        if (t_subset) {
            for (const auto index : *t_subset) { cuts.push_back(&all_cuts.at(index)); }
        } else {
            for (const auto& cut : all_cuts) { cuts.push_back(&cut); }
        }
        std::vector<std::pair<double, const PrimalPoint*>> result;
        double sum = 0.;
        for (const auto* cut_ptr : cuts) {
            const auto& cut = *cut_ptr;
            double weight = 1.;
            if (m_weighted_by_duals) {
                if (!cut.dual) {
                    throw Exception("Branching on the convex combination requires the dual values of the cuts "
                                    "(a node optimizer with a continuous master problem).");
                }
                weight = std::abs(*cut.dual);
                if (weight <= Tolerance::Sparsity) { continue; }
            }
            result.emplace_back(weight, &cut.scenario);
            sum += weight;
        }
        for (auto& [weight, point] : result) { weight /= sum; }
        return result;
    }

    [[nodiscard]] std::optional<std::list<NodeInfo*>> multiway_children(const Node<NodeInfo>& t_node) const {
        if (m_mode == BranchMode::Centroid) { return std::nullopt; }

        const auto& variables = t_node.info().first_stage_variables();
        for (const auto& var : variables) {
            if (model().get_var_type(var) != Binary) {
                throw Exception("Multiway BBBB branching requires binary first-stage variables.");
            }
        }

        std::set<std::vector<int>> distinct;
        for (const auto& cut : t_node.info().cuts()) {
            std::vector<int> pattern;
            for (const auto& var : variables) {
                const double value = cut.scenario.get(var);
                const int rounded = (int) std::round(value);
                if (rounded < 0 || rounded > 1 || std::abs(value - rounded) > this->parent().get_tol_integer()) {
                    throw Exception("A BBBB active cut has a nonbinary first-stage value.");
                }
                pattern.push_back(rounded);
            }
            distinct.insert(std::move(pattern));
        }
        if (distinct.size() < 2) { return std::nullopt; }
        const std::vector<std::vector<int>> patterns(distinct.begin(), distinct.end());

        std::vector<unsigned int> candidates;
        for (unsigned int j = 0; j < variables.size(); ++j) {
            const int first = patterns.front()[j];
            if (std::any_of(patterns.begin(), patterns.end(), [&](const auto& p) { return p[j] != first; })) {
                candidates.push_back(j);
            }
        }

        std::list<NodeInfo*> result;
        if (m_mode == BranchMode::MinimumExclusion) {
            std::vector<std::pair<unsigned int, int>> fixings;
            std::vector<unsigned int> remaining(patterns.size());
            for (unsigned int h = 0; h < remaining.size(); ++h) { remaining[h] = h; }
            while (!remaining.empty() && fixings.size() < 3) {
                unsigned int best_excluded = 0;
                std::optional<std::pair<unsigned int, int>> best;
                for (const auto j : candidates) {
                    if (std::any_of(fixings.begin(), fixings.end(), [&](const auto& f) { return f.first == j; })) { continue; }
                    for (int value = 0; value <= 1; ++value) {
                        const auto excluded = (unsigned int) std::count_if(remaining.begin(), remaining.end(),
                            [&](unsigned int h) { return patterns[h][j] != value; });
                        if (excluded > best_excluded) { best_excluded = excluded; best = { j, value }; }
                    }
                }
                if (!best) { break; }
                fixings.push_back(*best);
                std::erase_if(remaining, [&](unsigned int h) { return patterns[h][best->first] != best->second; });
            }
            if (fixings.empty()) { return std::nullopt; }
            for (unsigned int i = 0; i < fixings.size(); ++i) {
                auto* child = t_node.info().create_child();
                for (unsigned int j = 0; j < i; ++j) {
                    const auto [index, value] = fixings[j];
                    child->add_branching_variable(variables[index], value == 0 ? LessOrEqual : GreaterOrEqual, value);
                }
                const auto [index, value] = fixings[i];
                const int opposite = 1 - value;
                child->add_branching_variable(variables[index], opposite == 0 ? LessOrEqual : GreaterOrEqual, opposite);
                result.push_back(child);
            }
            auto* final_child = t_node.info().create_child();
            for (const auto [index, value] : fixings) {
                final_child->add_branching_variable(variables[index], value == 0 ? LessOrEqual : GreaterOrEqual, value);
            }
            result.push_back(final_child);
        } else {
            if (candidates.size() < 2) { return std::nullopt; }
            std::size_t best_score = 0, best_max_group = patterns.size() + 1;
            std::optional<std::pair<unsigned int, unsigned int>> best_pair;
            std::array<std::size_t, 4> best_counts{};
            for (unsigned int a = 0; a < candidates.size(); ++a) {
                for (unsigned int b = a + 1; b < candidates.size(); ++b) {
                    std::array<std::size_t, 4> counts{};
                    for (const auto& pattern : patterns) {
                        ++counts[2 * pattern[candidates[a]] + pattern[candidates[b]]];
                    }
                    std::size_t score = 0;
                    for (const auto count : counts) { score += count * (patterns.size() - count); }
                    const auto max_group = *std::max_element(counts.begin(), counts.end());
                    if (!best_pair || score > best_score || (score == best_score && max_group < best_max_group)) {
                        best_score = score;
                        best_max_group = max_group;
                        best_pair = { candidates[a], candidates[b] };
                        best_counts = counts;
                    }
                }
            }
            std::array<unsigned int, 4> order{ 0, 1, 2, 3 };
            std::stable_sort(order.begin(), order.end(), [&](unsigned int a, unsigned int b) {
                return best_counts[a] > best_counts[b];
            });
            for (const auto assignment : order) {
                auto* child = t_node.info().create_child();
                const int first = (int) assignment / 2, second = (int) assignment % 2;
                child->add_branching_variable(variables[best_pair->first], first == 0 ? LessOrEqual : GreaterOrEqual, first);
                child->add_branching_variable(variables[best_pair->second], second == 0 ? LessOrEqual : GreaterOrEqual, second);
                result.push_back(child);
            }
        }
        return result;
    }
public:
    CutBranching(const Optimizers::BranchAndBound<NodeInfo>& t_parent, bool t_weighted_by_duals, bool t_use_iis = false,
                 std::string t_diagnostics_path = {}, BranchMode t_mode = BranchMode::Centroid)
        : BranchingRule<NodeInfo>(t_parent), m_weighted_by_duals(t_weighted_by_duals), m_use_iis(t_use_iis),
          m_mode(t_mode), m_diagnostics_path(std::move(t_diagnostics_path)) {}

    void initialize() override {
        m_iis_is_on = true;
        m_iis_window.clear();
        m_n_eligible_nodes = 0;
        m_iis_by_node.clear();
        if (!m_diagnostics_path.empty()) {
            std::ofstream out(m_diagnostics_path);
            if (!out) { throw Exception("Could not open BBBB branching diagnostics file."); }
            out << "event,node,parent,depth,variable,direction,parent_bound,node_bound,node_time,cut_balance,cut_count,fixings,rule,status\n";
        }
    }

    /** Computes an IIS of the cuts while the relaxation holds the solved node (the branching comes later). */
    void on_node_solved(const Node<NodeInfo>& t_node) override {

        if (!m_diagnostics_path.empty() && t_node.level() > 0) {
            const auto decisions = t_node.info().variable_branching_decisions();
            auto it = decisions.begin();
            if (it != decisions.end()) {
                std::ofstream out(m_diagnostics_path, std::ios::app);
                if (!out) { throw Exception("Could not write BBBB branching diagnostics file."); }
                std::ostringstream fixings;
                for (const auto& decision : decisions) {
                    fixings << decision.variable.id() << (decision.type == LessOrEqual ? "<=" : ">=")
                            << decision.bound << ';';
                }
                out << "child," << t_node.id() << ',' << t_node.parent().id() << ',' << t_node.level() << ','
                    << it->variable.id() << ',' << (it->type == LessOrEqual ? "lower" : "upper") << ','
                    << t_node.parent().info().best_bound() << ',' << t_node.info().best_bound() << ','
                    << this->parent().relaxation().optimizer().time().count() << ",,," << fixings.str() << ','
                    << ',' << t_node.info().status() << '\n';
            }
        }

        if (!m_use_iis || t_node.info().status() != Optimal || is_valid(t_node)) {
            return;
        }

        ++m_n_eligible_nodes;
        if (!m_iis_is_on && m_n_eligible_nodes % 5 != 0) {
            return;
        }

        const auto& relaxation = this->parent().relaxation();
        const double node_time = std::max(1e-3, relaxation.optimizer().time().count());
        const double time_limit = std::max(1e-2, std::min({ 5., .20 * this->parent().get_remaining_time(), .50 * node_time }));

        const auto start = std::chrono::steady_clock::now();
        const auto iis = relaxation.optimizer().as<Optimizers::Robust::MaxMinRelaxation>().compute_iis_of_cuts(time_limit);
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

        // Usable: some cuts whose first-stage decisions differ (otherwise, the average of all cuts is used).
        bool is_usable = iis.has_value() && !iis->empty();
        if (is_usable) {
            is_usable = !share_first_stage(t_node, weighted_cuts(t_node, &*iis));
        }
        record_iis_attempt({ elapsed / node_time, is_usable });

        if (is_usable) {
            m_iis_by_node[t_node.id()] = *iis;
        }
    }

    [[nodiscard]] bool iis_is_on() const { return m_iis_is_on; }

    [[nodiscard]] bool is_valid(const Node<NodeInfo>& t_node) override {

        if (t_node.info().status() != Optimal) {
            return false;
        }

        const auto cuts = weighted_cuts(t_node);
        if (cuts.empty()) {
            return false;
        }

        // Points are sparse: every first-stage variable is compared, including those at zero.
        const double tol_integer = this->parent().get_tol_integer();
        const auto& reference = *cuts.front().second;
        for (const auto& var : t_node.info().first_stage_variables()) {
            for (const auto& [weight, point] : cuts) {
                if (std::abs(point->get(var) - reference.get(var)) > tol_integer) {
                    return false;
                }
            }
        }

        return true;
    }

    [[nodiscard]] std::list<NodeInfo*> create_child_nodes(const Node<NodeInfo>& t_node) override {

        std::optional<std::vector<unsigned int>> iis;
        if (const auto it = m_iis_by_node.find(t_node.id()) ; it != m_iis_by_node.end()) {
            iis = std::move(it->second);
            m_iis_by_node.erase(it);
        }

        const auto cuts = weighted_cuts(t_node, iis ? &*iis : nullptr);
        if (cuts.empty()) {
            throw Exception("A node of the max-min relaxation has no cut to branch on.");
        }

        if (auto children = multiway_children(t_node)) {
            if (!m_diagnostics_path.empty()) {
                std::ofstream out(m_diagnostics_path, std::ios::app);
                if (!out) { throw Exception("Could not write BBBB branching diagnostics file."); }
                std::ostringstream fixings;
                for (const auto& decision : children->back()->variable_branching_decisions()) {
                    fixings << decision.variable.id() << (decision.type == LessOrEqual ? "<=" : ">=")
                            << decision.bound << ';';
                }
                out << "branch," << t_node.id() << ',' << t_node.id() << ',' << t_node.level() << ",,,"
                    << t_node.info().best_bound() << ",,,," << t_node.info().cuts().size() << ','
                    << fixings.str() << ',' << (m_mode == BranchMode::MinimumExclusion ? "meb" : "mdb") << ",\n";
            }
            return std::move(*children);
        }

        const double tol_integer = this->parent().get_tol_integer();

        std::optional<Var> selected;
        double threshold = 0.;
        double best_score = 0.;

        const auto& first_stage_variables = t_node.info().first_stage_variables();

        // A coordinate of the combination with a fractional part closest to 1/2.
        for (const auto& var : first_stage_variables) {
            double value = 0.;
            for (const auto& [weight, point] : cuts) { value += weight * point->get(var); }
            const double fractional_part = value - std::floor(value);
            const double score = std::min(fractional_part, 1. - fractional_part);
            if (score > tol_integer && score > best_score) {
                best_score = score;
                selected = var;
                threshold = std::floor(value);
            }
        }

        // An integral combination of different decisions: the coordinate of largest disagreement.
        if (!selected) {
            for (const auto& var : first_stage_variables) {
                double min = Inf, max = -Inf, value = 0.;
                for (const auto& [weight, point] : cuts) {
                    min = std::min(min, point->get(var));
                    max = std::max(max, point->get(var));
                    value += weight * point->get(var);
                }
                if (max - min > tol_integer && max - min > best_score) {
                    best_score = max - min;
                    selected = var;
                    // x <= b and x >= b + 1 each exclude some cut: min <= b < max.
                    threshold = std::min(std::max(std::floor(value + tol_integer), std::round(min)), std::round(max) - 1.);
                }
            }
        }

        if (!selected) {
            throw Exception("A node of the max-min relaxation has no first-stage decision to branch on.");
        }

        if (!m_diagnostics_path.empty()) {
            std::ofstream out(m_diagnostics_path, std::ios::app);
            if (!out) { throw Exception("Could not write BBBB branching diagnostics file."); }
            out << "branch," << t_node.id() << ',' << t_node.id() << ',' << t_node.level() << ',' << selected->id()
                << ",," << t_node.info().best_bound() << ",,," << best_score << ',' << cuts.size()
                << ",,centroid,\n";
        }

        auto* lower = t_node.info().create_child();
        lower->add_branching_variable(*selected, LessOrEqual, threshold);

        auto* upper = t_node.info().create_child();
        upper->add_branching_variable(*selected, GreaterOrEqual, threshold + 1.);

        return { lower, upper };
    }
};

/**
 * Branching on the convex combination of the generated points given by the duals of the cuts (Kurtz et al.), for a node
 * optimizer with a continuous master problem, e.g., objective uncertainty with a continuous uncertainty set. A node is
 * valid when the points with a positive weight share one first-stage decision.
 */
class idol::Robust::MaxMin::ConvexCombination : public BranchingRuleFactory<NodeInfo> {
public:
    BranchingRule<NodeInfo>* operator()(const Optimizers::BranchAndBound<NodeInfo>& t_parent) const override {
        return new CutBranching(t_parent, true);
    }

    [[nodiscard]] ConvexCombination* clone() const override { return new ConvexCombination(*this); }
};

/**
 * Branching on the average of the first-stage decisions of all the active cuts. A node is valid when all the active
 * cuts share one first-stage decision. With IIS (with_iis(true); it needs a master optimizer that computes IIS, e.g.,
 * Gurobi or Cplex), the average is over the cuts of an irreducible infeasible subsystem of the master problem with its
 * objective cut off above its value, when one is found in time and its cuts disagree; the use of IIS is switched off
 * adaptively when it is slow or rarely usable. IIS only changes the branching point, never a bound.
 */
class idol::Robust::MaxMin::Centroid : public BranchingRuleFactory<NodeInfo> {
    std::optional<bool> m_use_iis;
    std::string m_diagnostics_path;
public:
    Centroid& with_iis(bool t_value) {
        if (m_use_iis) {
            throw Exception("The use of IIS has already been configured.");
        }
        m_use_iis = t_value;
        return *this;
    }

    Centroid& with_diagnostics(std::string t_path) {
        m_diagnostics_path = std::move(t_path);
        return *this;
    }

    BranchingRule<NodeInfo>* operator()(const Optimizers::BranchAndBound<NodeInfo>& t_parent) const override {
        return new CutBranching(t_parent, false, m_use_iis.value_or(false), m_diagnostics_path);
    }

    [[nodiscard]] Centroid* clone() const override { return new Centroid(*this); }
};

/** Greedy multiway branching that excludes known first-stage patterns with up to three binary fixings. */
class idol::Robust::MaxMin::MinimumExclusion : public BranchingRuleFactory<NodeInfo> {
    std::string m_diagnostics_path;
public:
    MinimumExclusion& with_diagnostics(std::string t_path) {
        m_diagnostics_path = std::move(t_path);
        return *this;
    }

    BranchingRule<NodeInfo>* operator()(const Optimizers::BranchAndBound<NodeInfo>& t_parent) const override {
        return new CutBranching(t_parent, false, false, m_diagnostics_path, BranchMode::MinimumExclusion);
    }

    [[nodiscard]] MinimumExclusion* clone() const override { return new MinimumExclusion(*this); }
};

/** Two-variable multiway branching that maximizes pairwise discrimination of known first-stage patterns. */
class idol::Robust::MaxMin::MaximumDiscrimination : public BranchingRuleFactory<NodeInfo> {
    std::string m_diagnostics_path;
public:
    MaximumDiscrimination& with_diagnostics(std::string t_path) {
        m_diagnostics_path = std::move(t_path);
        return *this;
    }

    BranchingRule<NodeInfo>* operator()(const Optimizers::BranchAndBound<NodeInfo>& t_parent) const override {
        return new CutBranching(t_parent, false, false, m_diagnostics_path, BranchMode::MaximumDiscrimination);
    }

    [[nodiscard]] MaximumDiscrimination* clone() const override { return new MaximumDiscrimination(*this); }
};

#endif //IDOL_ROBUST_MAXMIN_BRANCHING_H
