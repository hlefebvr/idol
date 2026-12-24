//
// Created by henri on 22/03/23.
//

#ifndef IDOL_BESTESTIMATE_IMPL_H
#define IDOL_BESTESTIMATE_IMPL_H

#include "NodeSelectionRule.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeSet.h"
#include "idol/general/utils/exceptions/Exception.h"
#include <cmath>
#include <limits>
#include <optional>

namespace idol::NodeSelectionRules {
    template<class NodeT> class BestEstimate;
}

template<class NodeT>
class idol::NodeSelectionRules::BestEstimate : public NodeSelectionRule<NodeT> {
    std::optional<double> m_root_node_obj;
    std::optional<double> m_root_node_sum_of_infeasibilities;

    [[nodiscard]] bool has_root_statistics() const {
        return m_root_node_obj && m_root_node_sum_of_infeasibilities
               && std::isfinite(*m_root_node_sum_of_infeasibilities) && *m_root_node_sum_of_infeasibilities > 0;
    }

    double compute_score(const Node<NodeT>& t_node) const {

        const double node_obj = t_node.info().best_obj();
        const double node_sum_of_infeasibilities = t_node.info().sum_of_infeasibilities();
        const double incumbent_obj = this->parent().get_best_obj();
        const double degradation_per_unit_of_infeasibility = (incumbent_obj - *m_root_node_obj) / *m_root_node_sum_of_infeasibilities;

        return node_obj + degradation_per_unit_of_infeasibility * node_sum_of_infeasibilities;
    }
public:
    explicit BestEstimate(Optimizers::BranchAndBound<NodeT>& t_parent) : NodeSelectionRule<NodeT>(t_parent) {}

    void on_node_solved(const Node<NodeT>& t_node) override {

        if (t_node.level() > 0) {
            return;
        }

        const auto status = t_node.info().status();
        if (status != Optimal && status != Feasible) {
            m_root_node_obj.reset();
            m_root_node_sum_of_infeasibilities.reset();
            return;
        }

        m_root_node_obj = t_node.info().best_obj();
        m_root_node_sum_of_infeasibilities = t_node.info().sum_of_infeasibilities();
    }

    typename NodeSet<Node<NodeT>>::const_iterator operator()(const NodeSet<Node<NodeT>>& t_active_nodes) override {

        // Without an incumbent, or when the root gives no degradation rate (e.g., an integral root solution rejected
        // by a callback), the estimate is the node's objective value: the rule is BestBound.
        if (!this->parent().has_incumbent() || !has_root_statistics()) {
            return t_active_nodes.by_objective_value().begin();
        }

        auto argmin = t_active_nodes.by_objective_value().begin();
        double min_score = std::numeric_limits<double>::infinity();
        for (auto it = t_active_nodes.by_objective_value().begin(),
                  end = t_active_nodes.by_objective_value().end() ; it != end ; ++it) {

            const double score = compute_score(*it);

            if (score < min_score) {
                min_score = score;
                argmin = it;
            }
        }

        return argmin;
    }
};

#endif //IDOL_BESTESTIMATE_IMPL_H
