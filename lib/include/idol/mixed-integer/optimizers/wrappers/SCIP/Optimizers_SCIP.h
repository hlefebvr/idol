//
// Created by henri on 15.12.26.
//

#ifndef IDOL_OPTIMIZERS_SCIP_H
#define IDOL_OPTIMIZERS_SCIP_H

#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "idol/general/optimizers/OptimizerWithLazyUpdates.h"
#include "idol/general/utils/Map.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/headers/header_scip.h"

namespace idol {
    class Callback;
    class SCIPCallbackI;

    namespace Optimizers {
        class SCIP;
    }

    namespace impl {
        // A variable (resp. constraint) is a column (resp. row) of the LP interface, and a variable (resp. constraint)
        // of SCIP once the SCIP instance exists.
        struct SCIPVar {
            SCIP_VAR* var = nullptr;
            int column = -1;
        };
        struct SCIPCtr {
            SCIP_CONS* cons = nullptr;
            int row = -1;
        };
    }
}

/**
 * Wrapper of SCIP (https://scipopt.org), loaded dynamically at run time. In this class, the name SCIP refers to the
 * class itself; the SCIP data structure of the C API is written ::SCIP.
 *
 * SCIP modifies a problem only in its problem stage: every modification first frees the transformed problem, so that
 * each solve starts from the current problem. A quadratic objective is represented by an epigraph variable and a
 * nonlinear constraint, since SCIP has a linear objective.
 *
 * After a solve, SCIP provides LP duals only if presolving changed nothing, and no Farkas certificate. Linear problems
 * with continuous variables only (or continuous relaxations) and without callbacks are therefore solved by the LP
 * interface of SCIP (SoPlex by default), which provides duals, reduced costs, primal rays and Farkas certificates. The
 * LP is maintained incrementally, like the models of the other wrappers, and each solve is warm started from the last
 * basis. All other problems are solved by SCIP. Since creating a SCIP instance (with its plugins) is expensive, the
 * instance is only created, from the current model, at the first solve that needs it; it is then maintained
 * incrementally as well.
 */
class idol::Optimizers::SCIP : public OptimizerWithLazyUpdates<impl::SCIPVar, impl::SCIPCtr, SCIP_CONS*, SCIP_CONS*> {
public:
    class DynamicLib;
private:
    static std::unique_ptr<DynamicLib> m_dynamic_lib;

    ::SCIP* m_scip = nullptr;
    const bool m_continuous_relaxation;
    bool m_lazy_cuts = false;
    unsigned int m_solution_index = 0;

    // Epigraph of the quadratic part of the objective: min t + linear part, with quadratic part - t <= 0.
    SCIP_VAR* m_objective_epigraph = nullptr;
    SCIP_CONS* m_objective_epigraph_ctr = nullptr;

    // Parameters set by name, applied before every solve
    Map<std::string, int> m_int_params;
    Map<std::string, double> m_real_params;
    Map<std::string, bool> m_bool_params;

    std::unique_ptr<SCIPCallbackI> m_callback;

    SCIP_LPI* m_lpi = nullptr;

    // Result of the last solve by the LP interface; vectors are indexed by columns and rows. Any edit resets it.
    struct LPResult {
        SolutionStatus status = Loaded;
        SolutionReason reason = NotSpecified;
        double objective = 0.;
        std::vector<double> primal, reduced_cost, dual, ray, farkas;
    };
    std::optional<LPResult> m_lp;

    [[nodiscard]] bool is_linear_continuous() const;
    void solve_lp();
    [[nodiscard]] const LPResult& lp_result() const { return *m_lp; }

    void create_scip();
    [[nodiscard]] double lpi_value(double t_value) const;
    [[nodiscard]] std::pair<double, double> lpi_sides(const Ctr& t_ctr) const;
    [[nodiscard]] SCIP_VAR* add_scip_var(const Var& t_var);
    [[nodiscard]] SCIP_CONS* add_scip_ctr(const Ctr& t_ctr);
    [[nodiscard]] SCIP_CONS* add_scip_qctr(const QCtr& t_ctr);
    [[nodiscard]] SCIP_CONS* add_scip_sosctr(const SOSCtr& t_ctr);
    void ensure_problem_stage();
    void apply_parameters();
    void remove_objective_epigraph();
    [[nodiscard]] double scip_value(double t_value) const;
    [[nodiscard]] double idol_value(double t_value) const;
    [[nodiscard]] SCIP_SOL* current_solution() const;
    [[nodiscard]] std::pair<SolutionStatus, SolutionReason> scip_status() const;
    [[nodiscard]] SCIP_VARTYPE scip_type(const Var& t_var) const;
    [[nodiscard]] std::pair<double, double> scip_sides(CtrType t_type, double t_rhs) const;
protected:
    [[nodiscard]] bool supports_quadratic_constraints() const override { return true; }
    [[nodiscard]] bool supports_quadratic_objective() const override { return true; }
    [[nodiscard]] bool supports_sos_constraints() const override { return true; }

    void hook_build() override;
    void hook_optimize() override;
    void hook_write(const std::string &t_name) override;
    impl::SCIPVar hook_add(const Var &t_var, bool t_add_column) override;
    impl::SCIPCtr hook_add(const Ctr &t_ctr) override;
    SCIP_CONS* hook_add(const QCtr &t_ctr) override;
    SCIP_CONS* hook_add(const SOSCtr &t_ctr) override;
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
    void set_solution_index(unsigned int t_index) override;
public:
    SCIP(const Model& t_model, bool t_continuous_relaxation);
    ~SCIP() override;

    [[nodiscard]] std::string name() const override { return "SCIP"; }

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
    [[nodiscard]] bool supports_basis() const override;
    void set_basis(const Basis& t_basis) override;
    [[nodiscard]] double get_relative_gap() const override;
    [[nodiscard]] double get_absolute_gap() const override;
    [[nodiscard]] unsigned int get_n_solutions() const override;
    [[nodiscard]] unsigned int get_solution_index() const override;

    void terminate() override;

    void set_param_logs(bool t_value) override;
    void set_param_presolve(bool t_value) override;
    void set_param_time_limit(double t_time_limit) override;
    void set_param_best_obj_stop(double t_best_obj_stop) override;
    void set_param_best_bound_stop(double t_best_bound_stop) override;
    void set_tol_mip_relative_gap(double t_relative_gap_tolerance) override;
    void set_tol_mip_absolute_gap(double t_absolute_gap_tolerance) override;
    void set_tol_feasibility(double t_tol_feasibility) override;
    void set_tol_optimality(double t_tol_optimality) override;

    void set_param(const std::string& t_param, int t_value);
    void set_param(const std::string& t_param, double t_value);
    void set_param(const std::string& t_param, bool t_value);

    void set_lazy_cut(bool t_value) { m_lazy_cuts = t_value; }
    void add_callback(Callback* t_callback);

    [[nodiscard]] ::SCIP* scip() const { return m_scip; }

    static DynamicLib& get_dynamic_lib();
    static bool is_available();
    static std::string get_version();

    friend class ::idol::SCIPCallbackI;
};

#define SCIP_SYM_PTR(name) \
typedef decltype(::name)* name##_t; \
name##_t name = nullptr

class idol::Optimizers::SCIP::DynamicLib {
    void* m_handle = nullptr;
    static std::string find_library();
public:
    SCIP_SYM_PTR(SCIPcreate);
    SCIP_SYM_PTR(SCIPfree);
    SCIP_SYM_PTR(SCIPmajorVersion);
    SCIP_SYM_PTR(SCIPminorVersion);
    SCIP_SYM_PTR(SCIPtechVersion);
    SCIP_SYM_PTR(SCIPgetStatus);
    SCIP_SYM_PTR(SCIPgetStage);
    SCIP_SYM_PTR(SCIPinfinity);
    SCIP_SYM_PTR(SCIPsetMessagehdlrQuiet);
    SCIP_SYM_PTR(SCIPgetSolvingTime);
    SCIP_SYM_PTR(SCIPincludeDefaultPlugins);
    SCIP_SYM_PTR(SCIPcreateProbBasic);
    SCIP_SYM_PTR(SCIPsetObjsense);
    SCIP_SYM_PTR(SCIPaddOrigObjoffset);
    SCIP_SYM_PTR(SCIPgetOrigObjoffset);
    SCIP_SYM_PTR(SCIPaddVar);
    SCIP_SYM_PTR(SCIPdelVar);
    SCIP_SYM_PTR(SCIPgetVars);
    SCIP_SYM_PTR(SCIPgetNVars);
    SCIP_SYM_PTR(SCIPaddCons);
    SCIP_SYM_PTR(SCIPdelCons);
    SCIP_SYM_PTR(SCIPwriteOrigProblem);
    SCIP_SYM_PTR(SCIPcreateVarBasic);
    SCIP_SYM_PTR(SCIPreleaseVar);
    SCIP_SYM_PTR(SCIPchgVarLb);
    SCIP_SYM_PTR(SCIPchgVarUb);
    SCIP_SYM_PTR(SCIPchgVarObj);
    SCIP_SYM_PTR(SCIPchgVarType);
    SCIP_SYM_PTR(SCIPgetTransformedVar);
    SCIP_SYM_PTR(SCIPaddVarLocksType);
    SCIP_SYM_PTR(SCIPreleaseCons);
    SCIP_SYM_PTR(SCIPcreateConsBasicLinear);
    SCIP_SYM_PTR(SCIPcreateConsLinear);
    SCIP_SYM_PTR(SCIPaddCoefLinear);
    SCIP_SYM_PTR(SCIPchgCoefLinear);
    SCIP_SYM_PTR(SCIPchgLhsLinear);
    SCIP_SYM_PTR(SCIPchgRhsLinear);
    SCIP_SYM_PTR(SCIPcreateConsBasicQuadraticNonlinear);
    SCIP_SYM_PTR(SCIPcreateConsBasicSOS1);
    SCIP_SYM_PTR(SCIPcreateConsBasicSOS2);
    SCIP_SYM_PTR(SCIPincludeConshdlrBasic);
    SCIP_SYM_PTR(SCIPconshdlrGetData);
    SCIP_SYM_PTR(SCIPincludeSepaBasic);
    SCIP_SYM_PTR(SCIPsepaGetData);
    SCIP_SYM_PTR(SCIPsolve);
    SCIP_SYM_PTR(SCIPfreeTransform);
    SCIP_SYM_PTR(SCIPinterruptSolve);
    SCIP_SYM_PTR(SCIPgetPrimalbound);
    SCIP_SYM_PTR(SCIPgetDualbound);
    SCIP_SYM_PTR(SCIPgetNNodes);
    SCIP_SYM_PTR(SCIPgetBestSol);
    SCIP_SYM_PTR(SCIPgetNSols);
    SCIP_SYM_PTR(SCIPgetSols);
    SCIP_SYM_PTR(SCIPgetSolVal);
    SCIP_SYM_PTR(SCIPgetSolOrigObj);
    SCIP_SYM_PTR(SCIPhasPrimalRay);
    SCIP_SYM_PTR(SCIPgetPrimalRayVal);
    SCIP_SYM_PTR(SCIPcreateOrigSol);
    SCIP_SYM_PTR(SCIPsetSolVal);
    SCIP_SYM_PTR(SCIPtrySolFree);
    SCIP_SYM_PTR(SCIPsetRealParam);
    SCIP_SYM_PTR(SCIPsetIntParam);
    SCIP_SYM_PTR(SCIPsetBoolParam);
    SCIP_SYM_PTR(SCIPsetLongintParam);
    SCIP_SYM_PTR(SCIPsetPresolving);
    SCIP_SYM_PTR(SCIPgetMessagehdlr);
    SCIP_SYM_PTR(SCIPlpiCreate);
    SCIP_SYM_PTR(SCIPlpiFree);
    SCIP_SYM_PTR(SCIPlpiAddCols);
    SCIP_SYM_PTR(SCIPlpiAddRows);
    SCIP_SYM_PTR(SCIPlpiDelCols);
    SCIP_SYM_PTR(SCIPlpiDelRows);
    SCIP_SYM_PTR(SCIPlpiChgBounds);
    SCIP_SYM_PTR(SCIPlpiChgSides);
    SCIP_SYM_PTR(SCIPlpiChgCoef);
    SCIP_SYM_PTR(SCIPlpiChgObj);
    SCIP_SYM_PTR(SCIPlpiGetNCols);
    SCIP_SYM_PTR(SCIPlpiGetNRows);
    SCIP_SYM_PTR(SCIPlpiSolvePrimal);
    SCIP_SYM_PTR(SCIPlpiSolveDual);
    SCIP_SYM_PTR(SCIPlpiIsOptimal);
    SCIP_SYM_PTR(SCIPlpiIsPrimalFeasible);
    SCIP_SYM_PTR(SCIPlpiIsPrimalInfeasible);
    SCIP_SYM_PTR(SCIPlpiIsPrimalUnbounded);
    SCIP_SYM_PTR(SCIPlpiIsDualInfeasible);
    SCIP_SYM_PTR(SCIPlpiExistsPrimalRay);
    SCIP_SYM_PTR(SCIPlpiHasPrimalRay);
    SCIP_SYM_PTR(SCIPlpiHasDualRay);
    SCIP_SYM_PTR(SCIPlpiIsTimelimExc);
    SCIP_SYM_PTR(SCIPlpiGetSol);
    SCIP_SYM_PTR(SCIPlpiGetBase);
    SCIP_SYM_PTR(SCIPlpiSetBase);
    SCIP_SYM_PTR(SCIPlpiGetPrimalRay);
    SCIP_SYM_PTR(SCIPlpiGetDualfarkas);
    SCIP_SYM_PTR(SCIPlpiSetIntpar);
    SCIP_SYM_PTR(SCIPlpiSetRealpar);
    SCIP_SYM_PTR(SCIPlpiInfinity);

    DynamicLib();
    ~DynamicLib();

    [[nodiscard]] bool is_available() const { return m_handle; }
};

#endif //IDOL_OPTIMIZERS_SCIP_H
