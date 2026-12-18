//
// Created by henri on 18.10.23.
//

#ifndef IDOL_DEFAULTNODEINFO_H
#define IDOL_DEFAULTNODEINFO_H

#include "idol/mixed-integer/modeling/models/Model.h"
#include "DefaultNodeUpdator.h"
#include "BranchingDecision.h"

namespace idol {
    class DefaultNodeInfo;

    namespace Optimizers {
        template<class NodeInfoT> class BranchAndBound;
    }
}

class idol::DefaultNodeInfo {
public:
    DefaultNodeInfo() = default;

    virtual ~DefaultNodeInfo() = default;

    [[nodiscard]] SolutionStatus status() const { return m_primal_solution.status(); }

    [[nodiscard]] SolutionReason reason() const { return m_primal_solution.reason(); }

    [[nodiscard]] bool has_best_obj() const { return m_primal_solution.has_objective_value(); }

    [[nodiscard]] double best_obj() const { return m_primal_solution.objective_value(); }

    [[nodiscard]] double best_bound() const { return m_best_bound; }

    void inherit_best_bound(double t_parent_bound) { m_best_bound = t_parent_bound; }

    [[nodiscard]] double selection_score() const { return m_selection_score.value_or(m_best_bound); }

    void set_selection_score(double t_score) { m_selection_score = t_score; }

    void mark_conclusive_probe() { m_has_conclusive_probe = true; }

    [[nodiscard]] bool has_conclusive_probe() const { return m_has_conclusive_probe; }

    [[nodiscard]] double sum_of_infeasibilities() const { return m_sum_of_infeasibilities.value(); }

    [[nodiscard]] const auto& primal_solution() const { return m_primal_solution; }

    auto& primal_solution() { return m_primal_solution; }

    void set_primal_solution(PrimalPoint t_primal_solution) { m_primal_solution = std::move(t_primal_solution); }

    virtual void save(const Model& t_original_formulation, const Model& t_model);

    /**
     * Whether the solution of the node gives a value to every variable of the original model. When it does not (e.g.,
     * a robust problem whose recourse depends on the uncertainty), the branch-and-bound only checks the variables that
     * have a value, keeps the objective value of submitted solutions, and does not report the other variables.
     */
    [[nodiscard]] virtual bool has_complete_solution() const { return true; }

    /** Whether the solution of the node gives a value to this variable. */
    [[nodiscard]] virtual bool has_value(const Var& t_var) const { return true; }

    [[nodiscard]] virtual DefaultNodeInfo* create_child() const;

    void add_branching_variable(const Var& t_var, CtrType t_type, double t_bound);

    void add_branching_constraint(const Ctr &t_ctr, TempCtr t_temporary_constraint);

    [[nodiscard]] auto variable_branching_decisions() const { return ConstIteratorForward(m_variable_branching_decisions); }

    [[nodiscard]] auto constraint_branching_decisions() const { return ConstIteratorForward(m_constraint_branching_decisions); }

    static DefaultNodeUpdator<DefaultNodeInfo>* create_updator(const Model& t_src_model, Model& t_relaxation);

    [[nodiscard]] virtual DefaultNodeInfo* clone() const;
protected:
    virtual void compute_sum_of_infeasibilities(const Model& t_original_formulation);

    PrimalPoint m_primal_solution;
    double m_best_bound = -Inf;
    std::optional<double> m_selection_score;
    bool m_has_conclusive_probe = false;
    std::optional<double> m_sum_of_infeasibilities;
    std::list<VarBranchingDecision> m_variable_branching_decisions;
    std::list<CtrBranchingDecision> m_constraint_branching_decisions;
};

#endif //IDOL_DEFAULTNODEINFO_H
