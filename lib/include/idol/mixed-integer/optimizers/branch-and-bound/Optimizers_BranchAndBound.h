//
// Created by henri on 13/03/23.
//

#ifndef IDOL_OPTIMIZERS_BRANCHANDBOUND_H
#define IDOL_OPTIMIZERS_BRANCHANDBOUND_H

#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeSet.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/NodeEvaluation.h"
#include "idol/general/optimizers/Algorithm.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/BranchingRuleFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/NodeSelectionRuleFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/BranchingRule.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/impls/NodeSelectionRule.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/Node.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeUpdator.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/AbstractBranchAndBoundCallbackI.h"
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/logs/Factory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/CutPool.h"

#include <memory>
#include <cassert>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <utility>

#include "idol/general/utils/Queue.h"
#include "idol/general/utils/ModelingLock.h"
#include "idol/general/utils/SharedInformation.h"
#include <thread>
#include <condition_variable>
#include <exception>
#include "idol/mixed-integer/optimizers/presolve/Presolve.h"

namespace idol::Optimizers {
    template<class NodeInfoT> class BranchAndBound;
}

template<class NodeInfoT>
class idol::Optimizers::BranchAndBound : public Algorithm {
    using TreeNode = Node<NodeInfoT>;
    using SetOfActiveNodes = NodeSet<Node<NodeInfoT>>;

    std::unique_ptr<OptimizerFactory> m_relaxation_optimizer_factory;

    unsigned int m_n_threads = 1;
    NodeEvaluation m_node_evaluation = NodeEvaluation::Eager;
    unsigned int m_node_evaluation_probe_iterations = 0;
    unsigned int m_solution_pool_size = 10;
    unsigned int m_current_solution_index = 0;
    unsigned int m_n_best_incumbent_index = -1;
    std::unique_ptr<Model> m_presolved_model;
    std::vector<std::unique_ptr<Model>> m_relaxations;
    std::vector<std::unique_ptr<NodeUpdator<NodeInfoT>>> m_node_updators;

    std::unique_ptr<BranchingRule<NodeInfoT>> m_branching_rule;
    std::unique_ptr<BranchingRule<NodeInfoT>> m_plunging_branching_rule;
    std::unique_ptr<NodeSelectionRule<NodeInfoT>> m_node_selection_rule;
    std::unique_ptr<typename Logs::BranchAndBound::Factory<NodeInfoT>::Strategy> m_logger;
    std::unique_ptr<NodeInfoT> m_root_node_info;

    std::unique_ptr<AbstractBranchAndBoundCallbackI<NodeInfoT>> m_callback;

    // Presolve
    Presolve m_presolve;

    // Cuts: the user cuts of each relaxation, and the lazy cuts, added to each relaxation before its next solve
    std::vector<CutPool> m_user_cut_pools;
    std::vector<TempCtr> m_lazy_cuts;
    std::vector<unsigned int> m_n_lazy_cuts_in_relaxation;
    // With several relaxations, the user cuts of each relaxation, which enter the pools of the others
    std::vector<std::pair<unsigned int, TempCtr>> m_shared_user_cuts;
    std::vector<unsigned int> m_n_shared_user_cuts_in_pool;

    // Parallel exploration: the thread of each relaxation, and the information shared by their optimizers
    std::vector<std::thread::id> m_threads;
    std::unique_ptr<SharedInformation> m_shared_information;
    // The callbacks and the branching rules keep a state shared by the threads, and may solve models: they are run by one
    // thread at a time (one section for both, as they call each other)
    mutable ModelingLock::Section m_strategy_section;

    bool m_has_integer_objective = false;
    std::vector<unsigned int> m_steps = { std::numeric_limits<unsigned int>::max(), 0, 0 };
    unsigned int m_n_created_nodes = 0;
    unsigned int m_n_solved_nodes = 0;
    unsigned int m_n_active_nodes = 0;
    bool m_plunging = true;
    bool m_plunging_in_progress = false;
    unsigned int m_plunging_node_limit = 32;
    std::optional<std::pair<unsigned int, double>> m_root_checkpoint;
    bool m_temporary_point = false;
    double m_root_node_best_bound = -Inf;
    double m_root_node_best_obj = +Inf;

    Queue<TreeNode> m_incumbents;
protected:
    [[nodiscard]] const Model& working_model() const { return m_presolved_model ? *m_presolved_model : parent(); }

    void build() override;
    void hook_before_optimize() override;
    void hook_optimize() override;
    void hook_after_optimize() override;

    void validate_objective(const QuadExpr<Var, double>& t_objective) const override;
    void add(const Var &t_var) override;
    void add(const Ctr &t_ctr) override;
    void add(const QCtr &t_ctr) override;
    void remove(const Var &t_var) override;
    void remove(const Ctr &t_ctr) override;
    void remove(const QCtr &t_ctr) override;
    void update() override;
    void write(const std::string &t_name) override;

    void detect_integer_objective();
    bool invalidate_presolved_state();
    void create_relaxations();
    Node<NodeInfoT> create_root_node();
    void explore(TreeNode& t_node, unsigned int t_relaxation_id, SetOfActiveNodes& t_active_nodes, unsigned int t_step);
    void explore_active_nodes(SetOfActiveNodes& t_active_nodes, unsigned int t_relaxation_id, unsigned int t_step);
    void explore_in_parallel(SetOfActiveNodes& t_active_nodes);
    void add_lazy_cuts_to_relaxation(unsigned int t_relaxation_id);
    void add_shared_user_cuts_to_pool(unsigned int t_relaxation_id);
    void explore_on_selection(SetOfActiveNodes& t_active_nodes);
    void initial_plunge(TreeNode& t_root_node, std::vector<TreeNode>& t_pending);
    void append_children(const TreeNode& t_parent, std::vector<TreeNode>& t_pending, bool t_plunging_rule);
    static void inherit_child_bound(TreeNode& t_child, const TreeNode& t_parent);
    bool evaluate_node(TreeNode& t_node, unsigned int t_relaxation_id, unsigned int t_step);
    void probe_node(TreeNode& t_node);
    void analyze(const TreeNode& t_node, unsigned int t_relaxation_id, bool* t_explore_children_flag, bool* t_reoptimize_flag);
    Node<NodeInfoT> select_node_for_branching(SetOfActiveNodes& t_active_nodes);
    std::vector<TreeNode> create_child_nodes(const TreeNode& t_node, bool t_plunging_rule = false);
    void backtrack(SetOfActiveNodes& t_actives_nodes, SetOfActiveNodes& t_sub_active_nodes);
    void set_as_incumbent(const TreeNode& t_node);
    [[nodiscard]] bool gap_is_closed() const;
    void prune_nodes_by_bound(SetOfActiveNodes& t_active_nodes);
    void update_lower_bound(const SetOfActiveNodes& t_active_nodes, double t_bound_of_nodes_in_progress = Inf);
    bool is_valid(const TreeNode& t_node) const;
    [[nodiscard]] bool is_original_feasible(const NodeInfoT& t_info) const;

    void log_node_after_solve(const Node<NodeInfoT>& t_node);
    void log_after_termination();

    SideEffectRegistry call_callbacks(CallbackEvent t_event, const TreeNode& t_node, unsigned int t_relaxation_id);
    void update_obj() override;
    void update_rhs() override;
    void update_obj_constant() override;
    void update_mat_coeff(const Ctr &t_ctr, const Var &t_var) override;
    void update_ctr_type(const Ctr &t_ctr) override;
    void update_ctr_rhs(const Ctr &t_ctr) override;
    void update_var_type(const Var &t_var) override;
    void update_var_lb(const Var &t_var) override;
    void update_var_ub(const Var &t_var) override;

    void update_var_obj(const Var &t_var) override;
    void set_status(SolutionStatus t_status) override;
    void set_reason(SolutionReason t_reason) override;
    void set_best_bound(double t_value) override;
    void set_best_obj(double t_value) override;
public:
    explicit BranchAndBound(const Model& t_model,
                              const OptimizerFactory& t_node_optimizer,
                              const BranchingRuleFactory<NodeInfoT>& t_branching_rule_factory,
                              const NodeSelectionRuleFactory<NodeInfoT>& t_node_selection_rule_factory,
                              AbstractBranchAndBoundCallbackI<NodeInfoT>* t_callback,
                              const Logs::BranchAndBound::Factory<NodeInfoT>& t_logger_factory);

    [[nodiscard]] std::string name() const override { return "Branch-and-Bound"; }

    void solve(TreeNode& t_node, unsigned int t_relaxation_id, unsigned int t_step = 0);

    void set_root_checkpoint(unsigned int t_iteration_limit, double t_time_limit) {
        m_root_checkpoint = std::make_pair(t_iteration_limit, t_time_limit);
    }

    void set_node_evaluation(NodeEvaluation t_evaluation, unsigned int t_probe_iterations) {
        m_node_evaluation = t_evaluation;
        m_node_evaluation_probe_iterations = t_probe_iterations;
    }

    void set_plunging(bool t_enabled, unsigned int t_node_limit) {
        if (t_node_limit == 0) { throw Exception("Plunging node limit must be positive."); }
        m_plunging = t_enabled;
        m_plunging_node_limit = t_node_limit;
    }

    void set_plunging_branching_rule(const BranchingRuleFactory<NodeInfoT>& t_factory) {
        m_plunging_branching_rule.reset(t_factory(*this));
    }

    [[nodiscard]] bool has_node_evaluation_probe() const { return m_node_evaluation_probe_iterations > 0; }

    [[nodiscard]] bool is_temporary_point() const { return m_temporary_point; }

    virtual void set_subtree_depth(unsigned int t_depth) { m_steps.at(1) = t_depth; }

    virtual void set_n_threads(unsigned int t_n_threads) {
        if (t_n_threads == 0) { throw Exception("The number of threads must be positive."); }
        m_n_threads = t_n_threads;
    }

    [[nodiscard]] unsigned int n_threads() const { return m_n_threads; }

    [[nodiscard]] unsigned int subtree_depth() const { return m_steps.at(1); }

    virtual void add_callback(BranchAndBoundCallback<NodeInfoT>* t_cb);

    virtual void add_presolver(const Presolvers::AbstractPresolver& t_presolver);

    void recover_presolved_primal(PrimalPoint& t_point) const { m_presolve.recover_primal(t_point); }
    void forward_presolved_primal(PrimalPoint& t_point) const { m_presolve.forward_primal(t_point); }

    void submit_heuristic_solution(NodeInfoT* t_info);

    void submit_lower_bound(double t_lower_bound);

    // Returns true if the cut was effectively added
    bool add_lazy_cut(const TempCtr &t_cut);

    // Returns true if the cut was effectively added
    bool add_user_cut(const TempCtr &t_cut);

    [[nodiscard]] unsigned int n_created_nodes() const { return m_n_created_nodes; }

    [[nodiscard]] unsigned int n_solved_nodes() const { return m_n_solved_nodes; }

    [[nodiscard]] unsigned int n_active_nodes() const { return m_n_active_nodes; }

    [[nodiscard]] bool has_relaxation() const { return !m_relaxations.empty() && m_relaxations.front(); }

    /** The relaxation of the calling thread: the first one outside of the parallel exploration. */
    [[nodiscard]] unsigned int current_relaxation_id() const {
        const auto id = std::this_thread::get_id();
        for (unsigned int k = 0, n = m_threads.size() ; k < n ; ++k) {
            if (m_threads[k] == id) { return k; }
        }
        return 0;
    }

    [[nodiscard]] const Model& relaxation() const {
        if (!has_relaxation()) throw Exception("Branch-and-bound relaxation is not available.");
        return *m_relaxations[current_relaxation_id()];
    }

    [[nodiscard]] Model& relaxation() {
        if (!has_relaxation()) throw Exception("Branch-and-bound relaxation is not available.");
        return *m_relaxations[current_relaxation_id()];
    }

    [[nodiscard]] double root_node_best_bound() const { return m_root_node_best_bound; }

    [[nodiscard]] double root_node_best_obj() const { return m_root_node_best_obj; }

    void validate_edit(ModelEdit t_edit, const Var* t_var = nullptr, const Ctr* t_ctr = nullptr) const override {
        Algorithm::validate_edit(t_edit, t_var, t_ctr);
        if (!m_presolve.empty()) { return; }
        for (const auto& relaxation : m_relaxations) {
            if (relaxation->has_optimizer()) {
                relaxation->optimizer().validate_edit(t_edit, t_var, t_ctr);
            }
        }
    }

    BranchingRule<NodeInfoT>& branching_rule() { return *m_branching_rule; }

    const BranchingRule<NodeInfoT>& branching_rule() const { return *m_branching_rule; }

    [[nodiscard]] bool has_incumbent() const { return !m_incumbents.empty(); }

    const TreeNode& incumbent() const { return m_incumbents.at(m_current_solution_index); }

    [[nodiscard]] double get_var_primal(const Var &t_var) const override;

    [[nodiscard]] double get_var_reduced_cost(const Var &t_var) const override;

    [[nodiscard]] double get_var_ray(const Var &t_var) const override;

    [[nodiscard]] double get_ctr_dual(const Ctr &t_ctr) const override;

    [[nodiscard]] double get_ctr_farkas(const Ctr &t_ctr) const override;

    [[nodiscard]] unsigned int get_n_solutions() const override;

    [[nodiscard]] unsigned int get_solution_index() const override;

    void set_solution_index(unsigned int t_index) override;

    void terminate() override;

    void set_relaxation_optimizer_factory(const OptimizerFactory& t_factory);

    void set_root_node_info(const NodeInfoT& t_node_info);

    [[nodiscard]] const OptimizerFactory& get_relaxation_optimizer_factory() const;

    [[nodiscard]] double get_best_obj() const override;
};

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::remove(const idol::QCtr &t_ctr) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->remove(t_ctr);
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::add(const idol::QCtr &t_ctr) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->add(t_ctr);
    }
}

template<class NodeInfoT>
bool idol::Optimizers::BranchAndBound<NodeInfoT>::is_valid(const TreeNode &t_node) const {
    ModelingLock::Section::Enter enter(m_strategy_section);
    return m_branching_rule->is_valid(t_node);
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::terminate() {
    Optimizer::terminate();
}

template <class NodeInfoT> void idol::Optimizers::BranchAndBound<NodeInfoT>::set_relaxation_optimizer_factory(
    const OptimizerFactory& t_factory) {

    m_relaxation_optimizer_factory.reset(t_factory.clone());

}

template <class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::set_root_node_info(const NodeInfoT& t_node_info) {
    m_root_node_info.reset(t_node_info.clone());
}

template <class NodeInfoT> const idol::OptimizerFactory& idol::Optimizers::BranchAndBound<NodeInfoT>::
get_relaxation_optimizer_factory() const {
    return *m_relaxation_optimizer_factory;
}

template <class NodeInfoT>
double idol::Optimizers::BranchAndBound<NodeInfoT>::get_best_obj() const {
    if (m_current_solution_index == 0) {
        return Algorithm::get_best_obj();
    }
    return m_incumbents.at(m_current_solution_index).info().best_obj();
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::validate_objective(
        const QuadExpr<Var, double>& t_objective) const {
    if (!m_presolve.empty()) { return; }
    for (const auto& relaxation : m_relaxations) {
        if (relaxation->has_optimizer()) {
            relaxation->optimizer().validate_objective(t_objective);
        }
    }
}

template<class NodeInfoT>
bool idol::Optimizers::BranchAndBound<NodeInfoT>::invalidate_presolved_state() {
    if (m_presolve.empty()) {
        return false;
    }
    m_presolved_model.reset();
    m_relaxations.clear();
    m_node_updators.clear();
    m_presolve.clear_history();
    m_incumbents.clear();
    m_current_solution_index = 0;
    set_status(Loaded);
    set_reason(NotSpecified);
    set_best_bound(-Inf);
    set_best_obj(Inf);
    return true;
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::detect_integer_objective() {
    const auto& src_model = working_model();
    const auto& objective = src_model.get_obj_expr();

    if (!is_integer(objective.affine().constant(), get_tol_integer())) {
        m_has_integer_objective = false;
        return;
    }

    for (const auto& [var, val] : objective.affine().linear()) {
        if (src_model.get_var_type(var) == Continuous || !is_integer(val, get_tol_integer())) {
            m_has_integer_objective = false;
            return;
        }
    }

    m_has_integer_objective = true;
}

template<class NodeInfoT>
double idol::Optimizers::BranchAndBound<NodeInfoT>::get_var_reduced_cost(const idol::Var &t_var) const {
    if (m_relaxations.empty()) throw Exception("Reduced cost not available.");
    if (m_n_solved_nodes > 1) {
        throw Exception("Reduced cost not available.");
    }
    if (m_presolve.eliminates(t_var))
        throw Exception("Reduced costs of variables eliminated by presolve are not available.");
    return m_presolve.recover_reduced_cost(t_var, m_relaxations.front()->get_var_reduced_cost(t_var));
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::log_after_termination() {

    if (!get_param_logs()) {
        return;
    }

    if (m_callback) {
        m_callback->log_after_termination();
    }

    m_logger->log_after_termination();

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::log_node_after_solve(const idol::Node<NodeInfoT> &t_node) {
    m_logger->log_node_after_solve(t_node);
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::set_solution_index(unsigned int t_index) {
    if (t_index > m_incumbents.size()) {
        throw Exception("Solution index out of bounds.");
    }
    m_current_solution_index = t_index;
}

template<class NodeInfoT>
unsigned int idol::Optimizers::BranchAndBound<NodeInfoT>::get_solution_index() const {
    return 0;
}

template<class NodeInfoT>
unsigned int idol::Optimizers::BranchAndBound<NodeInfoT>::get_n_solutions() const {
    return m_incumbents.size();
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_obj() {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_obj_expr(working_model().get_obj_expr());
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_rhs() {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_rhs_expr(working_model().get_rhs_expr());
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_obj_constant() {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_obj_const(working_model().get_obj_expr().affine().constant());
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_mat_coeff(const Ctr &t_ctr, const Var &t_var) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_mat_coeff(t_ctr, t_var, working_model().get_mat_coeff(t_ctr, t_var));
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_ctr_type(const Ctr &t_ctr) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_ctr_type(t_ctr, working_model().get_ctr_type(t_ctr));
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_ctr_rhs(const Ctr &t_ctr) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_ctr_rhs(t_ctr, working_model().get_ctr_rhs(t_ctr));
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_var_type(const Var &t_var) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_var_type(t_var, working_model().get_var_type(t_var));
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_var_lb(const Var &t_var) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_var_lb(t_var, working_model().get_var_lb(t_var));
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_var_ub(const Var &t_var) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_var_ub(t_var, working_model().get_var_ub(t_var));
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_var_obj(const Var &t_var) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->set_var_obj(t_var, working_model().get_var_obj(t_var));
    }
}

template<class NodeInfoT>
double idol::Optimizers::BranchAndBound<NodeInfoT>::get_ctr_farkas(const Ctr &t_ctr) const {
    if (m_relaxations.empty()) throw Exception("Farkas certificate not available.");
    if (m_n_solved_nodes > 1) {
        throw Exception("Accessing Farkas certificate for MIP is not available after the root node.");
    }
    return m_presolve.recover_farkas(t_ctr, m_relaxations.front()->get_ctr_farkas(t_ctr));
}

template<class NodeInfoT>
double idol::Optimizers::BranchAndBound<NodeInfoT>::get_ctr_dual(const Ctr &t_ctr) const {
    if (m_relaxations.empty()) throw Exception("Dual values not available.");
    if (m_n_solved_nodes > 1) {
        throw Exception("Accessing dual values for MIP is not available after the root node.");
    }
    return m_presolve.recover_dual(t_ctr, m_relaxations.front()->get_ctr_dual(t_ctr));
}

template<class NodeInfoT>
double idol::Optimizers::BranchAndBound<NodeInfoT>::get_var_ray(const Var &t_var) const {
    if (m_relaxations.empty()) throw Exception("Ray not available.");
    if (m_n_solved_nodes > 1) {
        throw Exception("Ray not available.");
    }
    const double value = m_presolve.eliminates(t_var) ? 0. : m_relaxations.front()->get_var_ray(t_var);
    return m_presolve.recover_primal_ray(t_var, value);
}

template<class NodeInfoT>
double idol::Optimizers::BranchAndBound<NodeInfoT>::get_var_primal(const Var &t_var) const {

    if (!has_incumbent()){
        throw Exception("Trying to access primal values while no incumbent was found.");
    }

    if (!incumbent().info().has_value(t_var)) {
        throw Exception("The solution gives no value to " + t_var.name() + ".");
    }

    return incumbent().info().primal_solution().get(t_var);
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::submit_lower_bound(double t_lower_bound) {
    if (t_lower_bound > get_best_obj()) {
        set_status(Unknown);
        set_reason(NotSpecified);
        terminate();
        return;
    }
    if (t_lower_bound > get_best_bound()) {
        set_best_bound(t_lower_bound);
        // New best LB
    }
}

template <class NodeInfoT>
bool idol::Optimizers::BranchAndBound<NodeInfoT>::add_lazy_cut(const TempCtr& t_cut) {
    auto cut = t_cut;
    m_presolve.forward_cut(cut);
    m_lazy_cuts.emplace_back(std::move(cut));
    add_lazy_cuts_to_relaxation(current_relaxation_id());
    return true;
}

template <class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::add_lazy_cuts_to_relaxation(unsigned int t_relaxation_id) {
    // The relaxations of the other threads may be in a solve: they receive the cut before their next one.
    auto& relaxation = *m_relaxations[t_relaxation_id];
    auto& n_added = m_n_lazy_cuts_in_relaxation[t_relaxation_id];
    for (const unsigned int n = m_lazy_cuts.size() ; n_added < n ; ++n_added) {
        relaxation.add_ctr(TempCtr(m_lazy_cuts[n_added]));
    }
}

template <class NodeInfoT>
bool idol::Optimizers::BranchAndBound<NodeInfoT>::add_user_cut(const TempCtr& t_cut) {
    auto cut = t_cut;
    m_presolve.forward_cut(cut);
    const unsigned int relaxation_id = current_relaxation_id();
    if (m_n_threads > 1) {
        m_shared_user_cuts.emplace_back(relaxation_id, cut);
    }
    return m_user_cut_pools[relaxation_id].add_cut(cut, *m_relaxations[relaxation_id]);
}

template <class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::add_shared_user_cuts_to_pool(unsigned int t_relaxation_id) {
    // A user cut is valid in every node: the cuts of the other relaxations are recycled when violated.
    auto& n_added = m_n_shared_user_cuts_in_pool[t_relaxation_id];
    for (const unsigned int n = m_shared_user_cuts.size() ; n_added < n ; ++n_added) {
        const auto& [relaxation_id, cut] = m_shared_user_cuts[n_added];
        if (relaxation_id != t_relaxation_id) {
            m_user_cut_pools[t_relaxation_id].add_cut_to_pool(cut, *m_relaxations[t_relaxation_id]);
        }
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::submit_heuristic_solution(NodeInfoT* t_info) {

    // The pointer becomes owned by this function on entry. Wrapping in a
    // unique_ptr guarantees it is released on every exit path, including
    // the two calls below that can throw before ownership is transferred
    // to Node::create_detached_node.
    std::unique_ptr<NodeInfoT> info_guard(t_info);

    if (!is_original_feasible(*info_guard)) {
        return;
    }
    // An incomplete solution (e.g., first-stage decisions of a robust problem) comes with its objective value.
    if (info_guard->has_complete_solution()) {
        info_guard->primal_solution().set_objective_value(
            evaluate(parent().get_obj_expr(), info_guard->primal_solution()));
    }
    m_presolve.forward_primal(info_guard->primal_solution());

    // create_detached_node takes ownership via shared_ptr.
    auto t_node = Node<NodeInfoT>::create_detached_node(info_guard.release());

    if (t_node.info().best_obj() > get_best_obj()) {
        return;
    }

    const bool temporary_point = m_temporary_point;
    m_temporary_point = false;
    m_plunging_in_progress = false;
    SideEffectRegistry registry;
    try {
        registry = call_callbacks(IncumbentSolution, t_node, -1);
    } catch (...) {
        m_temporary_point = temporary_point;
        throw;
    }
    m_temporary_point = temporary_point;

    if (registry.n_added_lazy_cuts > 0) {
        return;
    }

    set_as_incumbent(t_node);

}

template<class NodeInfoT>
idol::SideEffectRegistry
idol::Optimizers::BranchAndBound<NodeInfoT>::call_callbacks(CallbackEvent t_event, const Optimizers::BranchAndBound<NodeInfoT>::TreeNode &t_node, unsigned int t_relaxation_id) {

    if (!m_callback) {
        return {};
    }

    ModelingLock::Section::Enter enter(m_strategy_section);

    Model* relaxation = nullptr;
    if (t_relaxation_id != -1) {
        relaxation = m_relaxations[t_relaxation_id].get();
    }

    return m_callback->operator()(this, t_event, t_node, relaxation);
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::add_callback(BranchAndBoundCallback<NodeInfoT> *t_cb) {
    m_callback->add_callback(t_cb);
}

template <class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::add_presolver(const Presolvers::AbstractPresolver& t_presolver) {
    m_presolve.add(t_presolver);
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::build() {

}

template<class NodeInfoT>
idol::Optimizers::BranchAndBound<NodeInfoT>::BranchAndBound(const Model &t_model,
                                                      const OptimizerFactory& t_node_optimizer,
                                                      const BranchingRuleFactory<NodeInfoT>& t_branching_rule_factory,
                                                      const NodeSelectionRuleFactory<NodeInfoT>& t_node_selection_rule_factory,
                                                      AbstractBranchAndBoundCallbackI<NodeInfoT>* t_callback,
                                                      const Logs::BranchAndBound::Factory<NodeInfoT>& t_logger_factory)
    : Algorithm(t_model),
      m_relaxation_optimizer_factory(t_node_optimizer.clone()),
      m_branching_rule(t_branching_rule_factory(*this)),
      m_node_selection_rule(t_node_selection_rule_factory(*this)),
      m_callback(t_callback),
      m_logger(t_logger_factory.operator()(*this)),
      m_incumbents(m_solution_pool_size) {

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::create_relaxations() {

    const auto &original_model = working_model();

    m_relaxations.clear();
    m_relaxations.reserve(m_n_threads);

    m_node_updators.clear();
    m_node_updators.reserve(m_n_threads);

    m_user_cut_pools.clear();
    m_user_cut_pools.resize(m_n_threads);
    m_lazy_cuts.clear();
    m_n_lazy_cuts_in_relaxation.assign(m_n_threads, 0);
    m_shared_user_cuts.clear();
    m_n_shared_user_cuts_in_pool.assign(m_n_threads, 0);

    m_shared_information.reset(m_n_threads > 1 ? new SharedInformation() : nullptr);

    for (unsigned int i = 0 ; i < m_n_threads ; ++i) {
        auto* relaxation = original_model.clone();
        relaxation->use(*m_relaxation_optimizer_factory);
        m_relaxations.emplace_back(relaxation);
        m_node_updators.emplace_back(dynamic_cast<NodeUpdator<NodeInfoT>*>(NodeInfoT::create_updator(working_model(), *relaxation)));
        SharesInformation::give_if_supported(relaxation->optimizer(), m_shared_information.get());
    }

}

template<class NodeInfoT>
idol::Node<NodeInfoT> idol::Optimizers::BranchAndBound<NodeInfoT>::create_root_node() {

    NodeInfoT* node_info = nullptr;
    if (m_root_node_info) {
        node_info = m_root_node_info->clone();
    } else if constexpr (std::is_default_constructible_v<NodeInfoT>) {
        node_info = new NodeInfoT();
    } else {
        throw Exception("The given node info class has no default constructor and no root node info has been given.");
    }
    auto root_node = Node<NodeInfoT>::create_root_node(node_info);
    assert(root_node.id() == 0);
    ++m_n_created_nodes;

    return root_node;

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::hook_before_optimize() {
    Algorithm::hook_before_optimize();

    // Reset solution
    set_status(Loaded);
    set_reason(NotSpecified);
    // The best-bound stop is a pruning cutoff: nodes whose bound reaches it cannot improve on it.
    // The best-objective stop is checked when an incumbent is accepted; neither creates a bound.
    set_best_bound(-Inf);
    set_best_obj(std::min(+Inf, get_param_best_bound_stop()));
    m_incumbents.clear();

    detect_integer_objective();

    m_n_created_nodes = 0;
    m_n_solved_nodes = 0;
    m_n_active_nodes = 0;
    m_temporary_point = false;
    m_current_solution_index = 0;

    m_root_node_best_bound = -Inf;
    m_root_node_best_obj = Inf;

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::hook_optimize() {

    if (get_param_logs()) {
        parent().print_statistics(std::cout);
    }

    if (!m_presolve.empty()) {
        m_presolved_model.reset(parent().clone());
        const auto presolve_status = m_presolve.execute(*m_presolved_model, get_param_logs(), [this] {
            return is_terminated() || get_remaining_time() <= 0;
        });
        if (presolve_status == Presolvers::Status::Infeasible) {
            set_status(Infeasible);
            set_reason(Proved);
            set_best_bound(Inf);
            return;
        }
        if (presolve_status == Presolvers::Status::Interrupted) {
            set_status(Unknown);
            set_reason(get_remaining_time() <= 0 ? TimeLimit : Interrupted);
            return;
        }
    }

    create_relaxations();

    m_branching_rule->initialize();
    if (m_plunging_branching_rule) { m_plunging_branching_rule->initialize(); }
    for (auto& node_updator : m_node_updators) {
        node_updator->initialize();
    }
    m_callback->initialize(this);

    m_logger->initialize();

    auto root_node = create_root_node();

    SetOfActiveNodes active_nodes;

    if (m_node_evaluation == NodeEvaluation::OnSelection &&
        !m_node_selection_rule->supports_pending_nodes()) {
        throw Exception("The node selection rule cannot select unevaluated nodes.");
    }

    if (m_plunging) {
        m_plunging_in_progress = true;
        std::vector<TreeNode> pending;
        const bool explore_children = evaluate_node(root_node, 0, 0);

        if (explore_children && !is_terminated()) {
            if (gap_is_closed()) {
                active_nodes.emplace(root_node);
            } else if (!has_incumbent()) {
                initial_plunge(root_node, pending);
            } else if (m_node_evaluation == NodeEvaluation::OnSelection) {
                append_children(root_node, pending, false);
            } else {
                active_nodes.emplace(root_node);
            }
        }
        m_plunging_in_progress = false;

        if (m_node_evaluation == NodeEvaluation::OnSelection) {
            for (auto& node : pending) {
                if (m_node_evaluation_probe_iterations > 0 && !is_terminated() && !gap_is_closed() &&
                    node.info().best_bound() < get_best_obj() - get_tol_mip_absolute_gap()) {
                    const bool already_probed = [&] {
                        if constexpr (requires { node.info().has_conclusive_probe(); }) {
                            return node.info().has_conclusive_probe();
                        }
                        return false;
                    }();
                    if (!already_probed) { probe_node(node); }
                }
                active_nodes.emplace(std::move(node));
            }
            explore_on_selection(active_nodes);
        } else {
            for (unsigned int i = 0; i < pending.size(); ++i) {
                if (is_terminated() || gap_is_closed()) {
                    for (; i < pending.size(); ++i) { active_nodes.emplace(std::move(pending[i])); }
                    break;
                }
                auto& node = pending[i];
                const double bound = node.info().best_bound();
                if (bound >= get_best_obj() - get_tol_mip_absolute_gap()) { continue; }
                m_n_active_nodes = active_nodes.size() + pending.size() - i - 1;
                if (evaluate_node(node, 0, 0)) { active_nodes.emplace(std::move(node)); }
            }
            if (!is_terminated() && !gap_is_closed()) { explore_active_nodes(active_nodes, 0, 0); }
        }
    } else if (m_node_evaluation == NodeEvaluation::OnSelection) {
        active_nodes.emplace(root_node);
        explore_on_selection(active_nodes);
    } else {
        explore(root_node, 0, active_nodes, 0);
    }

    if (active_nodes.empty() && !is_terminated()) {
        set_best_bound(get_best_obj());
        if (!has_incumbent() && is_pos_inf(get_best_obj())) {
            set_reason(Proved);
        }
    }

    // Without an incumbent, a finite best objective can only be the best-bound stop cutoff.
    if (!has_incumbent() && !is_pos_inf(get_best_obj()) && !is_neg_inf(get_best_obj())) {
        set_best_obj(Inf);
        if (get_reason() == NotSpecified) {
            set_reason(ObjLimit);
        }
    }

    if (is_terminated() && get_reason() == NotSpecified) {
        set_reason(get_remaining_time() <= 0 ? TimeLimit : Interrupted);
    }

    for (auto& node_updator : m_node_updators) {
        node_updator->clear();
    }

    if (get_status() == Unknown) {
        return;
    }

    if (!has_incumbent()) {

        if (get_status() == Infeasible) {
            return;
        }

        if (get_reason() != Proved) {
            set_status(Unknown);
            return;
        }

        if (is_pos_inf(get_best_obj())) {
            set_status(Infeasible);
            set_reason(Proved);
            return;
        }

        if (is_neg_inf(get_best_obj())) {
            set_status(Unbounded);
            return;
        }

    }

    set_status(Feasible);

    if (gap_is_closed()) {
        set_status(Optimal);
        set_reason(Proved);
        return;
    }

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::hook_after_optimize() {

    Optimizer::hook_after_optimize();

    log_after_termination();

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::explore(
                                                    TreeNode &t_node,
                                                    unsigned int t_relaxation_id,
                                                    SetOfActiveNodes & t_active_nodes,
                                                    unsigned int t_step) {

    if (is_terminated() || gap_is_closed()) { return; }

    if (t_node.level() > 0) {
        const double raw_lower_bound = t_node.info().best_bound();
        const double lower_bound = m_has_integer_objective && !is_integer(raw_lower_bound, get_tol_integer())
                                   ? std::ceil(raw_lower_bound) : raw_lower_bound;
        if (lower_bound >= get_best_obj() - get_tol_mip_absolute_gap()) { return; }
    }

    const bool explore_children = evaluate_node(t_node, t_relaxation_id, t_step);
    if (is_terminated() || !explore_children) { return; }

    t_active_nodes.emplace(t_node);

    if (gap_is_closed()) { return; }

    explore_active_nodes(t_active_nodes, t_relaxation_id, t_step);
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::explore_active_nodes(
        SetOfActiveNodes& t_active_nodes, unsigned int t_relaxation_id, unsigned int t_step) {

    if (m_n_threads > 1 && t_step == 0) {
        explore_in_parallel(t_active_nodes);
        return;
    }

    const unsigned int max_levels = m_steps.at(t_step);

    for (unsigned int level = 0 ; level < max_levels ; ++level) {

        prune_nodes_by_bound(t_active_nodes);

        if (t_step == 0) {
            update_lower_bound(t_active_nodes);
            m_n_active_nodes = t_active_nodes.size();
        }

        if (t_active_nodes.empty()) { break; }

        if (is_terminated() || gap_is_closed()) { break; }

        auto selected_node = select_node_for_branching(t_active_nodes);

        auto children = create_child_nodes(selected_node);

        const unsigned int n_children = children.size();

        std::vector<SetOfActiveNodes> active_nodes(n_children);

        for (unsigned int q = 0 ; q < n_children ; ++q) {
            explore(children[q], t_relaxation_id, active_nodes[q], t_step + 1);
        }

        for (unsigned int q = 0 ; q < n_children ; ++q) {
            backtrack(t_active_nodes, active_nodes[q]);
        }

        // A child interrupted before it was evaluated is not active: keeping its parent keeps the active nodes
        // covering the unexplored region, so that their lowest bound remains a valid bound.
        if (is_terminated() || gap_is_closed()) {
            t_active_nodes.emplace(std::move(selected_node));
            break;
        }

    }

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::explore_in_parallel(SetOfActiveNodes& t_active_nodes) {

    // Each thread repeatedly takes an active node, creates its child nodes and explores their sub-trees, as in
    // explore_active_nodes, with its own relaxation. Until they return to the active nodes, the bound of the node
    // covers the sub-trees: it takes part in the lower bound.
    std::vector<double> bound_of_node_in_progress(m_n_threads, Inf);
    unsigned int n_nodes_in_progress = 0;
    std::condition_variable has_changed;
    std::exception_ptr error;

    const auto lowest_bound_in_progress = [&] {
        return *std::min_element(bound_of_node_in_progress.begin(), bound_of_node_in_progress.end());
    };

    const auto explore_from_thread = [&](unsigned int t_relaxation_id) {

        ModelingLock::Worker worker;
        ModelingLock::Hold hold;
        m_threads[t_relaxation_id] = std::this_thread::get_id();

        try {

            while (true) {

                prune_nodes_by_bound(t_active_nodes);
                update_lower_bound(t_active_nodes, lowest_bound_in_progress());
                m_n_active_nodes = t_active_nodes.size() + n_nodes_in_progress;

                if (error || is_terminated() || gap_is_closed()) { break; }

                if (t_active_nodes.empty()) {
                    if (n_nodes_in_progress == 0) { break; }
                    ModelingLock::wait(has_changed);
                    continue;
                }

                auto selected_node = select_node_for_branching(t_active_nodes);
                bound_of_node_in_progress[t_relaxation_id] = selected_node.info().best_bound();
                ++n_nodes_in_progress;

                auto children = create_child_nodes(selected_node);

                for (auto& child : children) {
                    SetOfActiveNodes active_nodes;
                    explore(child, t_relaxation_id, active_nodes, 1);
                    backtrack(t_active_nodes, active_nodes);
                    has_changed.notify_all();
                }

                // As in explore_active_nodes: the parent of an unexplored child remains active.
                if (is_terminated() || gap_is_closed()) {
                    t_active_nodes.emplace(std::move(selected_node));
                }

                bound_of_node_in_progress[t_relaxation_id] = Inf;
                --n_nodes_in_progress;
                has_changed.notify_all();

            }

        } catch (...) {
            if (!error) { error = std::current_exception(); }
        }

        has_changed.notify_all();

    };

    m_threads.assign(m_n_threads, std::thread::id());

    {
        std::vector<std::thread> threads;
        threads.reserve(m_n_threads);
        for (unsigned int k = 0 ; k < m_n_threads ; ++k) {
            threads.emplace_back(explore_from_thread, k);
        }
        ModelingLock::Release release;
        for (auto& thread : threads) {
            thread.join();
        }
    }

    m_threads.clear();

    if (error) {
        std::rethrow_exception(error);
    }

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::inherit_child_bound(
        TreeNode& t_child, const TreeNode& t_parent) {
    if constexpr (requires(NodeInfoT& t_info, double t_bound) {
        t_info.inherit_best_bound(t_bound);
        t_info.best_bound();
    }) {
        t_child.info().inherit_best_bound(std::max(t_child.info().best_bound(), t_parent.info().best_bound()));
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::append_children(
        const TreeNode& t_parent, std::vector<TreeNode>& t_pending, bool t_plunging_rule) {
    auto children = create_child_nodes(t_parent, t_plunging_rule);
    for (auto& child : children) {
        inherit_child_bound(child, t_parent);
        t_pending.emplace_back(std::move(child));
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::initial_plunge(
        TreeNode& t_root_node, std::vector<TreeNode>& t_pending) {
    const auto& rule = m_plunging_branching_rule ? *m_plunging_branching_rule : *m_branching_rule;
    if (!rule.covers_parent()) {
        throw Exception("Plunging requires a branching rule whose children cover the parent node.");
    }
    TreeNode current = t_root_node;

    for (unsigned int evaluated = 0; evaluated < m_plunging_node_limit; ++evaluated) {
        if (is_terminated() || gap_is_closed() || has_incumbent()) { break; }

        auto children = create_child_nodes(current, true);
        if (children.empty()) { break; }

        for (unsigned int i = 1; i < children.size(); ++i) {
            inherit_child_bound(children[i], current);
            t_pending.emplace_back(std::move(children[i]));
        }

        auto preferred = std::move(children.front());
        inherit_child_bound(preferred, current);
        m_n_active_nodes = t_pending.size();
        const bool explore_children = evaluate_node(preferred, 0, 0);
        if (explore_children && (is_terminated() || gap_is_closed())) {
            t_pending.emplace_back(std::move(preferred));
            break;
        }
        if (!explore_children) { break; }

        if (has_incumbent() || evaluated + 1 == m_plunging_node_limit) {
            m_plunging_in_progress = false;
            append_children(preferred, t_pending, false);
            break;
        }
        current = std::move(preferred);
    }
}

template<class NodeInfoT>
bool idol::Optimizers::BranchAndBound<NodeInfoT>::evaluate_node(TreeNode& t_node,
                                                                 unsigned int t_relaxation_id,
                                                                 unsigned int t_step) {
    bool reoptimize_flag;
    bool explore_children_flag;

    do {

        solve(t_node, t_relaxation_id, t_step);

        if (is_terminated()) { return false; }

        analyze(t_node, t_relaxation_id, &explore_children_flag, &reoptimize_flag);

        log_node_after_solve(t_node);

    } while (reoptimize_flag);

    ++m_n_solved_nodes;

    return !is_terminated() && explore_children_flag;
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::explore_on_selection(
        SetOfActiveNodes& t_active_nodes) {

    while (!t_active_nodes.empty() && !is_terminated() && !gap_is_closed()) {
        prune_nodes_by_bound(t_active_nodes);
        if (t_active_nodes.empty()) { break; }

        update_lower_bound(t_active_nodes);
        m_n_active_nodes = t_active_nodes.size();

        auto node = select_node_for_branching(t_active_nodes);
        const bool explore_children = evaluate_node(node, 0, 0);
        if (is_terminated()) {
            t_active_nodes.emplace(std::move(node));
            break;
        }
        if (!explore_children) { continue; }
        if (gap_is_closed()) {
            t_active_nodes.emplace(std::move(node));
            break;
        }

        auto children = create_child_nodes(node);
        for (auto& child : children) {
            if constexpr (requires(NodeInfoT& t_info, double t_bound) { t_info.inherit_best_bound(t_bound); }) {
                // A child's feasible region is contained in its parent's region.
                child.info().inherit_best_bound(std::max(child.info().best_bound(), node.info().best_bound()));
            } else {
                throw Exception("Deferred node evaluation requires node info with inherit_best_bound(double).");
            }
            const bool already_probed = [&] {
                if constexpr (requires { child.info().has_conclusive_probe(); }) {
                    return child.info().has_conclusive_probe();
                }
                return false;
            }();
            if (m_node_evaluation_probe_iterations > 0 && !already_probed &&
                child.info().best_bound() < get_best_obj() - get_tol_mip_absolute_gap()) {
                probe_node(child);
                if (is_terminated()) { break; }
            }
            t_active_nodes.emplace(std::move(child));
        }
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::probe_node(TreeNode& t_node) {
    auto& relaxation = *m_relaxations[0];
    auto& optimizer = relaxation.optimizer();
    const unsigned int user_limit = optimizer.get_param_iteration_limit();

    m_node_updators[0]->prepare(t_node);
    optimizer.set_param_iteration_limit(std::min(user_limit, m_node_evaluation_probe_iterations));
    try {
        with_nested_resource_limits(*this, optimizer, [&] { relaxation.optimize(); });
    } catch (...) {
        optimizer.set_param_iteration_limit(user_limit);
        throw;
    }
    optimizer.set_param_iteration_limit(user_limit);

    apply_node_probe_result(t_node.info(), node_probe_result(relaxation));

    if (get_remaining_time() <= 0.) {
        set_reason(TimeLimit);
        terminate();
        return;
    }

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::solve(TreeNode& t_node,
                                                        unsigned int t_relaxation_id,
                                                        unsigned int t_step) {

    auto& node_updator = *m_node_updators[t_relaxation_id];
    auto& relaxation = *m_relaxations[t_relaxation_id];

    relaxation.optimizer().set_param_best_bound_stop(std::min(get_best_obj(), get_param_best_bound_stop()));
    auto& optimizer = relaxation.optimizer();

    node_updator.prepare(t_node);

    // TODO call callback "before node"

    /*
    for (const auto& var : working_model().vars()) {
        const double lb = relaxation.get_var_lb(var);
        const double ub = relaxation.get_var_ub(var);
        if (lb > ub + Tolerance::Integer) {
            std::cerr << "Inconsistent bounds for variable " << var << ": " << lb << " > " << ub << std::endl;
        }
    }
    */

    add_lazy_cuts_to_relaxation(t_relaxation_id);
    m_user_cut_pools[t_relaxation_id].clean_up(relaxation);

    const unsigned int thread_limit = m_threads.empty()
                                      ? get_param_thread_limit()
                                      : std::max(1u, get_param_thread_limit() / m_n_threads);
    const auto optimize_relaxation = [&] {
        with_nested_resource_limits(*this, optimizer, thread_limit, [&] { relaxation.optimize(); });
    };

    bool reached_checkpoint = false;
    if (t_node.level() == 0 && m_root_checkpoint) {
        const unsigned int user_iteration_limit = optimizer.get_param_iteration_limit();
        const double user_time_limit = optimizer.get_param_time_limit();
        const auto [checkpoint_iterations, checkpoint_time] = *m_root_checkpoint;
        const bool artificial_iteration_limit = checkpoint_iterations < user_iteration_limit;
        const bool artificial_time_limit = checkpoint_time < user_time_limit && checkpoint_time < get_remaining_time();

        if (artificial_iteration_limit || artificial_time_limit) {
            try {
                optimizer.set_param_iteration_limit(std::min(user_iteration_limit, checkpoint_iterations));
                optimizer.set_param_time_limit(std::min(user_time_limit, checkpoint_time));
                optimize_relaxation();
            } catch (...) {
                optimizer.set_param_iteration_limit(user_iteration_limit);
                optimizer.set_param_time_limit(user_time_limit);
                throw;
            }
            optimizer.set_param_iteration_limit(user_iteration_limit);
            optimizer.set_param_time_limit(user_time_limit);

            reached_checkpoint = (artificial_iteration_limit && relaxation.get_reason() == IterLimit) ||
                                 (artificial_time_limit && relaxation.get_reason() == TimeLimit);
        } else {
            optimize_relaxation();
        }
    } else {
        optimize_relaxation();
    }

    if (reached_checkpoint && get_remaining_time() <= 0.) {
        set_reason(TimeLimit);
        terminate();
        return;
    }

    if (reached_checkpoint) {
        if (relaxation.get_n_solutions() > 0 &&
            (relaxation.get_status() == Feasible || relaxation.get_status() == Optimal)) {
            t_node.info().save(working_model(), relaxation);
            m_temporary_point = true;
            try {
                if (is_valid(t_node)) {
                    const auto effects = call_callbacks(IncumbentSolution, t_node, t_relaxation_id);
                    if (effects.n_added_lazy_cuts == 0 && effects.n_added_user_cuts == 0) {
                        set_as_incumbent(t_node);
                    }
                } else {
                    call_callbacks(InvalidSolution, t_node, t_relaxation_id);
                }
            } catch (...) {
                m_temporary_point = false;
                throw;
            }
            m_temporary_point = false;

            if (is_terminated()) { return; }
            node_updator.prepare(t_node);
        }

        call_callbacks(RootCheckpoint, t_node, t_relaxation_id);

        if (is_terminated()) { return; }
        node_updator.prepare(t_node);

        if (get_remaining_time() <= 0.) {
            set_reason(TimeLimit);
            terminate();
            return;
        }

        optimizer.set_param_best_bound_stop(std::min(get_best_obj(), get_param_best_bound_stop()));
        optimize_relaxation();
    }

    t_node.info().save(working_model(), relaxation);

    ModelingLock::Section::Enter enter(m_strategy_section);
    m_branching_rule->on_node_solved(t_node);
    m_node_selection_rule->on_node_solved(t_node);
    if (m_plunging_in_progress && m_plunging_branching_rule) {
        m_plunging_branching_rule->on_node_solved(t_node);
    }

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::analyze(const BranchAndBound::TreeNode &t_node, unsigned int t_relaxation_id, bool* t_explore_children_flag, bool* t_reoptimize_flag) {

    *t_explore_children_flag = false;
    *t_reoptimize_flag = false;

    const auto& status = t_node.info().status();
    const auto& reason = t_node.info().reason();

    if (t_node.level() == 0 && (status == Optimal || status == Feasible)) {
        m_root_node_best_bound = t_node.info().best_bound();
        set_best_bound(std::max(m_root_node_best_bound, get_best_bound()));
    }

    if (get_best_bound() > get_best_obj()) {
        set_status(Unknown);
        set_reason(NotSpecified);
        terminate();
        return;
    }

    if (get_remaining_time() == 0 || reason == TimeLimit) {
        set_reason(TimeLimit);
        terminate();
        return;
    }

    if (status == Unbounded) {
        set_reason(Proved);
        set_best_obj(-Inf);
        terminate();
        return;
    }

    if (status == Infeasible || status == InfOrUnbnd) {

        if (t_node.level() == 0) {
            set_status(status);
            set_reason(reason);
        }

        call_callbacks(PrunedSolution, t_node, t_relaxation_id);
        return;
    }

    if (reason == ObjLimit) {
        call_callbacks(PrunedSolution, t_node, t_relaxation_id);
        return;
    }

    if (status == Unknown) {
        set_status(Unknown);
        set_reason(reason);
        terminate();
        call_callbacks(PrunedSolution, t_node, t_relaxation_id);
        return;
    }

    if (status == Loaded) {

        set_status(Unknown);
        set_reason(NotSpecified);
        terminate();
        call_callbacks(PrunedSolution, t_node, t_relaxation_id);
        return;
    }

    if (t_node.info().best_bound() < get_best_obj()) {

        if (is_valid(t_node)) {

            auto side_effects = call_callbacks(IncumbentSolution, t_node, t_relaxation_id);

            if (side_effects.n_added_user_cuts > 0 || side_effects.n_added_lazy_cuts > 0) {
                *t_reoptimize_flag = true;
                return;
            }

            set_as_incumbent(t_node);
            return;

        }

    } else {

        call_callbacks(PrunedSolution, t_node, t_relaxation_id);
        return;

    }

    add_shared_user_cuts_to_pool(t_relaxation_id);
    const unsigned int recycled_user_cuts = m_user_cut_pools[t_relaxation_id].recycle(t_node.info().primal_solution(), *m_relaxations[t_relaxation_id], get_tol_feasibility());
    if (recycled_user_cuts > 0) {
        *t_reoptimize_flag = true;
        return;
    }

    auto side_effects = call_callbacks(InvalidSolution, t_node, t_relaxation_id);

    if (t_node.level() == 0) {
        m_root_node_best_obj = get_best_obj();
    }

    if (side_effects.n_added_lazy_cuts > 0 || side_effects.n_added_user_cuts > 0 || side_effects.n_added_local_variable_branching > 0) {
        *t_reoptimize_flag = true;
        return;
    }

    *t_explore_children_flag = true;

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::set_as_incumbent(const BranchAndBound::TreeNode &t_node) {
    NodeInfoT* incumbent_info = t_node.info().clone();
    m_presolve.recover_primal(incumbent_info->primal_solution());
    if (!is_original_feasible(*incumbent_info)) {
        delete incumbent_info;
        set_status(Unknown);
        set_reason(Numerical);
        terminate();
        return;
    }
    m_incumbents.push(TreeNode::create_detached_node(incumbent_info));
    set_best_obj(t_node.info().best_obj());
    set_status(Feasible);

    if (get_best_obj() <= get_param_best_obj_stop()) {
        set_reason(ObjLimit);
        terminate();
    }
}

template<class NodeInfoT>
bool idol::Optimizers::BranchAndBound<NodeInfoT>::is_original_feasible(const NodeInfoT& t_info) const {
    const auto& t_point = t_info.primal_solution();
    const double tolerance = get_tol_feasibility();
    for (const auto& var : parent().vars()) {
        if (!t_info.has_value(var)) {
            continue;
        }
        const double value = t_point.get(var);
        if (value < parent().get_var_lb(var) - tolerance || value > parent().get_var_ub(var) + tolerance)
            return false;
        if (parent().get_var_type(var) != Continuous && !is_integer(value, get_tol_integer()))
            return false;
    }
    if (!t_info.has_complete_solution()) {
        return true;
    }
    for (const auto& ctr : parent().ctrs()) {
        const double activity = evaluate(parent().get_ctr_row(ctr), t_point);
        const double rhs = parent().get_ctr_rhs(ctr);
        switch (parent().get_ctr_type(ctr)) {
            case LessOrEqual: if (activity > rhs + tolerance) return false; break;
            case GreaterOrEqual: if (activity < rhs - tolerance) return false; break;
            case Equal: if (!equals(activity, rhs, tolerance)) return false; break;
        }
    }
    for (const auto& ctr : parent().qctrs()) {
        const double activity = evaluate(parent().get_qctr_expr(ctr), t_point);
        if (!idol::is(activity, parent().get_qctr_type(ctr), 0., tolerance)) return false;
    }
    for (const auto& ctr : parent().sosctrs()) {
        std::vector<std::pair<double, bool>> entries;
        const auto& variables = parent().get_sosctr_vars(ctr);
        const auto& weights = parent().get_sosctr_weights(ctr);
        entries.reserve(variables.size());
        for (unsigned int i = 0; i < variables.size(); ++i)
            entries.emplace_back(weights[i], !is_zero(t_point.get(variables[i]), tolerance));
        std::ranges::sort(entries);
        std::vector<unsigned int> nonzero;
        for (unsigned int i = 0; i < entries.size(); ++i)
            if (entries[i].second) nonzero.emplace_back(i);
        if (parent().is_sos1(ctr)) {
            if (nonzero.size() > 1) return false;
        } else if (nonzero.size() > 2 ||
                   (nonzero.size() == 2 && nonzero[1] != nonzero[0] + 1)) {
            return false;
        }
    }
    return true;
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update_lower_bound(const BranchAndBound::SetOfActiveNodes &t_active_nodes,
                                                                     double t_bound_of_nodes_in_progress) {

    if (t_active_nodes.empty() && is_pos_inf(t_bound_of_nodes_in_progress)) { return; }

    const double raw_lower_bound = t_active_nodes.empty() ? t_bound_of_nodes_in_progress
                                   : std::min(t_active_nodes.by_objective_value().begin()->info().best_bound(), t_bound_of_nodes_in_progress);
    // A node in progress may have a bound above the best objective, found meanwhile: it is pruned when it returns.
    const double lower_bound = std::min(get_best_obj(),
                                        m_has_integer_objective ? std::ceil(raw_lower_bound - get_tol_integer()) : raw_lower_bound);
    if (lower_bound > get_best_bound()) {
        set_best_bound(lower_bound);
    }

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::prune_nodes_by_bound(BranchAndBound::SetOfActiveNodes& t_active_nodes) {

    const double upper_bound = get_best_obj();

    auto it = t_active_nodes.by_objective_value().begin();
    auto end = t_active_nodes.by_objective_value().end();

    while (it != end) {

        const auto& node = *it;
        const double raw_lower_bound = node.info().best_bound();
        const double lower_bound = m_has_integer_objective && !is_integer(raw_lower_bound, get_tol_integer()) ? std::ceil(raw_lower_bound) : raw_lower_bound;

        if (lower_bound >= upper_bound - get_tol_mip_absolute_gap()) {
            it = t_active_nodes.erase(it);
            end = t_active_nodes.by_objective_value().end();
        } else {
            break;
        }

    }

}

template<class NodeInfoT>
idol::Node<NodeInfoT>
idol::Optimizers::BranchAndBound<NodeInfoT>::select_node_for_branching(BranchAndBound::SetOfActiveNodes &t_active_nodes) {
    auto iterator = m_node_selection_rule->operator()(t_active_nodes);
    auto result = *iterator;
    t_active_nodes.erase(iterator);
    return result;
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::write(const std::string &t_name) {
    m_relaxations.front()->write(t_name);
}

template<class NodeInfoT>
std::vector<idol::Node<NodeInfoT>> idol::Optimizers::BranchAndBound<NodeInfoT>::create_child_nodes(
        const BranchAndBound::TreeNode &t_node, bool t_plunging_rule) {

    ModelingLock::Section::Enter enter(m_strategy_section);

    auto& rule = t_plunging_rule && m_plunging_branching_rule ? *m_plunging_branching_rule : *m_branching_rule;
    auto children_info = rule.create_child_nodes(t_node);

    std::vector<Node<NodeInfoT>> result;
    result.reserve(children_info.size());

    for (auto* ptr_to_info : children_info) {
        result.emplace_back(ptr_to_info, m_n_created_nodes++, t_node);
    }

    rule.on_nodes_have_been_created();

    return result;
}

template<class NodeInfoT>
bool idol::Optimizers::BranchAndBound<NodeInfoT>::gap_is_closed() const {
    return get_relative_gap() <= get_tol_mip_relative_gap()
           || get_absolute_gap() <= get_tol_mip_absolute_gap();
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::backtrack(BranchAndBound::SetOfActiveNodes &t_actives_nodes,
                                                      SetOfActiveNodes &t_sub_active_nodes) {

    t_actives_nodes.merge(std::move(t_sub_active_nodes));

}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::update() {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->update();
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::remove(const Ctr &t_ctr) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->remove(t_ctr);
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::remove(const Var &t_var) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->remove(t_var);
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::add(const Ctr &t_ctr) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->add(t_ctr);
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::add(const Var &t_var) {
    if (invalidate_presolved_state()) { return; }
    for (auto& relaxation : m_relaxations) {
        relaxation->add(t_var);
    }
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::set_best_obj(double t_value) {
    Algorithm::set_best_obj(t_value);
    //assert(get_best_bound() <= get_best_obj() + get_tol_mip_absolute_gap());
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::set_best_bound(double t_value) {
    Algorithm::set_best_bound(t_value);
    //assert(get_best_bound() <= get_best_obj() + get_tol_mip_absolute_gap());
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::set_reason(idol::SolutionReason t_reason) {
    Algorithm::set_reason(t_reason);
}

template<class NodeInfoT>
void idol::Optimizers::BranchAndBound<NodeInfoT>::set_status(idol::SolutionStatus t_status) {
    Algorithm::set_status(t_status);
}

#endif //IDOL_OPTIMIZERS_BRANCHANDBOUND_H
