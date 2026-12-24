//
// Created by henri on 21/03/23.
//

#ifndef IDOL_BRANCHANDBOUND_H
#define IDOL_BRANCHANDBOUND_H

#include <memory>
#include <utility>
#include "idol/general/optimizers/OptimizerFactory.h"
#include "Optimizers_BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallbackFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallback.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/CallbackAsBranchAndBoundCallback.h"
#include "idol/mixed-integer/optimizers/presolve/AbstractPresolver.h"
#include "idol/mixed-integer/optimizers/callbacks/CallbackFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/logs/Factory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/logs/Info.h"

namespace idol {
    template<class NodeT>
    class BranchAndBound;
}

/**
 * @tparam NodeT the class used to store nodes information.
 * It is strongly advised to inherit from NodeVarInfo in order to create your own node type.
 */
template<class NodeT = idol::DefaultNodeInfo>
class idol::BranchAndBound : public OptimizerFactoryWithDefaultParameters<BranchAndBound<NodeT>> {
    std::unique_ptr<OptimizerFactory> m_relaxation_optimizer_factory;
    std::unique_ptr<BranchingRuleFactory<NodeT>> m_branching_rule_factory;
    std::unique_ptr<BranchingRuleFactory<NodeT>> m_plunging_branching_rule_factory;
    std::unique_ptr<NodeSelectionRuleFactory<NodeT>> m_node_selection_rule_factory;
    std::unique_ptr<Logs::BranchAndBound::Factory<NodeT>> m_logger_factory;
    std::unique_ptr<NodeT> m_root_node_info;

    std::list<std::unique_ptr<Presolvers::AbstractPresolver>> m_presolvers;
    std::list<std::unique_ptr<BranchAndBoundCallbackFactory<NodeT>>> m_callbacks;

    std::optional<unsigned int> m_subtree_depth;
    std::optional<unsigned int> m_n_threads;
    NodeEvaluation m_node_evaluation = NodeEvaluation::Eager;
    unsigned int m_node_evaluation_probe_iterations = 0;
    bool m_plunging = true;
    unsigned int m_plunging_node_limit = 32;
    std::optional<std::pair<unsigned int, double>> m_root_checkpoint;
    std::optional<unsigned int> m_log_frequency;
protected:
    [[nodiscard]] Optimizer *create(const Model &t_model) const override;
public:
    /**
     * This type is used to exploit [SFINAE](https://en.wikipedia.org/wiki/Substitution_failure_is_not_an_error)
     * in order to identify classes having a sub-class named `Strategy<NodeInfoT>`.
     * This is used to make calls like `.with_node_selection_rule(DepthFirst());` which will actually call
     * `.with_node_selection_rule(DepthFirst::Strategy<NodeInfoT>())`.
     */
    template<class ReturnT, class T> using only_if_has_Strategy = typename std::pair<typename T::template Strategy<NodeT>, ReturnT>::second_type;

    /**
     * Creates a new branch-and-bound algorithm.
     *
     * Example:
     * ```cpp
     * model.use( BranchAndBound() );
     * ```
     */
    BranchAndBound() = default;

    /**
     * Copy constructor
     * @param t_rhs the object to copy
     */
    BranchAndBound(const BranchAndBound& t_rhs);

    /**
     * Sets the optimizer for solving each of the branch-and-bound tree nodes
     *
     * Example:
     * ```cpp
     * auto algorithm = BranchAndBound()
     *                      .with_node_optimizer(GLPK::ContinuousRelaxation());
     * ```
     *
     * @param t_node_optimizer the optimizer factory the node problems
     * @return the optimizer factory itself
     */
    BranchAndBound<NodeT>& with_node_optimizer(const OptimizerFactory& t_node_optimizer);

    void set_node_optimizer(const OptimizerFactory& t_node_optimizer);

    BranchAndBound<NodeT>& operator+=(const OptimizerFactory& t_node_optimizer);

    /**
     * Sets the branching rule used to create child nodes
     *
     * Example:
     * ```cpp
     * auto algorithm = BranchAndBound<NodeVarInfo>()
     *                      .with_branching_rule(MostInfeasible::Strategy<NodeVarInfo>());
     * ```
     * @param t_branching_rule the branching rule
     * @return the optimizer factory itself
     */
    BranchAndBound<NodeT>& with_branching_rule(const BranchingRuleFactory<NodeT>& t_branching_rule);

    /**
     * Sets the branching rule used to create child nodes.
     *
     * Here, the function is called only when `BranchingRuleFactoryT` has a nested template class named `Strategy<NodeInfoT>`.
     * In such a case, the branching rule is created by calling `BranchingRuleFactoryT::Strategy<NodeInfoT>(t_branching_rule)`.
     * This is used to avoid the user repeating the node type `NodeInfoT` being used.
     *
     * Example:
     * ```cpp
     * auto algorithm = BranchAndBound<NodeVarInfo>()
     *                      .with_branching_rule(MostInfeasible());
     * ```
     * @tparam BranchingRuleFactoryT the class containing a nested template class named Strategy
     * @param t_branching_rule the branching rule
     * @return the optimizer factory itself
     */
    template<class BranchingRuleFactoryT>
    only_if_has_Strategy<BranchAndBound<NodeT>&, BranchingRuleFactoryT> with_branching_rule(const BranchingRuleFactoryT& t_branching_rule);

    /**
     * Sets the node selection rule to explore the branch and bound tree.
     *
     * ```cpp
     * auto algorithm = BranchAndBound<NodeVarInfo>()
     *                      .with_node_selection(BestBound::Strategy<NodeVarInfo>());
     * ```
     * @param t_node_selection the node selection rule
     * @return the optimizer factory itself
     */
    BranchAndBound<NodeT>& with_node_selection_rule(const NodeSelectionRuleFactory<NodeT>& t_node_selection);

    /**
     * Sets the node selection rule to explore the branch and bound tree.
     *
     * Here, the function is called only when `NodeSelectionRuleFactoryT` has a nested template class named `Strategy<NodeInfoT>`.
     * In such a case, the node selection rule is created by calling `NodeSelectionRuleFactoryT::Strategy<NodeInfoT>(t_node_selection_rule)`.
     * This is used to avoid the user repeating the node type `NodeInfoT` being used.
     *
     * Example:
     * ```cpp
     * auto algorithm = BranchAndBound<NodeVarInfo>()
     *                      .with_node_selection_rule(BestBound());
     * ```
     * @tparam NodeSelectionRuleFactoryT the class containing a nested template class named Strategy
     * @param t_node_selection_rule the node selection rule
     * @return the optimizer factory itself
     */
    template<class NodeSelectionRuleFactoryT>
    only_if_has_Strategy<BranchAndBound<NodeT>&, NodeSelectionRuleFactoryT> with_node_selection_rule(const NodeSelectionRuleFactoryT& t_node_selection_rule);

    BranchAndBound(BranchAndBound&&) noexcept = default;
    BranchAndBound& operator=(const BranchAndBound&) = delete;
    BranchAndBound& operator=(BranchAndBound&&) noexcept = delete;

    [[nodiscard]] OptimizerFactory *clone() const override;

    /**
     * Sets the depth for sub-tree exploration.
     *
     * When a node is selected for branching, each of its children is explored. This exploration takes the form of a
     * sub-tree exploration. When this parameter is set to 0, only the root node of this sub-tree is solved. Thus
     * every child node are solved and the branch-and-bound algorithm is continued.
     *
     * For strictly greater values of this parameter, the sub-tree is explored with a maximum depth equal to the
     * value of this parameter.
     *
     * For example, with a value of 1, each child node is solved along with its child nodes.
     *
     * Example:
     * ```cpp
     * auto algorithm = BranchAndBound()
     *                      .with_subtree_depth(1);
     * ```
     * @param t_depth the maximum sub-tree exploration depth
     * @return the optimizer factory itself
     */
    BranchAndBound<NodeT>& with_subtree_depth(unsigned int t_depth);

    /**
     * Sets the number of threads exploring the tree, in parallel, after the root node.
     *
     * Each thread has its own copy of the relaxation. It takes an active node, creates its child nodes and explores
     * their sub-trees (see with_subtree_depth), while the other threads do the same with other nodes. The exploration
     * is not deterministic. idol code runs in one thread at a time (see ModelingLock): the threads work in parallel
     * while the optimizers of their relaxations call external solvers. Relaxation optimizers that implement
     * SharesInformation exchange information through a SharedInformation.
     *
     * The thread limit of each node solve is the thread limit of the branch-and-bound divided by this number.
     *
     * Example:
     * ```cpp
     * auto algorithm = BranchAndBound()
     *                      .with_n_threads(4);
     * ```
     * @param t_n_threads the number of threads
     * @return the optimizer factory itself
     */
    BranchAndBound<NodeT>& with_n_threads(unsigned int t_n_threads);

    /** Choose when child relaxations are solved. The default is Eager.
     * OnSelection inherits the parent's certified bound. A limited probe may
     * tighten that bound and supplies a separate ordering score when it finds a point. */
    BranchAndBound<NodeT>& with_node_evaluation(NodeEvaluation t_evaluation,
                                               unsigned int t_probe_iterations = 0);

    /** Try a bounded depth-first path after the root when callbacks found no incumbent. */
    BranchAndBound<NodeT>& with_plunging(bool t_enabled);

    /** Maximum number of non-root nodes evaluated during the initial plunge. */
    BranchAndBound<NodeT>& with_plunging_node_limit(unsigned int t_limit);

    /** If omitted, plunging uses the very same runtime branching rule as the main tree. */
    BranchAndBound<NodeT>& with_plunging_branching_rule(const BranchingRuleFactory<NodeT>& t_rule);

    template<class BranchingRuleFactoryT>
    only_if_has_Strategy<BranchAndBound<NodeT>&, BranchingRuleFactoryT>
    with_plunging_branching_rule(const BranchingRuleFactoryT& t_rule);

    /** Run the root relaxation once with temporary limits, invoke callbacks on
     * an available point, then solve it again with the original limits. */
    BranchAndBound<NodeT>& with_root_checkpoint(unsigned int t_iteration_limit, double t_time_limit);

    /** Disable a previously configured root checkpoint. */
    BranchAndBound<NodeT>& without_root_checkpoint();

    BranchAndBound<NodeT>& with_logger(const Logs::BranchAndBound::Factory<NodeT>& t_log_factory);

    /**
     * Adds a callback which will be called by the optimizer.
     *
     * Note that this method can be called multiple times so that multiple callbacks can be added.
     *
     * ```cpp
     * auto algorithm = BranchAndBound()
     *                      .with_callback(IntegerMaster.rst());
     * ```
     * @param t_callback the callback factory
     * @return the optimizer factory itself
     */
    BranchAndBound<NodeT>& add_callback(const BranchAndBoundCallbackFactory<NodeT> & t_callback);

    /**
     * Adds a (solver independent) callback which will be called by the optimizer.
     *
     * Note that this method can be called multiple times so that multiple callbacks can be added.
     *
     * Here, the `Callback` is automatically converted into a `BranchAndBoundCallback<NodeInfoT>`.
     *
     * ```cpp
     * auto algorithm = BranchAndBound()
     *                      .with_callback(UserCutCallback(separation_model, my_cut));
     * ```
     * @param t_callback the callback factory
     * @return the optimizer factory itself
     */
    BranchAndBound<NodeT>& add_callback(const CallbackFactory& t_callback);

    BranchAndBound<NodeT>& add_presolver(const Presolvers::AbstractPresolver& t_presolver);

    BranchAndBound<NodeT>& with_root_node_info(const NodeT& t_root_node_info);
};

template<class NodeT>
void idol::BranchAndBound<NodeT>::set_node_optimizer(const idol::OptimizerFactory &t_node_optimizer) {
    m_relaxation_optimizer_factory.reset(t_node_optimizer.clone());
}

template<class NodeT>
idol::BranchAndBound<NodeT> &
idol::BranchAndBound<NodeT>::with_logger(const typename idol::Logs::BranchAndBound::Factory<NodeT> &t_log_factory) {

    if (m_logger_factory) {
        throw Exception("Logs have already been configured.");
    }

    m_logger_factory.reset(t_log_factory.clone());

    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT> &idol::BranchAndBound<NodeT>::operator+=(const idol::OptimizerFactory &t_node_optimizer) {
    return with_node_optimizer(t_node_optimizer);
}

template<class NodeT>
idol::BranchAndBound<NodeT> &
idol::BranchAndBound<NodeT>::add_callback(const CallbackFactory &t_callback) {
    return add_callback(CallbackAsBranchAndBoundCallback<NodeT>(t_callback));
}

template <class NodeT>
idol::BranchAndBound<NodeT>& idol::BranchAndBound<NodeT>::add_presolver(const Presolvers::AbstractPresolver& t_presolver) {
    m_presolvers.emplace_back(t_presolver.clone());
    return *this;
}

template <class NodeT>
idol::BranchAndBound<NodeT>& idol::BranchAndBound<NodeT>::with_root_node_info(const NodeT& t_root_node_info) {

    if (m_root_node_info) {
        throw Exception("A root node info has already been given");
    }

    m_root_node_info.reset(t_root_node_info.clone());

    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT> &idol::BranchAndBound<NodeT>::add_callback(const BranchAndBoundCallbackFactory<NodeT> &t_callback) {

    m_callbacks.emplace_back(t_callback.clone());

    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT> &idol::BranchAndBound<NodeT>::with_n_threads(unsigned int t_n_threads) {

    if (m_n_threads.has_value()) {
        throw Exception("A number of threads has already been given");
    }

    if (t_n_threads == 0) {
        throw Exception("The number of threads must be positive.");
    }

    m_n_threads = t_n_threads;

    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT> &idol::BranchAndBound<NodeT>::with_subtree_depth(unsigned int t_depth) {

    if (m_subtree_depth.has_value()) {
        throw Exception("A subtree depth has already been given");
    }

    m_subtree_depth = t_depth;

    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT>& idol::BranchAndBound<NodeT>::with_node_evaluation(
        NodeEvaluation t_evaluation, unsigned int t_probe_iterations) {
    if (t_evaluation != NodeEvaluation::Eager && t_evaluation != NodeEvaluation::OnSelection) {
        throw Exception("Unknown node evaluation mode.");
    }
    if (t_evaluation == NodeEvaluation::Eager && t_probe_iterations > 0) {
        throw Exception("Node evaluation probes require OnSelection mode.");
    }
    m_node_evaluation = t_evaluation;
    m_node_evaluation_probe_iterations = t_probe_iterations;
    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT>& idol::BranchAndBound<NodeT>::with_plunging(bool t_enabled) {
    m_plunging = t_enabled;
    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT>& idol::BranchAndBound<NodeT>::with_plunging_node_limit(unsigned int t_limit) {
    if (t_limit == 0) { throw Exception("Plunging node limit must be positive."); }
    m_plunging_node_limit = t_limit;
    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT>& idol::BranchAndBound<NodeT>::with_plunging_branching_rule(
        const BranchingRuleFactory<NodeT>& t_rule) {
    if (m_plunging_branching_rule_factory) { throw Exception("A plunging branching rule has already been set."); }
    m_plunging_branching_rule_factory.reset(t_rule.clone());
    return *this;
}

template<class NodeT>
template<class BranchingRuleFactoryT>
typename idol::BranchAndBound<NodeT>::template only_if_has_Strategy<idol::BranchAndBound<NodeT>&, BranchingRuleFactoryT>
idol::BranchAndBound<NodeT>::with_plunging_branching_rule(const BranchingRuleFactoryT& t_rule) {
    return with_plunging_branching_rule(typename BranchingRuleFactoryT::template Strategy<NodeT>(t_rule));
}

template<class NodeT>
idol::BranchAndBound<NodeT>& idol::BranchAndBound<NodeT>::with_root_checkpoint(unsigned int t_iteration_limit,
                                                                               double t_time_limit) {
    if (t_iteration_limit == 0 || t_time_limit <= 0.) {
        throw Exception("Root checkpoint limits must be positive.");
    }
    m_root_checkpoint = std::make_pair(t_iteration_limit, t_time_limit);
    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT>& idol::BranchAndBound<NodeT>::without_root_checkpoint() {
    m_root_checkpoint.reset();
    return *this;
}

template<class NodeT>
template<class NodeSelectionRuleFactoryT>
typename idol::BranchAndBound<NodeT>::template only_if_has_Strategy<idol::BranchAndBound<NodeT>&, NodeSelectionRuleFactoryT>
idol::BranchAndBound<NodeT>::with_node_selection_rule(const NodeSelectionRuleFactoryT &t_node_selection_rule) {
    return with_node_selection_rule(typename NodeSelectionRuleFactoryT::template Strategy<NodeT>(t_node_selection_rule));
}

template<class NodeT>
idol::BranchAndBound<NodeT> &
idol::BranchAndBound<NodeT>::with_node_selection_rule(const NodeSelectionRuleFactory<NodeT> &t_node_selection) {

    if (m_node_selection_rule_factory) {
        throw Exception("A node selection rule has already been set.");
    }

    m_node_selection_rule_factory.reset(t_node_selection.clone());

    return *this;
}

template<class NodeT>
template<class BranchingRuleFactoryT>
typename idol::BranchAndBound<NodeT>::template only_if_has_Strategy<idol::BranchAndBound<NodeT>&, BranchingRuleFactoryT>
idol::BranchAndBound<NodeT>::with_branching_rule(const BranchingRuleFactoryT &t_branching_rule) {
    return with_branching_rule(typename BranchingRuleFactoryT::template Strategy<NodeT>(t_branching_rule));
}

template<class NodeT>
idol::BranchAndBound<NodeT> &idol::BranchAndBound<NodeT>::with_branching_rule(const BranchingRuleFactory<NodeT> &t_branching_rule) {

    if (m_branching_rule_factory) {
        throw Exception("A branching rule has already been set.");
    }

    m_branching_rule_factory.reset(t_branching_rule.clone());

    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT> &idol::BranchAndBound<NodeT>::with_node_optimizer(const OptimizerFactory &t_node_optimizer) {

    if (m_relaxation_optimizer_factory) {
        throw Exception("A node solver has already been set.");
    }

    m_relaxation_optimizer_factory.reset(t_node_optimizer.clone());

    return *this;
}

template<class NodeT>
idol::BranchAndBound<NodeT>::BranchAndBound(const BranchAndBound &t_rhs)

        : OptimizerFactoryWithDefaultParameters<BranchAndBound<NodeT>>(t_rhs),
          m_relaxation_optimizer_factory(t_rhs.m_relaxation_optimizer_factory ? t_rhs.m_relaxation_optimizer_factory->clone() : nullptr),
          m_branching_rule_factory(t_rhs.m_branching_rule_factory ? t_rhs.m_branching_rule_factory->clone() : nullptr),
          m_plunging_branching_rule_factory(t_rhs.m_plunging_branching_rule_factory ? t_rhs.m_plunging_branching_rule_factory->clone() : nullptr),
          m_node_selection_rule_factory(t_rhs.m_node_selection_rule_factory ? t_rhs.m_node_selection_rule_factory->clone() : nullptr),
          m_subtree_depth(t_rhs.m_subtree_depth),
          m_n_threads(t_rhs.m_n_threads),
          m_node_evaluation(t_rhs.m_node_evaluation),
          m_node_evaluation_probe_iterations(t_rhs.m_node_evaluation_probe_iterations),
          m_plunging(t_rhs.m_plunging),
          m_plunging_node_limit(t_rhs.m_plunging_node_limit),
          m_root_checkpoint(t_rhs.m_root_checkpoint),
          m_logger_factory(t_rhs.m_logger_factory ? t_rhs.m_logger_factory->clone() : nullptr),
          m_root_node_info(t_rhs.m_root_node_info ? t_rhs.m_root_node_info->clone() : nullptr) {

    for (auto& presolve : t_rhs.m_presolvers) {
        m_presolvers.emplace_back(presolve->clone());
    }

    for (auto& cb : t_rhs.m_callbacks) {
        m_callbacks.emplace_back(cb->clone());
    }

}

template<class NodeT>
idol::Optimizer *idol::BranchAndBound<NodeT>::create(const Model &t_model) const {

    if (m_node_evaluation == NodeEvaluation::OnSelection && m_subtree_depth.value_or(0) > 0) {
        throw Exception("Deferred node evaluation does not support subtree depth.");
    }

    if (m_node_evaluation == NodeEvaluation::OnSelection && m_n_threads.value_or(1) > 1) {
        throw Exception("Deferred node evaluation does not support several threads.");
    }

    if (!m_relaxation_optimizer_factory) {
        throw Exception("No node solver has been given, please call BranchAndBound::with_node_optimizer to configure.");
    }

    if (!m_branching_rule_factory) {
        throw Exception("No branching rule has been given, please call BranchAndBound::with_branching_rule to configure.");
    }

    if (!m_node_selection_rule_factory) {
        throw Exception("No node selection rule has been given, please call BranchAndBound::with_node_selection_rule to configure.");
    }

    std::unique_ptr<Logs::BranchAndBound::Factory<NodeT>> default_logger_factory;
    if (!m_logger_factory) {
        default_logger_factory = std::make_unique<Logs::BranchAndBound::Info<NodeT>>();
    }

    auto* result = new Optimizers::BranchAndBound<NodeT>(t_model,
                                                         *m_relaxation_optimizer_factory,
                                                         *m_branching_rule_factory,
                                                         *m_node_selection_rule_factory,
                                                         new BranchAndBoundCallbackI<NodeT>(),
                                                         m_logger_factory ? *m_logger_factory : *default_logger_factory);

    result->set_node_evaluation(m_node_evaluation, m_node_evaluation_probe_iterations);
    result->set_plunging(m_plunging, m_plunging_node_limit);
    if (m_plunging_branching_rule_factory) {
        result->set_plunging_branching_rule(*m_plunging_branching_rule_factory);
    }

    if (m_root_node_info) {
        result->set_root_node_info(*m_root_node_info);
    }

    if (m_subtree_depth) {
        result->set_subtree_depth(m_subtree_depth.value());
    }

    if (m_n_threads) {
        result->set_n_threads(m_n_threads.value());
    }

    if (m_root_checkpoint) {
        result->set_root_checkpoint(m_root_checkpoint->first, m_root_checkpoint->second);
    }

    for (auto& presolver : m_presolvers) {
        result->add_presolver(*presolver);
    }

    for (auto& cb : m_callbacks) {
        result->add_callback(cb->operator()());
    }

    return result;
}

template<class NodeT>
idol::OptimizerFactory *idol::BranchAndBound<NodeT>::clone() const {
    return new BranchAndBound(*this);
}

namespace idol {
    template<class NodeInfoT>
    BranchAndBound<NodeInfoT> operator+(const BranchAndBound<NodeInfoT>& t_branch_and_bound, const OptimizerFactory& t_node_optimizer) {
        BranchAndBound<NodeInfoT> result(t_branch_and_bound);
        result += t_node_optimizer;
        return result;
    }
}

#endif //IDOL_BRANCHANDBOUND_H
