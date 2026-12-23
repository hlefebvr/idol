//
// Created by henri on 14/02/23.
//

#ifndef IDOL_OPTIMIZERS_GLPK_H
#define IDOL_OPTIMIZERS_GLPK_H

#include <stack>
#include <exception>

#include "idol/general/optimizers/OptimizerWithLazyUpdates.h"
#include "headers/header_glpk.h"

namespace idol::Optimizers {
    class GLPK;
}

namespace idol { class GLPKCallbackI; class Callback; }

class idol::Optimizers::GLPK  : public OptimizerWithLazyUpdates<int, int, int, int> {
    friend class ::idol::GLPKCallbackI;

    class DynamicLib;
    static std::unique_ptr<DynamicLib> m_dynamic_lib;

    bool m_continuous_relaxation;

    glp_prob* m_model = nullptr;
    glp_smcp m_simplex_parameters;
    glp_iocp m_mip_parameters;
    bool m_solved_as_mip = false;
    bool m_rebuild_basis = false;
    std::unique_ptr<GLPKCallbackI> m_callback;
    std::exception_ptr m_callback_error;

    static void interruption_callback(glp_tree* t_tree, void* t_user);

    SolutionStatus m_solution_status = Loaded;
    SolutionReason m_solution_reason = NotSpecified;
    std::optional<PrimalPoint> m_unbounded_ray;
    std::optional<DualPoint> m_farkas_certificate;

    std::stack<int> m_deleted_variables;
    std::stack<int> m_deleted_constraints;
protected:
    static DynamicLib& get_dynamic_lib(bool t_throw_on_fail = true);

    void hook_build() override;
    void hook_optimize() override;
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
    void set_var_attr(int t_index, int t_type, double t_lb, double t_ub, double t_obj);
    void set_ctr_attr(int t_index, int t_type, double t_rhs);

    void save_simplex_solution_status(int t_result);
    void compute_farkas_certificate();
    void compute_unbounded_ray();
    void save_milp_solution_status(int t_result);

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
    void set_solution_index(unsigned int t_index) override;

    static Model read_from_glpk(idol::Env& t_env, glp_prob* t_model);
    static Model read_from_lp_file(Env& t_env, const std::string& t_filename);
    static Model read_from_mps_file(Env& t_env, const std::string& t_filename);
public:
    explicit GLPK(const Model& t_model, bool t_continuous_relaxation);
    ~GLPK() override;

    [[nodiscard]] std::string name() const override { return "GLPK"; }
    void terminate() override;
    void add_callback(Callback* t_callback);

    // Tolerances
    void set_tol_mip_relative_gap(double t_tol_mip_relative_gap) override;
    void set_tol_mip_absolute_gap(double t_mip_tol_absolute_gap) override;
    void set_tol_feasibility(double t_tol_feasibility) override;
    void set_tol_integer(double t_tol_integer) override;

    // Parameters
    void set_param_logs(bool t_value) override;
    void set_param_presolve(bool t_value) override;
    void set_param_time_limit(double t_time_limit) override;
    // GLPK is single threads
    void set_param_best_bound_stop(double t_best_bound_stop) override;
    void set_param_best_obj_stop(double t_best_obj_stop) override;
    // No node limit is possible
    // No inf or unbounded option

    static Model read_from_file(Env& t_env, const std::string& t_filename);

    static bool is_available();
    static std::string get_version();
};

#define GLPK_SYM_PTR(name) \
typedef decltype(::name)* name##_t; \
name##_t name = nullptr

class idol::Optimizers::GLPK::DynamicLib {
    void* m_handle = nullptr;

    static std::string find_library();
public:
    GLPK_SYM_PTR(glp_init_smcp);
    GLPK_SYM_PTR(glp_init_iocp);
    GLPK_SYM_PTR(glp_create_prob);
    GLPK_SYM_PTR(glp_delete_prob);
    GLPK_SYM_PTR(glp_simplex);
    GLPK_SYM_PTR(glp_intopt);
    GLPK_SYM_PTR(glp_ios_terminate);
    GLPK_SYM_PTR(glp_ios_reason);
    GLPK_SYM_PTR(glp_ios_get_prob);
    GLPK_SYM_PTR(glp_ios_tree_size);
    GLPK_SYM_PTR(glp_ios_best_node);
    GLPK_SYM_PTR(glp_ios_node_bound);
    GLPK_SYM_PTR(glp_ios_add_row);
    GLPK_SYM_PTR(glp_ios_heur_sol);
    GLPK_SYM_PTR(glp_add_rows);
    GLPK_SYM_PTR(glp_add_cols);
    GLPK_SYM_PTR(glp_set_row_bnds);
    GLPK_SYM_PTR(glp_set_col_bnds);
    GLPK_SYM_PTR(glp_set_col_kind);
    GLPK_SYM_PTR(glp_set_obj_coef);
    GLPK_SYM_PTR(glp_get_num_rows);
    GLPK_SYM_PTR(glp_get_num_cols);
    GLPK_SYM_PTR(glp_get_col_prim);
    GLPK_SYM_PTR(glp_get_col_dual);
    GLPK_SYM_PTR(glp_get_row_dual);
    GLPK_SYM_PTR(glp_write_lp);
    GLPK_SYM_PTR(glp_set_col_name);
    GLPK_SYM_PTR(glp_set_row_name);
    GLPK_SYM_PTR(glp_set_mat_col);
    GLPK_SYM_PTR(glp_set_mat_row);
    GLPK_SYM_PTR(glp_set_obj_dir);
    GLPK_SYM_PTR(glp_get_col_stat);
    GLPK_SYM_PTR(glp_std_basis);
    GLPK_SYM_PTR(glp_get_num_int);
    GLPK_SYM_PTR(glp_get_status);
    GLPK_SYM_PTR(glp_get_row_stat);
    GLPK_SYM_PTR(glp_del_cols);
    GLPK_SYM_PTR(glp_del_rows);
    GLPK_SYM_PTR(glp_set_col_stat);
    GLPK_SYM_PTR(glp_set_row_stat);
    GLPK_SYM_PTR(glp_mip_col_val);
    GLPK_SYM_PTR(glp_get_col_lb);
    GLPK_SYM_PTR(glp_get_col_ub);
    GLPK_SYM_PTR(glp_get_obj_coef);
    GLPK_SYM_PTR(glp_get_col_kind);
    GLPK_SYM_PTR(glp_get_col_name);
    GLPK_SYM_PTR(glp_get_row_ub);
    GLPK_SYM_PTR(glp_get_row_lb);
    GLPK_SYM_PTR(glp_get_row_name);
    GLPK_SYM_PTR(glp_get_mat_row);
    GLPK_SYM_PTR(glp_read_lp);
    GLPK_SYM_PTR(glp_read_mps);
    GLPK_SYM_PTR(glp_get_obj_val);
    GLPK_SYM_PTR(glp_mip_status);
    GLPK_SYM_PTR(glp_mip_obj_val);
    GLPK_SYM_PTR(glp_get_row_type);
    GLPK_SYM_PTR(glp_get_obj_dir);
    GLPK_SYM_PTR(glp_version);

    DynamicLib();

    ~DynamicLib();

    [[nodiscard]] bool is_available() const { return m_handle; }
};

#endif //IDOL_OPTIMIZERS_GLPK_H
