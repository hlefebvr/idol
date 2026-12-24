//
// Created by henri on 17.10.23.
//

#ifndef IDOL_IMPL_STRONGBRANCHING_H
#define IDOL_IMPL_STRONGBRANCHING_H

#include "VariableBranching.h"
#include "NodeScoreFunction.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/strong-branching/StrongBranchingPhase.h"
#include "MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/StrongBranching.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/NodeEvaluation.h"

namespace idol::BranchingRules {
    template<class NodeInfoT> class StrongBranching;
}

template<class NodeInfoT>
class idol::BranchingRules::StrongBranching : public VariableBranching<NodeInfoT> {
    std::unique_ptr<VariableBranching<NodeInfoT>> m_inner_variable_branching_rule;
    std::unique_ptr<NodeScoreFunction> m_score_function;
    std::list<StrongBranchingPhase> m_phases;
    std::list<std::pair<Var, std::vector<NodeProbeResult>>> m_probed_children;
    double m_probed_parent_bound = -Inf;

    std::vector<std::pair<Var, double>> sort_variables_by_score(const std::list<std::pair<Var, double>>& t_scores);

    std::list<Node<NodeInfoT>> make_nodes(const std::list<NodeInfoT*>& t_node_infos, const Node<NodeInfoT>& t_parent_node);

    StrongBranchingPhase& current_phase(const Node<NodeInfoT>& t_node);

    std::vector<NodeProbeResult> solve_nodes(StrongBranchingPhase& t_phase, std::list<Node<NodeInfoT>>& t_nodes);

    double compute_score(double t_parent_bound, std::list<Node<NodeInfoT>>& t_nodes);
public:
    explicit StrongBranching(const Optimizers::BranchAndBound<NodeInfoT>& t_parent,
                             std::list<Var> t_branching_candidates,
                             unsigned int t_max_n_variables,
                             NodeScoreFunction* t_score_function,
                             const std::list<StrongBranchingPhase>& t_phases);

    std::list<std::pair<Var, double>> scoring_function(const std::list<Var> &t_var, const Node<NodeInfoT> &t_node) override;

    std::list<NodeInfoT*> create_child_nodes_for_selected_variable(const Node<NodeInfoT>& t_node,
                                                                    const Var& t_var) override;
};

template<class NodeInfoT>
idol::BranchingRules::StrongBranching<NodeInfoT>::StrongBranching(
        const idol::Optimizers::BranchAndBound<NodeInfoT> &t_parent,
        std::list<Var> t_branching_candidates,
        unsigned int t_max_n_variables,
        NodeScoreFunction* t_score_function,
        const std::list<StrongBranchingPhase>& t_phases
        )
        : VariableBranching<NodeInfoT>(t_parent, std::move(t_branching_candidates)),
          m_inner_variable_branching_rule(new BranchingRules::MostInfeasible<NodeInfoT>(t_parent, {})),
          m_score_function(t_score_function->clone()),
          m_phases(t_phases)
{

      // add last phase
      m_phases.emplace_back(
              StrongBranchingPhases::WithNodeOptimizer(),
              t_max_n_variables,
              std::numeric_limits<unsigned int>::max()
      );
}

template<class NodeInfoT>
std::list<std::pair<idol::Var, double>>
idol::BranchingRules::StrongBranching<NodeInfoT>::scoring_function(const std::list<idol::Var> &t_variables,
                                                                   const Node<NodeInfoT> &t_node) {

    m_probed_children.clear();
    m_probed_parent_bound = -Inf;
    std::list<std::pair<Var, double>> result;

    auto& phase = current_phase(t_node);
    const auto scores = m_inner_variable_branching_rule->scoring_function(t_variables, t_node);
    const auto sorted_scores = sort_variables_by_score(scores);
    const unsigned int n_nodes_to_solve = std::min<unsigned int>(phase.max_n_variables(), sorted_scores.size());

    // The strong-branching score compares LP relaxation bounds (dual side),
    // not primal objective values; see compute_score.
    const double parent_bound = t_node.info().best_bound();

    for (unsigned int k = 0 ; k < n_nodes_to_solve ; ++k) {

        const auto branching_candidate = sorted_scores[k].first;

        auto node_infos = m_inner_variable_branching_rule->create_child_nodes_for_selected_variable(t_node, branching_candidate);
        auto nodes = make_nodes(node_infos, t_node);

        auto probes = solve_nodes(phase, nodes);
        if (probes.size() == 2 && probes[0].certified_lower_bound && probes[1].certified_lower_bound) {
            // Either branch covers the parent, so their minimum bounds its whole subtree.
            m_probed_parent_bound = std::max(m_probed_parent_bound,
                                             std::min(*probes[0].certified_lower_bound,
                                                      *probes[1].certified_lower_bound));
        }
        m_probed_children.emplace_back(branching_candidate, std::move(probes));

        result.emplace_back(branching_candidate, compute_score(parent_bound, nodes));

    }

    return result;
}

template<class NodeInfoT>
std::list<NodeInfoT*> idol::BranchingRules::StrongBranching<NodeInfoT>::create_child_nodes_for_selected_variable(
        const Node<NodeInfoT>& t_node, const Var& t_var) {
    auto children = VariableBranching<NodeInfoT>::create_child_nodes_for_selected_variable(t_node, t_var);

    if (!is_neg_inf(m_probed_parent_bound)) {
        for (auto* child : children) {
            apply_node_probe_result(*child, NodeProbeResult{ m_probed_parent_bound, std::nullopt, false });
        }
    }

    for (const auto& [candidate, probes] : m_probed_children) {
        if (candidate.id() != t_var.id()) { continue; }
        auto child = children.begin();
        for (const auto& probe : probes) {
            if (child == children.end()) { break; }
            apply_node_probe_result(**child, probe);
            ++child;
        }
        break;
    }

    m_probed_children.clear();
    m_probed_parent_bound = -Inf;
    return children;
}

template<class NodeInfoT>
std::vector<std::pair<idol::Var, double>> idol::BranchingRules::StrongBranching<NodeInfoT>::sort_variables_by_score(
        const std::list<std::pair<Var, double>> &t_scores) {

    std::vector<std::pair<Var, double>> result;
    result.reserve(t_scores.size());

    std::copy(t_scores.begin(), t_scores.end(), std::back_inserter(result));

    std::sort(result.begin(), result.end(), [](const auto& t_a, const auto& t_b) {
        return t_a.second > t_b.second;
    });

    return result;
}
template<class NodeInfoT>
std::list<idol::Node<NodeInfoT>>
idol::BranchingRules::StrongBranching<NodeInfoT>::make_nodes(const std::list<NodeInfoT*>& t_node_infos,
                                                             const Node<NodeInfoT>& t_parent_node) {

    std::list<idol::Node<NodeInfoT>> result;

    const unsigned int id = t_parent_node.id();

    for (auto* info : t_node_infos) {
        result.emplace_back(info, id, t_parent_node);
    }

    return result;
}

template<class NodeInfoT>
std::vector<idol::NodeProbeResult> idol::BranchingRules::StrongBranching<NodeInfoT>::solve_nodes(
        StrongBranchingPhase& t_phase, std::list<Node<NodeInfoT>>& t_nodes) {

    auto& branch_and_bound = const_cast<Optimizers::BranchAndBound<NodeInfoT>&>(this->parent());
    const unsigned int relaxation_id = branch_and_bound.current_relaxation_id();
    auto& optimizer = const_cast<Optimizer&>(branch_and_bound.relaxation().optimizer());
    std::vector<NodeProbeResult> results;
    results.reserve(t_nodes.size());

    for (auto& node : t_nodes) {

        t_phase.type().build(optimizer);

        try {
            branch_and_bound.solve(node, relaxation_id);
            results.emplace_back(node_probe_result(branch_and_bound.relaxation()));
        } catch (...) {
            t_phase.type().clean(optimizer);
            throw;
        }

        t_phase.type().clean(optimizer);
    }

    return results;

}

template<class NodeInfoT>
double idol::BranchingRules::StrongBranching<NodeInfoT>::compute_score(double t_parent_bound,
                                                                       std::list<Node<NodeInfoT>>& t_nodes) {

    if (t_nodes.size() != 2) {
        throw Exception("Strong branching expected two nodes, got " + std::to_string(t_nodes.size()) + ".");
    }

    // The gain of a trial branch is its LP-relaxation lower bound minus the
    // parent's. Use best_bound() rather than best_obj(): best_obj() is a
    // primal value (possibly from an iterate under an iteration limit),
    // whereas best_bound() is a valid dual bound even for an incomplete LP.
    // An infeasible trial is treated as an infinite gain since that branch
    // is fathomed.
    const auto bound_of = [](const NodeInfoT& t_info) {
        return t_info.status() == Infeasible ? Inf : t_info.best_bound();
    };

    const double left_bound  = bound_of(t_nodes.front().info());
    const double right_bound = bound_of(t_nodes.back().info());

    return m_score_function->operator()(
            left_bound  - t_parent_bound,
            right_bound - t_parent_bound);

}

template<class NodeInfoT>
idol::StrongBranchingPhase &
idol::BranchingRules::StrongBranching<NodeInfoT>::current_phase(const idol::Node<NodeInfoT> &t_node) {

    const unsigned int level = t_node.level();

    for (auto& phase : m_phases) {
        if (level <= phase.max_depth()) {
            return phase;
        }
    }

    throw Exception("Could not infer strong branching phase.");
}


#endif //IDOL_IMPL_STRONGBRANCHING_H
