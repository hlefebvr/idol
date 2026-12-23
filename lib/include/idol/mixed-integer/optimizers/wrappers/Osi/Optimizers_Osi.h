//
// Created by henri on 05.02.24.
//

#ifndef IDOL_OPTIMIZERS_OSI_H
#define IDOL_OPTIMIZERS_OSI_H

#ifdef IDOL_USE_OSI

#include <OsiSolverInterface.hpp>
#include <stack>
#include <optional>
#include <vector>
#include "idol/general/optimizers/OptimizerWithLazyUpdates.h"

namespace idol::Optimizers {
    class Osi;
}

class idol::Optimizers::Osi : public OptimizerWithLazyUpdates<int, int, int, int> {
    bool m_continuous_relaxation;
    bool m_is_resolve = false;
    bool m_has_warm_start = false; // set_basis was called: the next solve is a resolve from that basis

    std::unique_ptr<OsiSolverInterface> m_solver_interface;

    // Branch-and-bound of an OSI interface (e.g., OsiClpSolverInterface::branchAndBound) leaves the bounds of the best
    // node, a cutoff and a basis in the interface, which would corrupt the next solves. It is therefore run on a copy,
    // which holds the results of the last solve of a problem with integer variables.
    std::unique_ptr<OsiSolverInterface> m_branch_and_bound_interface;

    // The interface holding the results of the last solve.
    [[nodiscard]] const OsiSolverInterface& results() const;

    // Farkas certificate of the last solve, computed on first request: the infeasibility ray of the solver if it is a
    // valid certificate (its sign depends on the algorithm that proved infeasibility), otherwise the duals of the
    // phase-one problem (e.g., when infeasibility is detected without simplex iterations).
    mutable std::optional<std::vector<double>> m_farkas;
    [[nodiscard]] std::vector<double> compute_farkas() const;
    [[nodiscard]] bool is_farkas_certificate(const std::vector<double>& t_multipliers) const;
public:
    [[nodiscard]] std::string name() const override;
    [[nodiscard]] SolutionStatus get_status() const override;
    [[nodiscard]] SolutionReason get_reason() const override;
    [[nodiscard]] double get_best_obj() const override;
    [[nodiscard]] double get_best_bound() const override;
    [[nodiscard]] double get_var_primal(const Var &t_var) const override;
    [[nodiscard]] double get_var_reduced_cost(const Var &t_var) const override;
    [[nodiscard]] double get_var_ray(const Var &t_var) const override;
    [[nodiscard]] double get_ctr_dual(const Ctr &t_ctr) const override;
    [[nodiscard]] double get_ctr_farkas(const Ctr &t_ctr) const override;
    [[nodiscard]] bool has_basis() const override;
    [[nodiscard]] Basis get_basis() const override;
    [[nodiscard]] bool supports_basis() const override { return true; }
    void set_basis(const Basis& t_basis) override;
    [[nodiscard]] double get_relative_gap() const override;
    [[nodiscard]] double get_absolute_gap() const override;
    [[nodiscard]] unsigned int get_n_solutions() const override;
    [[nodiscard]] unsigned int get_solution_index() const override;

protected:
    void hook_optimize() override;
    void set_solution_index(unsigned int t_index) override;
    void hook_build() override;
    void hook_write(const std::string &t_name) override;
    int hook_add(const Var &t_var, bool t_add_column) override;
    int hook_add(const Ctr &t_ctr) override;
    int hook_add(const QCtr &t_ctr) override;
    int hook_add(const SOSCtr &t_ctr) override;
    void hook_update_matrix(const Ctr &t_ctr, const Var &t_var, double t_constant) override;
    void hook_update() override;
    void hook_update(const Var &t_var) override;
    void hook_update(const Ctr &t_ctr) override;
    void hook_update_objective() override;
    void hook_update_rhs() override;
    void hook_remove(const Var &t_var) override;
    void hook_remove(const Ctr &t_ctr) override;
    void hook_remove(const QCtr &t_ctr) override;
    void hook_remove(const SOSCtr &t_ctr) override;
public:
    Osi(const Model& t_model, const OsiSolverInterface& t_solver_interface, bool t_continuous_relaxation);

    void set_param_logs(bool t_value) override;

    void set_param_presolve(bool t_value) override;
};

#endif

#endif //IDOL_OPTIMIZERS_OSI_H
