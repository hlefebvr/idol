//
// Created by henri on 22.12.26.
//

#ifndef IDOL_ROBUST_KADAPTABILITY_CPLEXBRANCHANDCUT_H
#define IDOL_ROBUST_KADAPTABILITY_CPLEXBRANCHANDCUT_H

#include <exception>
#include <optional>
#include <vector>
#include "Formulation.h"
#include "Separation.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Optimizers_Cplex.h"

namespace idol::Robust::KAdaptability {
    class CplexBranchAndCut;
}

/**
 * The K-adaptability branch-and-bound within the branch-and-cut of CPLEX, through its legacy control callbacks, as in
 * the implementation of Subramanyam, Gounaris and Wiesemann (2020). It solves the formulation with the same separation
 * and the same branching as Robust::KAdaptability::ScenarioBranching:
 *
 * - the incumbent callback accepts an integer solution if the separation finds no violated scenario; otherwise, it
 *   rejects it and records the scenario on the node;
 * - the branch callback assigns this scenario to each candidate policy, or branches as CPLEX would. As in
 *   ScenarioBranching, the root is first branched on the scenario of the exact separation, if any, and, with
 *   alternation, the children of a variable branching on a scenario of the pool violated by more than 1e-2. Since
 *   CPLEX creates at most two children per call, a node with more children creates one child and a pending node,
 *   which has the same problem as its parent and creates the remaining children when CPLEX processes it.
 *
 * When the time limit is reached in a separation problem, the solution is rejected, the node is kept, and CPLEX is
 * terminated.
 */
class idol::Robust::KAdaptability::CplexBranchAndCut {
    static constexpr double s_pool_tolerance = 1e-2;

    struct NodeData {
        unsigned int n_active_policies = 1;
        bool is_scenario_child = false;
        std::optional<unsigned int> violated_scenario;
        std::vector<unsigned int> pending_policies; // non-empty for a pending node
        unsigned int pending_scenario = 0;
        [[nodiscard]] bool is_pending() const { return !pending_policies.empty(); }
    };

    Formulation& m_formulation;
    Separation& m_separation;
    Optimizers::Cplex& m_cplex;
    const bool m_alternate;
    std::exception_ptr m_exception;

    void add_mip_start(const PrimalPoint& t_solution);
    [[nodiscard]] PrimalPoint point(const double* t_values) const;
    [[nodiscard]] PrimalPoint node_point(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom) const;
    static NodeData* node_data(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom);
    [[nodiscard]] double node_objective_value(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom) const;
    std::optional<unsigned int> scenario_to_branch_on(const PrimalPoint& t_x, const NodeData& t_data, bool t_is_root, bool t_is_variable_branching);
    void create_child(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom, const std::list<TempCtr>& t_ctrs, double t_estimate, NodeData* t_data) const;
    void assign_to_policies(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom, unsigned int t_scenario, std::vector<unsigned int> t_policies, const NodeData& t_parent) const;

    int on_incumbent(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom, const double* t_x, int* t_is_feasible);
    int on_branch(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom, int t_type, int t_n_children, int* t_user_action);

    static int IDOL_CPXPUBLIC incumbent_callback(CPXCENVptr, void*, int, void*, double, double*, int*, int*);
    static int IDOL_CPXPUBLIC branch_callback(CPXCENVptr, void*, int, void*, int, int, int, int, const int*, const int*, const char*, const double*, const double*, int*);
    static void IDOL_CPXPUBLIC delete_node_callback(CPXCENVptr, int, void*, int, void*);
public:
    CplexBranchAndCut(Formulation& t_formulation, Separation& t_separation, Optimizers::Cplex& t_cplex, bool t_alternate);

    /**
     * Sets the parameters and the callbacks, then solves the formulation, from an initial solution if one is given (as
     * a MIP start, which CPLEX checks).
     */
    void solve(const std::optional<PrimalPoint>& t_initial_solution);
};

#endif //IDOL_ROBUST_KADAPTABILITY_CPLEXBRANCHANDCUT_H
