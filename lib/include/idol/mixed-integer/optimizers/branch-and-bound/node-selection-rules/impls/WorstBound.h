//
// Created by henri on 22/03/23.
//

#ifndef IDOL_WORSTBOUND_IMPL_H
#define IDOL_WORSTBOUND_IMPL_H

#include "NodeSelectionRule.h"
#include "idol/general/utils/exceptions/Exception.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeSet.h"

namespace idol::NodeSelectionRules {
    template<class NodeT> class WorstBound;
}

template<class NodeT>
class idol::NodeSelectionRules::WorstBound : public NodeSelectionRule<NodeT> {
public:
    explicit WorstBound(Optimizers::BranchAndBound<NodeT>& t_parent) : NodeSelectionRule<NodeT>(t_parent) {}

    [[nodiscard]] bool supports_pending_nodes() const override { return true; }

    typename NodeSet<Node<NodeT>>::const_iterator operator()(const NodeSet<Node<NodeT>>& t_active_nodes) override {
        auto worst = --t_active_nodes.by_objective_value().end();
        if (!this->parent().has_node_evaluation_probe()) { return worst; }
        if constexpr (requires(const NodeT& t_info) { t_info.selection_score(); }) {
            for (auto it = t_active_nodes.by_objective_value().begin(),
                      end = t_active_nodes.by_objective_value().end(); it != end; ++it) {
                if (it->info().selection_score() > worst->info().selection_score()) { worst = it; }
            }
            return worst;
        }
        throw Exception("Node evaluation probes require node info with selection_score().");
    }
};

#endif //IDOL_WORSTBOUND_IMPL_H
