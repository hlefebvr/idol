//
// Created by henri on 22/03/23.
//

#ifndef IDOL_BESTBOUND_IMPL_H
#define IDOL_BESTBOUND_IMPL_H

#include "NodeSelectionRule.h"
#include "idol/general/utils/exceptions/Exception.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeSet.h"

namespace idol::NodeSelectionRules {
    template<class NodeT> class BestBound;
}

template<class NodeT>
class idol::NodeSelectionRules::BestBound : public NodeSelectionRule<NodeT> {
public:
    explicit BestBound(Optimizers::BranchAndBound<NodeT>& t_parent) : NodeSelectionRule<NodeT>(t_parent) {}

    [[nodiscard]] bool supports_pending_nodes() const override { return true; }

    typename NodeSet<Node<NodeT>>::const_iterator operator()(const NodeSet<Node<NodeT>>& t_active_nodes) override {
        auto best = t_active_nodes.by_objective_value().begin();
        if (!this->parent().has_node_evaluation_probe()) { return best; }
        if constexpr (requires(const NodeT& t_info) { t_info.selection_score(); }) {
            for (auto it = best, end = t_active_nodes.by_objective_value().end(); it != end; ++it) {
                if (it->info().selection_score() < best->info().selection_score()) { best = it; }
            }
            return best;
        }
        throw Exception("Node evaluation probes require node info with selection_score().");
    }
};

#endif //IDOL_BESTBOUND_IMPL_H
