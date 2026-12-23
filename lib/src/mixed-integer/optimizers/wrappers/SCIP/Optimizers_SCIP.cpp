//
// Created by henri on 15.12.26.
//
#include "idol/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIPCallbackI.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/general/numericals.h"
#include <dlfcn.h>
#include <filesystem>
#include <iostream>

#define SCIP_SYM_LOAD(name) {                                                                   \
    name = (name##_t) dlsym(m_handle, #name);                                                   \
    if (!name) {                                                                                \
        throw Exception(std::string("Missing SCIP symbol ") + #name + ".");                    \
    }                                                                                           \
}

// Every call to the C API returns a code; any other code than SCIP_OKAY is reported as an exception.
#define SCIP_CHECK(call) {                                                                      \
    const SCIP_RETCODE retcode = (call);                                                        \
    if (retcode != SCIP_OKAY) {                                                                 \
        throw Exception("SCIP returned error code " + std::to_string((int) retcode) + " in " + #call + "."); \
    }                                                                                           \
}

std::unique_ptr<idol::Optimizers::SCIP::DynamicLib> idol::Optimizers::SCIP::m_dynamic_lib;

// ---------------------------------------------------------------------------------------------------------------------
// Dynamic library
// ---------------------------------------------------------------------------------------------------------------------

std::string idol::Optimizers::SCIP::DynamicLib::find_library() {

    if (const char* env = std::getenv("IDOL_SCIP_PATH")) {
        std::string path(env);
        if (std::filesystem::exists(path)) {
            return path;
        }
        std::cerr << "WARNING: IDOL_SCIP_PATH is set, but the file does not exist: " << path << std::endl;
    }

    const std::vector<std::string> candidates = {
        // macOS (Homebrew)
        "/opt/homebrew/opt/scip/lib/libscip.dylib",
        "/usr/local/opt/scip/lib/libscip.dylib",
        "/opt/homebrew/lib/libscip.dylib",
        "/usr/local/lib/libscip.dylib",
        // Linux
        "/usr/lib/libscip.so",
        "/usr/lib64/libscip.so",
        "/usr/local/lib/libscip.so",
        "/usr/local/lib64/libscip.so",
        "/usr/lib/x86_64-linux-gnu/libscip.so",
        "/lib/x86_64-linux-gnu/libscip.so",
        // Let the loader resolve
        "libscip.dylib",
        "libscip.so"
    };

    for (const auto& path : candidates) {
        if (std::filesystem::exists(path)) {
            return path;
        }
    }

    return "libscip.so";
}

idol::Optimizers::SCIP::DynamicLib::DynamicLib() {

    const auto path = find_library();
    m_handle = dlopen(path.c_str(), RTLD_LAZY | RTLD_LOCAL);

    if (!m_handle) {
        return;
    }

    try {
        SCIP_SYM_LOAD(SCIPcreate);
        SCIP_SYM_LOAD(SCIPfree);
        SCIP_SYM_LOAD(SCIPmajorVersion);
        SCIP_SYM_LOAD(SCIPminorVersion);
        SCIP_SYM_LOAD(SCIPtechVersion);
        SCIP_SYM_LOAD(SCIPgetStatus);
        SCIP_SYM_LOAD(SCIPgetStage);
        SCIP_SYM_LOAD(SCIPinfinity);
        SCIP_SYM_LOAD(SCIPsetMessagehdlrQuiet);
        SCIP_SYM_LOAD(SCIPgetSolvingTime);
        SCIP_SYM_LOAD(SCIPincludeDefaultPlugins);
        SCIP_SYM_LOAD(SCIPcreateProbBasic);
        SCIP_SYM_LOAD(SCIPsetObjsense);
        SCIP_SYM_LOAD(SCIPaddOrigObjoffset);
        SCIP_SYM_LOAD(SCIPgetOrigObjoffset);
        SCIP_SYM_LOAD(SCIPaddVar);
        SCIP_SYM_LOAD(SCIPdelVar);
        SCIP_SYM_LOAD(SCIPgetVars);
        SCIP_SYM_LOAD(SCIPgetNVars);
        SCIP_SYM_LOAD(SCIPaddCons);
        SCIP_SYM_LOAD(SCIPdelCons);
        SCIP_SYM_LOAD(SCIPwriteOrigProblem);
        SCIP_SYM_LOAD(SCIPcreateVarBasic);
        SCIP_SYM_LOAD(SCIPreleaseVar);
        SCIP_SYM_LOAD(SCIPchgVarLb);
        SCIP_SYM_LOAD(SCIPchgVarUb);
        SCIP_SYM_LOAD(SCIPchgVarObj);
        SCIP_SYM_LOAD(SCIPchgVarType);
        SCIP_SYM_LOAD(SCIPgetTransformedVar);
        SCIP_SYM_LOAD(SCIPaddVarLocksType);
        SCIP_SYM_LOAD(SCIPreleaseCons);
        SCIP_SYM_LOAD(SCIPcreateConsBasicLinear);
        SCIP_SYM_LOAD(SCIPcreateConsLinear);
        SCIP_SYM_LOAD(SCIPaddCoefLinear);
        SCIP_SYM_LOAD(SCIPchgCoefLinear);
        SCIP_SYM_LOAD(SCIPchgLhsLinear);
        SCIP_SYM_LOAD(SCIPchgRhsLinear);
        SCIP_SYM_LOAD(SCIPcreateConsBasicQuadraticNonlinear);
        SCIP_SYM_LOAD(SCIPcreateConsBasicSOS1);
        SCIP_SYM_LOAD(SCIPcreateConsBasicSOS2);
        SCIP_SYM_LOAD(SCIPincludeConshdlrBasic);
        SCIP_SYM_LOAD(SCIPconshdlrGetData);
        SCIP_SYM_LOAD(SCIPincludeSepaBasic);
        SCIP_SYM_LOAD(SCIPsepaGetData);
        SCIP_SYM_LOAD(SCIPsolve);
        SCIP_SYM_LOAD(SCIPfreeTransform);
        SCIP_SYM_LOAD(SCIPinterruptSolve);
        SCIP_SYM_LOAD(SCIPgetPrimalbound);
        SCIP_SYM_LOAD(SCIPgetDualbound);
        SCIP_SYM_LOAD(SCIPgetNNodes);
        SCIP_SYM_LOAD(SCIPgetBestSol);
        SCIP_SYM_LOAD(SCIPgetNSols);
        SCIP_SYM_LOAD(SCIPgetSols);
        SCIP_SYM_LOAD(SCIPgetSolVal);
        SCIP_SYM_LOAD(SCIPgetSolOrigObj);
        SCIP_SYM_LOAD(SCIPhasPrimalRay);
        SCIP_SYM_LOAD(SCIPgetPrimalRayVal);
        SCIP_SYM_LOAD(SCIPcreateOrigSol);
        SCIP_SYM_LOAD(SCIPsetSolVal);
        SCIP_SYM_LOAD(SCIPtrySolFree);
        SCIP_SYM_LOAD(SCIPsetRealParam);
        SCIP_SYM_LOAD(SCIPsetIntParam);
        SCIP_SYM_LOAD(SCIPsetBoolParam);
        SCIP_SYM_LOAD(SCIPsetLongintParam);
        SCIP_SYM_LOAD(SCIPsetPresolving);
        SCIP_SYM_LOAD(SCIPgetMessagehdlr);
        SCIP_SYM_LOAD(SCIPlpiCreate);
        SCIP_SYM_LOAD(SCIPlpiFree);
        SCIP_SYM_LOAD(SCIPlpiAddCols);
        SCIP_SYM_LOAD(SCIPlpiAddRows);
        SCIP_SYM_LOAD(SCIPlpiDelCols);
        SCIP_SYM_LOAD(SCIPlpiDelRows);
        SCIP_SYM_LOAD(SCIPlpiChgBounds);
        SCIP_SYM_LOAD(SCIPlpiChgSides);
        SCIP_SYM_LOAD(SCIPlpiChgCoef);
        SCIP_SYM_LOAD(SCIPlpiChgObj);
        SCIP_SYM_LOAD(SCIPlpiGetNCols);
        SCIP_SYM_LOAD(SCIPlpiGetNRows);
        SCIP_SYM_LOAD(SCIPlpiSolvePrimal);
        SCIP_SYM_LOAD(SCIPlpiSolveDual);
        SCIP_SYM_LOAD(SCIPlpiIsOptimal);
        SCIP_SYM_LOAD(SCIPlpiIsPrimalFeasible);
        SCIP_SYM_LOAD(SCIPlpiIsPrimalInfeasible);
        SCIP_SYM_LOAD(SCIPlpiIsPrimalUnbounded);
        SCIP_SYM_LOAD(SCIPlpiIsDualInfeasible);
        SCIP_SYM_LOAD(SCIPlpiExistsPrimalRay);
        SCIP_SYM_LOAD(SCIPlpiHasPrimalRay);
        SCIP_SYM_LOAD(SCIPlpiHasDualRay);
        SCIP_SYM_LOAD(SCIPlpiIsTimelimExc);
        SCIP_SYM_LOAD(SCIPlpiGetSol);
        SCIP_SYM_LOAD(SCIPlpiGetBase);
        SCIP_SYM_LOAD(SCIPlpiSetBase);
        SCIP_SYM_LOAD(SCIPlpiGetPrimalRay);
        SCIP_SYM_LOAD(SCIPlpiGetDualfarkas);
        SCIP_SYM_LOAD(SCIPlpiSetIntpar);
        SCIP_SYM_LOAD(SCIPlpiSetRealpar);
        SCIP_SYM_LOAD(SCIPlpiInfinity);
    } catch (const Exception& t_error) {
        std::cerr << "WARNING: " << t_error.what() << " SCIP is not available." << std::endl;
        dlclose(m_handle);
        m_handle = nullptr;
        return;
    }

    // The declarations of idol's SCIP header are those of SCIP 10.
    if (SCIPmajorVersion() < 10) {
        std::cerr << "WARNING: SCIP " << SCIPmajorVersion() << "." << SCIPminorVersion()
                  << " was found, but idol requires SCIP 10 or later. SCIP is not available." << std::endl;
        dlclose(m_handle);
        m_handle = nullptr;
    }

}

idol::Optimizers::SCIP::DynamicLib::~DynamicLib() {
    // The library is not unloaded: this object is only destroyed at exit, and SCIP's dependencies (e.g., TBB, OpenBLAS)
    // run worker threads that cannot be stopped through the C API of SCIP; unloading the library while they run would
    // make them execute unmapped code.
}

idol::Optimizers::SCIP::DynamicLib &idol::Optimizers::SCIP::get_dynamic_lib() {
    if (!m_dynamic_lib) {
        m_dynamic_lib = std::make_unique<DynamicLib>();
    }
    if (!m_dynamic_lib->is_available()) {
        throw Exception("SCIP is not available. Install SCIP 10 or later, or set IDOL_SCIP_PATH to libscip.");
    }
    return *m_dynamic_lib;
}

bool idol::Optimizers::SCIP::is_available() {
    if (!m_dynamic_lib) {
        m_dynamic_lib = std::make_unique<DynamicLib>();
    }
    return m_dynamic_lib->is_available();
}

std::string idol::Optimizers::SCIP::get_version() {
    auto& lib = get_dynamic_lib();
    return std::to_string(lib.SCIPmajorVersion()) + "." + std::to_string(lib.SCIPminorVersion()) + "."
           + std::to_string(lib.SCIPtechVersion());
}

// ---------------------------------------------------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------------------------------------------------

idol::Optimizers::SCIP::SCIP(const Model &t_model, bool t_continuous_relaxation)
    : OptimizerWithLazyUpdates(t_model),
      m_continuous_relaxation(t_continuous_relaxation) {

    // Fails if SCIP is not available. The SCIP instance is only created when a solve needs it (see create_scip); the
    // LP interface is maintained from the start.
    auto& lib = get_dynamic_lib();
    SCIP_CHECK(lib.SCIPlpiCreate(&m_lpi, nullptr, "idol", SCIP_OBJSEN_MINIMIZE));

}

void idol::Optimizers::SCIP::create_scip() {

    auto& lib = get_dynamic_lib();
    SCIP_CHECK(lib.SCIPcreate(&m_scip));
    SCIP_CHECK(lib.SCIPincludeDefaultPlugins(m_scip));
    SCIP_CHECK(lib.SCIPcreateProbBasic(m_scip, "idol"));
    SCIP_CHECK(lib.SCIPsetObjsense(m_scip, SCIP_OBJSENSE_MINIMIZE));
    lib.SCIPsetMessagehdlrQuiet(m_scip, !get_param_logs());

    // Until now, the hooks only maintained the LP interface: the problem is built from the current model.
    const auto& model = parent();
    for (const auto& var : model.vars()) {
        lazy(var).impl().var = add_scip_var(var);
    }
    for (const auto& ctr : model.ctrs()) {
        lazy(ctr).impl().cons = add_scip_ctr(ctr);
    }
    for (const auto& qctr : model.qctrs()) {
        lazy(qctr).impl() = add_scip_qctr(qctr);
    }
    for (const auto& sosctr : model.sosctrs()) {
        lazy(sosctr).impl() = add_scip_sosctr(sosctr);
    }
    hook_update_objective();

}

idol::Optimizers::SCIP::~SCIP() {
    if (m_lpi) {
        get_dynamic_lib().SCIPlpiFree(&m_lpi);
    }
    if (m_scip) {
        // Variables and constraints are released when they are added; SCIPfree frees the problem.
        m_callback.reset();
        get_dynamic_lib().SCIPfree(&m_scip);
    }
}

void idol::Optimizers::SCIP::add_callback(Callback *t_callback) {
    if (!m_callback) {
        m_callback = std::make_unique<SCIPCallbackI>(*this);
    }
    m_callback->add_callback(t_callback);
}

// ---------------------------------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------------------------------

void idol::Optimizers::SCIP::ensure_problem_stage() {
    m_lp.reset();
    if (!m_scip) {
        return;
    }
    auto& lib = get_dynamic_lib();
    if (lib.SCIPgetStage(m_scip) > SCIP_STAGE_PROBLEM) {
        SCIP_CHECK(lib.SCIPfreeTransform(m_scip));
    }
}

double idol::Optimizers::SCIP::scip_value(double t_value) const {
    const double infinity = get_dynamic_lib().SCIPinfinity(m_scip);
    if (is_pos_inf(t_value)) { return infinity; }
    if (is_neg_inf(t_value)) { return -infinity; }
    return t_value;
}

double idol::Optimizers::SCIP::idol_value(double t_value) const {
    const double infinity = get_dynamic_lib().SCIPinfinity(m_scip);
    if (t_value >= infinity) { return Inf; }
    if (t_value <= -infinity) { return -Inf; }
    return t_value;
}

SCIP_VARTYPE idol::Optimizers::SCIP::scip_type(const Var &t_var) const {
    const auto& model = parent();
    const auto type = model.get_var_type(t_var);
    if (m_continuous_relaxation || type == Continuous) {
        return SCIP_VARTYPE_CONTINUOUS;
    }
    // SCIP requires binary variables to have bounds in [0, 1].
    if (type == Binary && model.get_var_lb(t_var) >= 0. && model.get_var_ub(t_var) <= 1.) {
        return SCIP_VARTYPE_BINARY;
    }
    return SCIP_VARTYPE_INTEGER;
}

std::pair<double, double> idol::Optimizers::SCIP::scip_sides(CtrType t_type, double t_rhs) const {
    const double infinity = get_dynamic_lib().SCIPinfinity(m_scip);
    const double rhs = scip_value(t_rhs);
    switch (t_type) {
        case LessOrEqual: return { -infinity, rhs };
        case GreaterOrEqual: return { rhs, infinity };
        case Equal: return { rhs, rhs };
        default: throw Exception("Unexpected constraint type.");
    }
}

SCIP_SOL *idol::Optimizers::SCIP::current_solution() const {
    auto& lib = get_dynamic_lib();
    const int n_solutions = lib.SCIPgetNSols(m_scip);
    if (n_solutions == 0 || m_solution_index >= (unsigned int) n_solutions) {
        throw Exception("Primal solution not available.");
    }
    return lib.SCIPgetSols(m_scip)[m_solution_index];
}

void idol::Optimizers::SCIP::apply_parameters() {

    auto& lib = get_dynamic_lib();

    lib.SCIPsetMessagehdlrQuiet(m_scip, !get_param_logs());
    SCIP_CHECK(lib.SCIPsetIntParam(m_scip, "display/verblevel", get_param_logs() ? 4 : 0));
    SCIP_CHECK(lib.SCIPsetRealParam(m_scip, "limits/time", std::min(get_param_time_limit(), 1e20)));
    SCIP_CHECK(lib.SCIPsetRealParam(m_scip, "limits/gap", get_tol_mip_relative_gap()));
    SCIP_CHECK(lib.SCIPsetRealParam(m_scip, "limits/absgap", get_tol_mip_absolute_gap()));
    SCIP_CHECK(lib.SCIPsetRealParam(m_scip, "numerics/feastol", get_tol_feasibility()));
    SCIP_CHECK(lib.SCIPsetRealParam(m_scip, "numerics/dualfeastol", get_tol_optimality()));
    SCIP_CHECK(lib.SCIPsetPresolving(m_scip, get_param_presolve() ? SCIP_PARAMSETTING_DEFAULT : SCIP_PARAMSETTING_OFF, true));
    // Lazy constraints are unknown to SCIP: no reduction may rely on the absence of constraints. Without the lazy-cut
    // option, both parameters keep their default value (TRUE).
    SCIP_CHECK(lib.SCIPsetBoolParam(m_scip, "misc/allowstrongdualreds", !m_lazy_cuts));
    SCIP_CHECK(lib.SCIPsetBoolParam(m_scip, "misc/allowweakdualreds", !m_lazy_cuts));
    if (has_explicit_best_obj_stop()) {
        SCIP_CHECK(lib.SCIPsetRealParam(m_scip, "limits/primal", scip_value(get_param_best_obj_stop())));
    }
    if (has_explicit_best_bound_stop()) {
        SCIP_CHECK(lib.SCIPsetRealParam(m_scip, "limits/dual", scip_value(get_param_best_bound_stop())));
    }

    for (const auto& [param, value] : m_int_params) {
        SCIP_CHECK(lib.SCIPsetIntParam(m_scip, param.c_str(), value));
    }
    for (const auto& [param, value] : m_real_params) {
        SCIP_CHECK(lib.SCIPsetRealParam(m_scip, param.c_str(), value));
    }
    for (const auto& [param, value] : m_bool_params) {
        SCIP_CHECK(lib.SCIPsetBoolParam(m_scip, param.c_str(), value));
    }

}

// ---------------------------------------------------------------------------------------------------------------------
// Building and updating
// ---------------------------------------------------------------------------------------------------------------------

void idol::Optimizers::SCIP::hook_build() {
    // Variables and constraints are added by the base class; the objective is set by hook_update_objective.
}

double idol::Optimizers::SCIP::lpi_value(double t_value) const {
    const double infinity = get_dynamic_lib().SCIPlpiInfinity(m_lpi);
    if (is_pos_inf(t_value)) { return infinity; }
    if (is_neg_inf(t_value)) { return -infinity; }
    return t_value;
}

std::pair<double, double> idol::Optimizers::SCIP::lpi_sides(const Ctr &t_ctr) const {
    const auto& model = parent();
    const double infinity = get_dynamic_lib().SCIPlpiInfinity(m_lpi);
    const double rhs = lpi_value(model.get_ctr_rhs(t_ctr));
    switch (model.get_ctr_type(t_ctr)) {
        case LessOrEqual: return { -infinity, rhs };
        case GreaterOrEqual: return { rhs, infinity };
        case Equal: return { rhs, rhs };
        default: throw Exception("Unexpected constraint type.");
    }
}

SCIP_VAR *idol::Optimizers::SCIP::add_scip_var(const Var &t_var) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    SCIP_VAR* result = nullptr;
    SCIP_CHECK(lib.SCIPcreateVarBasic(m_scip,
                                      &result,
                                      t_var.name().c_str(),
                                      scip_value(model.get_var_lb(t_var)),
                                      scip_value(model.get_var_ub(t_var)),
                                      model.get_var_obj(t_var),
                                      scip_type(t_var)));
    SCIP_CHECK(lib.SCIPaddVar(m_scip, result));

    // The problem holds a reference to the variable, which stays valid as long as it belongs to the problem.
    SCIP_VAR* reference = result;
    SCIP_CHECK(lib.SCIPreleaseVar(m_scip, &reference));

    return result;
}

SCIP_CONS *idol::Optimizers::SCIP::add_scip_ctr(const Ctr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    std::vector<SCIP_VAR*> vars;
    std::vector<double> coefficients;
    for (const auto& [var, coefficient] : model.get_ctr_row(t_ctr)) {
        if (!has_lazy(var)) { // if the variable has no lazy, it will be created right after, with its column
            continue;
        }
        vars.push_back(lazy(var).impl().var);
        coefficients.push_back(coefficient);
    }
    const auto [lhs, rhs] = scip_sides(model.get_ctr_type(t_ctr), model.get_ctr_rhs(t_ctr));

    SCIP_CONS* result = nullptr;
    SCIP_CHECK(lib.SCIPcreateConsBasicLinear(m_scip, &result, t_ctr.name().c_str(), (int) vars.size(), vars.data(),
                                             coefficients.data(), lhs, rhs));
    SCIP_CHECK(lib.SCIPaddCons(m_scip, result));

    SCIP_CONS* reference = result;
    SCIP_CHECK(lib.SCIPreleaseCons(m_scip, &reference));

    return result;
}

SCIP_CONS *idol::Optimizers::SCIP::add_scip_qctr(const QCtr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto& expression = model.get_qctr_expr(t_ctr);

    // expression (type) 0, i.e., linear + quadratic (type) -constant
    std::vector<SCIP_VAR*> linear_vars, quadratic_vars1, quadratic_vars2;
    std::vector<double> linear_coefficients, quadratic_coefficients;
    for (const auto& [var, coefficient] : expression.affine().linear()) {
        linear_vars.push_back(lazy(var).impl().var);
        linear_coefficients.push_back(coefficient);
    }
    for (const auto& [pair, coefficient] : expression) {
        quadratic_vars1.push_back(lazy(pair.first).impl().var);
        quadratic_vars2.push_back(lazy(pair.second).impl().var);
        quadratic_coefficients.push_back(coefficient);
    }
    const auto [lhs, rhs] = scip_sides(model.get_qctr_type(t_ctr), -expression.affine().constant());

    SCIP_CONS* result = nullptr;
    SCIP_CHECK(lib.SCIPcreateConsBasicQuadraticNonlinear(m_scip, &result, t_ctr.name().c_str(),
                                                         (int) linear_vars.size(), linear_vars.data(), linear_coefficients.data(),
                                                         (int) quadratic_vars1.size(), quadratic_vars1.data(), quadratic_vars2.data(),
                                                         quadratic_coefficients.data(), lhs, rhs));
    SCIP_CHECK(lib.SCIPaddCons(m_scip, result));

    SCIP_CONS* reference = result;
    SCIP_CHECK(lib.SCIPreleaseCons(m_scip, &reference));

    return result;
}

SCIP_CONS *idol::Optimizers::SCIP::add_scip_sosctr(const SOSCtr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    std::vector<SCIP_VAR*> vars;
    for (const auto& var : model.get_sosctr_vars(t_ctr)) {
        vars.push_back(lazy(var).impl().var);
    }
    auto weights = model.get_sosctr_weights(t_ctr);

    SCIP_CONS* result = nullptr;
    if (model.is_sos1(t_ctr)) {
        SCIP_CHECK(lib.SCIPcreateConsBasicSOS1(m_scip, &result, t_ctr.name().c_str(), (int) vars.size(), vars.data(), weights.data()));
    } else {
        SCIP_CHECK(lib.SCIPcreateConsBasicSOS2(m_scip, &result, t_ctr.name().c_str(), (int) vars.size(), vars.data(), weights.data()));
    }
    SCIP_CHECK(lib.SCIPaddCons(m_scip, result));

    SCIP_CONS* reference = result;
    SCIP_CHECK(lib.SCIPreleaseCons(m_scip, &reference));

    return result;
}

idol::impl::SCIPVar idol::Optimizers::SCIP::hook_add(const Var &t_var, bool t_add_column) {

    ensure_problem_stage();
    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    impl::SCIPVar result;

    // Column of the LP interface
    std::vector<int> rows;
    std::vector<double> coefficients;
    if (t_add_column) {
        for (const auto& [ctr, coefficient] : model.get_var_column(t_var)) {
            if (has_lazy(ctr) && lazy(ctr).has_impl()) {
                rows.push_back(lazy(ctr).impl().row);
                coefficients.push_back(coefficient);
            }
        }
    }
    const double objective = model.get_var_obj(t_var);
    const double lb = lpi_value(model.get_var_lb(t_var));
    const double ub = lpi_value(model.get_var_ub(t_var));
    const int begin = 0;
    SCIP_CHECK(lib.SCIPlpiGetNCols(m_lpi, &result.column));
    SCIP_CHECK(lib.SCIPlpiAddCols(m_lpi, 1, &objective, &lb, &ub, nullptr, (int) rows.size(), &begin, rows.data(), coefficients.data()));

    // Variable of SCIP
    if (m_scip) {
        result.var = add_scip_var(t_var);
        if (t_add_column) {
            for (const auto& [ctr, coefficient] : model.get_var_column(t_var)) {
                if (has_lazy(ctr) && lazy(ctr).has_impl()) {
                    SCIP_CHECK(lib.SCIPaddCoefLinear(m_scip, lazy(ctr).impl().cons, result.var, coefficient));
                }
            }
        }
    }

    return result;
}

idol::impl::SCIPCtr idol::Optimizers::SCIP::hook_add(const Ctr &t_ctr) {

    ensure_problem_stage();
    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    impl::SCIPCtr result;

    // Row of the LP interface
    std::vector<int> columns;
    std::vector<double> coefficients;
    for (const auto& [var, coefficient] : model.get_ctr_row(t_ctr)) {
        if (!has_lazy(var)) { // if the variable has no lazy, it will be created right after, with its column
            continue;
        }
        columns.push_back(lazy(var).impl().column);
        coefficients.push_back(coefficient);
    }
    const auto [lhs, rhs] = lpi_sides(t_ctr);
    const int begin = 0;
    SCIP_CHECK(lib.SCIPlpiGetNRows(m_lpi, &result.row));
    SCIP_CHECK(lib.SCIPlpiAddRows(m_lpi, 1, &lhs, &rhs, nullptr, (int) columns.size(), &begin, columns.data(), coefficients.data()));

    // Constraint of SCIP
    if (m_scip) {
        result.cons = add_scip_ctr(t_ctr);
    }

    return result;
}

SCIP_CONS *idol::Optimizers::SCIP::hook_add(const QCtr &t_ctr) {
    ensure_problem_stage();
    return m_scip ? add_scip_qctr(t_ctr) : nullptr; // otherwise, added by create_scip
}

SCIP_CONS *idol::Optimizers::SCIP::hook_add(const SOSCtr &t_ctr) {
    ensure_problem_stage();
    return m_scip ? add_scip_sosctr(t_ctr) : nullptr; // otherwise, added by create_scip
}

void idol::Optimizers::SCIP::hook_update_matrix(const Ctr &t_ctr, const Var &t_var, double t_constant) {

    ensure_problem_stage();
    auto& lib = get_dynamic_lib();
    const auto& ctr = lazy(t_ctr).impl();
    const auto& var = lazy(t_var).impl();

    SCIP_CHECK(lib.SCIPlpiChgCoef(m_lpi, ctr.row, var.column, t_constant));

    if (m_scip) {
        SCIP_CHECK(lib.SCIPchgCoefLinear(m_scip, ctr.cons, var.var, t_constant));
    }
}

void idol::Optimizers::SCIP::hook_update() {

}

void idol::Optimizers::SCIP::hook_update(const Var &t_var) {

    ensure_problem_stage();
    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto& impl = lazy(t_var).impl();

    const double lb = lpi_value(model.get_var_lb(t_var));
    const double ub = lpi_value(model.get_var_ub(t_var));
    const double objective = model.get_var_obj(t_var);
    SCIP_CHECK(lib.SCIPlpiChgBounds(m_lpi, 1, &impl.column, &lb, &ub));
    SCIP_CHECK(lib.SCIPlpiChgObj(m_lpi, 1, &impl.column, &objective));

    if (!m_scip) {
        return;
    }

    // The bounds are relaxed first, so that the intermediate bounds are never crossed.
    const double infinity = lib.SCIPinfinity(m_scip);
    SCIP_CHECK(lib.SCIPchgVarLb(m_scip, impl.var, -infinity));
    SCIP_CHECK(lib.SCIPchgVarUb(m_scip, impl.var, infinity));

    SCIP_Bool infeasible = false;
    SCIP_CHECK(lib.SCIPchgVarType(m_scip, impl.var, scip_type(t_var), &infeasible));

    SCIP_CHECK(lib.SCIPchgVarLb(m_scip, impl.var, scip_value(model.get_var_lb(t_var))));
    SCIP_CHECK(lib.SCIPchgVarUb(m_scip, impl.var, scip_value(model.get_var_ub(t_var))));
    SCIP_CHECK(lib.SCIPchgVarObj(m_scip, impl.var, objective));
}

void idol::Optimizers::SCIP::hook_update(const Ctr &t_ctr) {

    ensure_problem_stage();
    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto& impl = lazy(t_ctr).impl();

    const auto [lp_lhs, lp_rhs] = lpi_sides(t_ctr);
    SCIP_CHECK(lib.SCIPlpiChgSides(m_lpi, 1, &impl.row, &lp_lhs, &lp_rhs));

    if (!m_scip) {
        return;
    }

    const auto [lhs, rhs] = scip_sides(model.get_ctr_type(t_ctr), model.get_ctr_rhs(t_ctr));
    const double infinity = lib.SCIPinfinity(m_scip);
    SCIP_CHECK(lib.SCIPchgLhsLinear(m_scip, impl.cons, -infinity));
    SCIP_CHECK(lib.SCIPchgRhsLinear(m_scip, impl.cons, rhs));
    SCIP_CHECK(lib.SCIPchgLhsLinear(m_scip, impl.cons, lhs));
}

void idol::Optimizers::SCIP::remove_objective_epigraph() {

    auto& lib = get_dynamic_lib();

    if (m_objective_epigraph_ctr) {
        SCIP_CHECK(lib.SCIPdelCons(m_scip, m_objective_epigraph_ctr));
        m_objective_epigraph_ctr = nullptr;
    }
    if (m_objective_epigraph) {
        SCIP_Bool deleted = false;
        SCIP_CHECK(lib.SCIPdelVar(m_scip, m_objective_epigraph, &deleted));
        m_objective_epigraph = nullptr;
    }
}

void idol::Optimizers::SCIP::hook_update_objective() {

    ensure_problem_stage();
    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto& objective = model.get_obj_expr();

    // The LP interface holds the linear part; the constant is added to the results. A quadratic objective is never
    // solved by the LP interface.
    std::vector<int> columns;
    std::vector<double> coefficients;
    columns.reserve(model.vars().size());
    coefficients.reserve(model.vars().size());
    for (const auto& var : model.vars()) {
        columns.push_back(lazy(var).impl().column);
        coefficients.push_back(objective.affine().linear().get(var));
    }
    SCIP_CHECK(lib.SCIPlpiChgObj(m_lpi, (int) columns.size(), columns.data(), coefficients.data()));

    if (!m_scip) {
        return;
    }

    for (const auto& var : model.vars()) {
        SCIP_CHECK(lib.SCIPchgVarObj(m_scip, lazy(var).impl().var, objective.affine().linear().get(var)));
    }

    SCIP_CHECK(lib.SCIPaddOrigObjoffset(m_scip, objective.affine().constant() - lib.SCIPgetOrigObjoffset(m_scip)));

    // Quadratic part: min t  s.t.  quadratic part - t <= 0.
    remove_objective_epigraph();
    if (!objective.has_quadratic()) {
        return;
    }

    const double infinity = lib.SCIPinfinity(m_scip);
    SCIP_CHECK(lib.SCIPcreateVarBasic(m_scip, &m_objective_epigraph, "__objective_epigraph", -infinity, infinity, 1.,
                                      SCIP_VARTYPE_CONTINUOUS));
    SCIP_CHECK(lib.SCIPaddVar(m_scip, m_objective_epigraph));
    SCIP_VAR* reference = m_objective_epigraph;
    SCIP_CHECK(lib.SCIPreleaseVar(m_scip, &reference));

    std::vector<SCIP_VAR*> quadratic_vars1, quadratic_vars2;
    std::vector<double> quadratic_coefficients;
    for (const auto& [pair, coefficient] : objective) {
        quadratic_vars1.push_back(lazy(pair.first).impl().var);
        quadratic_vars2.push_back(lazy(pair.second).impl().var);
        quadratic_coefficients.push_back(coefficient);
    }
    SCIP_VAR* epigraph = m_objective_epigraph;
    double minus_one = -1.;
    SCIP_CHECK(lib.SCIPcreateConsBasicQuadraticNonlinear(m_scip, &m_objective_epigraph_ctr, "__objective_epigraph",
                                                         1, &epigraph, &minus_one,
                                                         (int) quadratic_vars1.size(), quadratic_vars1.data(),
                                                         quadratic_vars2.data(), quadratic_coefficients.data(),
                                                         -infinity, 0.));
    SCIP_CHECK(lib.SCIPaddCons(m_scip, m_objective_epigraph_ctr));
    SCIP_CONS* cons_reference = m_objective_epigraph_ctr;
    SCIP_CHECK(lib.SCIPreleaseCons(m_scip, &cons_reference));
}

void idol::Optimizers::SCIP::hook_update_rhs() {
    for (const auto& ctr : parent().ctrs()) {
        hook_update(ctr);
    }
}

void idol::Optimizers::SCIP::hook_remove(const Var &t_var) {

    ensure_problem_stage();
    auto& lib = get_dynamic_lib();
    const auto impl = lazy(t_var).impl();

    // The columns after the removed one are shifted.
    SCIP_CHECK(lib.SCIPlpiDelCols(m_lpi, impl.column, impl.column));
    for (const auto& var : parent().vars()) {
        auto& lazy_var = lazy(var);
        if (lazy_var.has_impl() && lazy_var.impl().column > impl.column) {
            lazy_var.impl().column -= 1;
        }
    }

    if (!m_scip) {
        return;
    }

    // The coefficients of the variable are removed from its constraints first.
    for (const auto& [ctr, coefficient] : parent().get_var_column(t_var)) {
        if (has_lazy(ctr) && lazy(ctr).has_impl()) {
            SCIP_CHECK(lib.SCIPchgCoefLinear(m_scip, lazy(ctr).impl().cons, impl.var, 0.));
        }
    }

    SCIP_Bool deleted = false;
    SCIP_CHECK(lib.SCIPdelVar(m_scip, impl.var, &deleted));
    if (!deleted) {
        throw Exception("SCIP could not delete variable " + t_var.name() + ".");
    }
}

void idol::Optimizers::SCIP::hook_remove(const Ctr &t_ctr) {

    ensure_problem_stage();
    auto& lib = get_dynamic_lib();
    const auto impl = lazy(t_ctr).impl();

    // The rows after the removed one are shifted.
    SCIP_CHECK(lib.SCIPlpiDelRows(m_lpi, impl.row, impl.row));
    for (const auto& ctr : parent().ctrs()) {
        auto& lazy_ctr = lazy(ctr);
        if (lazy_ctr.has_impl() && lazy_ctr.impl().row > impl.row) {
            lazy_ctr.impl().row -= 1;
        }
    }

    if (m_scip) {
        SCIP_CHECK(lib.SCIPdelCons(m_scip, impl.cons));
    }
}

void idol::Optimizers::SCIP::hook_remove(const QCtr &t_ctr) {
    ensure_problem_stage();
    if (m_scip) {
        SCIP_CHECK(get_dynamic_lib().SCIPdelCons(m_scip, lazy(t_ctr).impl()));
    }
}

void idol::Optimizers::SCIP::hook_remove(const SOSCtr &t_ctr) {
    ensure_problem_stage();
    if (m_scip) {
        SCIP_CHECK(get_dynamic_lib().SCIPdelCons(m_scip, lazy(t_ctr).impl()));
    }
}

void idol::Optimizers::SCIP::hook_write(const std::string &t_name) {
    ensure_problem_stage();
    if (!m_scip) {
        create_scip();
    }
    SCIP_CHECK(get_dynamic_lib().SCIPwriteOrigProblem(m_scip, t_name.c_str(), nullptr, false));
}

// ---------------------------------------------------------------------------------------------------------------------
// Solving
// ---------------------------------------------------------------------------------------------------------------------

void idol::Optimizers::SCIP::hook_optimize() {

    auto& lib = get_dynamic_lib();

    // Each solve starts from the current problem.
    ensure_problem_stage();
    m_solution_index = 0;

    if (is_linear_continuous()) {
        solve_lp();
        return;
    }

    if (!m_scip) {
        create_scip();
    }

    apply_parameters();

    if (m_callback) {
        m_callback->include();
    }

    SCIP_CHECK(lib.SCIPsolve(m_scip));

    // Without presolve, SCIP distinguishes infeasibility from unboundedness.
    if (lib.SCIPgetStatus(m_scip) == SCIP_STATUS_INFORUNBD && get_param_infeasible_or_unbounded_info() && get_param_presolve()) {
        SCIP_CHECK(lib.SCIPfreeTransform(m_scip));
        SCIP_CHECK(lib.SCIPsetPresolving(m_scip, SCIP_PARAMSETTING_OFF, true));
        SCIP_CHECK(lib.SCIPsolve(m_scip));
        SCIP_CHECK(lib.SCIPsetPresolving(m_scip, SCIP_PARAMSETTING_DEFAULT, true));
    }

}

bool idol::Optimizers::SCIP::is_linear_continuous() const {

    const auto& model = parent();

    // Callbacks act during the branch-and-cut of SCIP.
    if (m_callback || model.get_obj_expr().has_quadratic() || model.qctrs().size() > 0 || model.sosctrs().size() > 0) {
        return false;
    }

    if (m_continuous_relaxation) {
        return true;
    }

    for (const auto& var : model.vars()) {
        if (model.get_var_type(var) != Continuous) {
            return false;
        }
    }

    return true;
}

void idol::Optimizers::SCIP::solve_lp() {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    m_lp = LPResult();
    auto& result = *m_lp;

    const double remaining_time = get_remaining_time();
    if (remaining_time <= 0.) {
        result.status = Unknown;
        result.reason = TimeLimit;
        return;
    }

    // The LP interface keeps its parameters: all of them are set at each solve.
    auto* lpi = m_lpi;
    SCIP_CHECK(lib.SCIPlpiSetIntpar(lpi, SCIP_LPPAR_FROMSCRATCH, false));
    SCIP_CHECK(lib.SCIPlpiSetIntpar(lpi, SCIP_LPPAR_LPINFO, get_param_logs()));
    SCIP_CHECK(lib.SCIPlpiSetIntpar(lpi, SCIP_LPPAR_PRESOLVING, get_param_presolve()));
    SCIP_CHECK(lib.SCIPlpiSetRealpar(lpi, SCIP_LPPAR_FEASTOL, get_tol_feasibility()));
    SCIP_CHECK(lib.SCIPlpiSetRealpar(lpi, SCIP_LPPAR_DUALFEASTOL, get_tol_optimality()));
    SCIP_CHECK(lib.SCIPlpiSetRealpar(lpi, SCIP_LPPAR_LPTILIM, std::min(remaining_time, lib.SCIPlpiInfinity(lpi))));

    // Warm started from the last basis, if any.
    SCIP_CHECK(lib.SCIPlpiSolveDual(lpi));

    // The dual simplex may stop without a certificate: the primal simplex, from scratch, settles the status.
    const bool needs_ray = lib.SCIPlpiExistsPrimalRay(lpi) && !lib.SCIPlpiHasPrimalRay(lpi);
    const bool needs_farkas = lib.SCIPlpiIsPrimalInfeasible(lpi) && !lib.SCIPlpiHasDualRay(lpi);
    const bool undecided = lib.SCIPlpiIsDualInfeasible(lpi) && !lib.SCIPlpiIsPrimalFeasible(lpi) && !lib.SCIPlpiIsPrimalInfeasible(lpi);
    if (needs_ray || needs_farkas || (undecided && get_param_infeasible_or_unbounded_info())) {
        SCIP_CHECK(lib.SCIPlpiSetIntpar(lpi, SCIP_LPPAR_FROMSCRATCH, true));
        SCIP_CHECK(lib.SCIPlpiSolvePrimal(lpi));
    }

    int n_cols = 0, n_rows = 0;
    SCIP_CHECK(lib.SCIPlpiGetNCols(lpi, &n_cols));
    SCIP_CHECK(lib.SCIPlpiGetNRows(lpi, &n_rows));
    const double constant = model.get_obj_expr().affine().constant();

    if (lib.SCIPlpiIsOptimal(lpi)) {
        result.status = Optimal;
        result.reason = Proved;
        result.primal.resize(n_cols);
        result.reduced_cost.resize(n_cols);
        result.dual.resize(n_rows);
        SCIP_CHECK(lib.SCIPlpiGetSol(lpi, &result.objective, result.primal.data(), result.dual.data(), nullptr, result.reduced_cost.data()));
        result.objective += constant;
        return;
    }

    if (lib.SCIPlpiIsPrimalInfeasible(lpi)) {
        result.status = Infeasible;
        result.reason = Proved;
        if (lib.SCIPlpiHasDualRay(lpi)) {
            result.farkas.resize(n_rows);
            SCIP_CHECK(lib.SCIPlpiGetDualfarkas(lpi, result.farkas.data()));
        }
        return;
    }

    if (lib.SCIPlpiIsPrimalUnbounded(lpi)) {
        result.status = Unbounded;
        result.reason = Proved;
        if (lib.SCIPlpiHasPrimalRay(lpi)) {
            result.ray.resize(n_cols);
            SCIP_CHECK(lib.SCIPlpiGetPrimalRay(lpi, result.ray.data()));
        }
        return;
    }

    if (lib.SCIPlpiIsDualInfeasible(lpi)) {
        result.status = InfOrUnbnd;
        result.reason = Proved;
        return;
    }

    result.status = Unknown;
    result.reason = lib.SCIPlpiIsTimelimExc(lpi) ? TimeLimit : NotSpecified;
}

void idol::Optimizers::SCIP::terminate() {
    auto& lib = get_dynamic_lib();
    if (m_scip && lib.SCIPgetStage(m_scip) == SCIP_STAGE_SOLVING) {
        SCIP_CHECK(lib.SCIPinterruptSolve(m_scip));
    }
    Optimizer::terminate();
}

// ---------------------------------------------------------------------------------------------------------------------
// Results
// ---------------------------------------------------------------------------------------------------------------------

std::pair<idol::SolutionStatus, idol::SolutionReason> idol::Optimizers::SCIP::scip_status() const {

    auto& lib = get_dynamic_lib();

    if (m_lp) {
        return { m_lp->status, m_lp->reason };
    }

    if (!m_scip) {
        return { Loaded, NotSpecified };
    }

    if (lib.SCIPgetStage(m_scip) < SCIP_STAGE_TRANSFORMED) {
        return { Loaded, NotSpecified };
    }

    const bool has_solution = lib.SCIPgetNSols(m_scip) > 0;
    const SolutionStatus stopped = has_solution ? Feasible : Unknown;

    switch (lib.SCIPgetStatus(m_scip)) {
        case SCIP_STATUS_OPTIMAL: return { Optimal, Proved };
        case SCIP_STATUS_GAPLIMIT: return { has_solution ? Optimal : Unknown, Proved }; // within the gap tolerances
        case SCIP_STATUS_INFEASIBLE: return { Infeasible, Proved };
        case SCIP_STATUS_UNBOUNDED: return { Unbounded, Proved };
        case SCIP_STATUS_INFORUNBD: return { InfOrUnbnd, Proved };
        case SCIP_STATUS_USERINTERRUPT:
        case SCIP_STATUS_TERMINATE: return { stopped, Interrupted };
        case SCIP_STATUS_NODELIMIT:
        case SCIP_STATUS_TOTALNODELIMIT:
        case SCIP_STATUS_STALLNODELIMIT: return { stopped, NodeLimit };
        case SCIP_STATUS_TIMELIMIT: return { stopped, TimeLimit };
        case SCIP_STATUS_MEMLIMIT: return { stopped, MemoryLimit };
        case SCIP_STATUS_PRIMALLIMIT:
        case SCIP_STATUS_DUALLIMIT: return { stopped, ObjLimit };
        case SCIP_STATUS_SOLLIMIT:
        case SCIP_STATUS_BESTSOLLIMIT: return { stopped, SolutionLimit };
        case SCIP_STATUS_RESTARTLIMIT: return { stopped, NotSpecified };
        default: return { stopped, NotSpecified };
    }
}

idol::SolutionStatus idol::Optimizers::SCIP::get_status() const {
    return scip_status().first;
}

idol::SolutionReason idol::Optimizers::SCIP::get_reason() const {
    return scip_status().second;
}

double idol::Optimizers::SCIP::get_best_obj() const {
    const auto status = get_status();
    if (status == Unbounded) {
        return -Inf;
    }
    if (status == Infeasible || status == InfOrUnbnd || status == Loaded || get_n_solutions() == 0) {
        return Inf;
    }
    if (m_lp) {
        return m_lp->objective;
    }
    return idol_value(get_dynamic_lib().SCIPgetPrimalbound(m_scip));
}

double idol::Optimizers::SCIP::get_best_bound() const {
    const auto status = get_status();
    if (status == Infeasible) {
        return Inf;
    }
    if (status == Unbounded || status == InfOrUnbnd || status == Loaded) {
        return -Inf;
    }
    if (m_lp) {
        return status == Optimal ? m_lp->objective : -Inf;
    }
    return idol_value(get_dynamic_lib().SCIPgetDualbound(m_scip));
}

double idol::Optimizers::SCIP::get_var_primal(const Var &t_var) const {
    if (const auto status = get_status() ; status != Optimal && status != Feasible) {
        throw Exception("Primal solution not available.");
    }
    if (m_lp) {
        return m_lp->primal[lazy(t_var).impl().column];
    }
    return get_dynamic_lib().SCIPgetSolVal(m_scip, current_solution(), lazy(t_var).impl().var);
}

double idol::Optimizers::SCIP::get_var_reduced_cost(const Var &t_var) const {
    if (!m_lp || m_lp->reduced_cost.empty()) {
        throw Exception("Reduced costs are only available for linear problems with continuous variables solved to optimality.");
    }
    return m_lp->reduced_cost[lazy(t_var).impl().column];
}

double idol::Optimizers::SCIP::get_var_ray(const Var &t_var) const {
    if (m_lp) {
        if (m_lp->ray.empty()) {
            throw Exception("Ray not available.");
        }
        return m_lp->ray[lazy(t_var).impl().column];
    }
    auto& lib = get_dynamic_lib();
    if (get_status() != Unbounded || !lib.SCIPhasPrimalRay(m_scip)) {
        throw Exception("Ray not available.");
    }
    return lib.SCIPgetPrimalRayVal(m_scip, lazy(t_var).impl().var);
}

double idol::Optimizers::SCIP::get_ctr_dual(const Ctr &t_ctr) const {
    if (!m_lp || m_lp->dual.empty()) {
        throw Exception("Duals are only available for linear problems with continuous variables solved to optimality.");
    }
    return m_lp->dual[lazy(t_ctr).impl().row];
}

double idol::Optimizers::SCIP::get_ctr_farkas(const Ctr &t_ctr) const {
    if (!m_lp || m_lp->farkas.empty()) {
        throw Exception("Farkas certificates are only available for infeasible linear problems with continuous variables.");
    }
    return m_lp->farkas[lazy(t_ctr).impl().row];
}

double idol::Optimizers::SCIP::get_relative_gap() const {
    return relative_gap(get_best_bound(), get_best_obj());
}

double idol::Optimizers::SCIP::get_absolute_gap() const {
    return absolute_gap(get_best_bound(), get_best_obj());
}

unsigned int idol::Optimizers::SCIP::get_n_solutions() const {
    if (m_lp) {
        return m_lp->status == Optimal;
    }
    if (!m_scip) {
        return 0;
    }
    auto& lib = get_dynamic_lib();
    if (lib.SCIPgetStage(m_scip) < SCIP_STAGE_TRANSFORMED) {
        return 0;
    }
    return (unsigned int) lib.SCIPgetNSols(m_scip);
}

unsigned int idol::Optimizers::SCIP::get_solution_index() const {
    return m_solution_index;
}

void idol::Optimizers::SCIP::set_solution_index(unsigned int t_index) {
    if (t_index >= get_n_solutions()) {
        throw Exception("Solution index out of bounds.");
    }
    m_solution_index = t_index;
}

// ---------------------------------------------------------------------------------------------------------------------
// Parameters
// ---------------------------------------------------------------------------------------------------------------------

void idol::Optimizers::SCIP::set_param_logs(bool t_value) {
    Optimizer::set_param_logs(t_value);
    if (m_scip) {
        get_dynamic_lib().SCIPsetMessagehdlrQuiet(m_scip, !t_value);
    }
}

void idol::Optimizers::SCIP::set_param_presolve(bool t_value) {
    Optimizer::set_param_presolve(t_value);
}

void idol::Optimizers::SCIP::set_param_time_limit(double t_time_limit) {
    Optimizer::set_param_time_limit(t_time_limit);
}

void idol::Optimizers::SCIP::set_param_best_obj_stop(double t_best_obj_stop) {
    Optimizer::set_param_best_obj_stop(t_best_obj_stop);
}

void idol::Optimizers::SCIP::set_param_best_bound_stop(double t_best_bound_stop) {
    Optimizer::set_param_best_bound_stop(t_best_bound_stop);
}

void idol::Optimizers::SCIP::set_tol_mip_relative_gap(double t_relative_gap_tolerance) {
    Optimizer::set_tol_mip_relative_gap(t_relative_gap_tolerance);
}

void idol::Optimizers::SCIP::set_tol_mip_absolute_gap(double t_absolute_gap_tolerance) {
    Optimizer::set_tol_mip_absolute_gap(t_absolute_gap_tolerance);
}

void idol::Optimizers::SCIP::set_tol_feasibility(double t_tol_feasibility) {
    Optimizer::set_tol_feasibility(t_tol_feasibility);
}

void idol::Optimizers::SCIP::set_tol_optimality(double t_tol_optimality) {
    Optimizer::set_tol_optimality(t_tol_optimality);
}

void idol::Optimizers::SCIP::set_param(const std::string &t_param, int t_value) {
    m_int_params[t_param] = t_value;
}

void idol::Optimizers::SCIP::set_param(const std::string &t_param, double t_value) {
    m_real_params[t_param] = t_value;
}

void idol::Optimizers::SCIP::set_param(const std::string &t_param, bool t_value) {
    m_bool_params[t_param] = t_value;
}

// The basis is that of the LP interface, which solves the linear problems with continuous variables; the status of a
// row is that of its activity.

bool idol::Optimizers::SCIP::has_basis() const {
    return m_lp && (m_lp->status == Optimal || m_lp->status == Infeasible || m_lp->status == Unbounded);
}

bool idol::Optimizers::SCIP::supports_basis() const {
    return is_linear_continuous();
}

idol::Basis idol::Optimizers::SCIP::get_basis() const {

    if (!has_basis()) {
        throw Exception("No basis is available.");
    }

    auto& lib = get_dynamic_lib();
    int n_cols = 0, n_rows = 0;
    SCIP_CHECK(lib.SCIPlpiGetNCols(m_lpi, &n_cols));
    SCIP_CHECK(lib.SCIPlpiGetNRows(m_lpi, &n_rows));
    std::vector<int> col_status(std::max(1, n_cols)), row_status(std::max(1, n_rows));
    SCIP_CHECK(lib.SCIPlpiGetBase(m_lpi, col_status.data(), row_status.data()));

    Basis result;
    for (const auto& var : parent().vars()) {
        switch (col_status[lazy(var).impl().column]) {
            case SCIP_BASESTAT_BASIC: result.variables.emplace(var, BasisStatus::Basic); break;
            case SCIP_BASESTAT_UPPER: result.variables.emplace(var, BasisStatus::AtUpper); break;
            case SCIP_BASESTAT_ZERO: result.variables.emplace(var, BasisStatus::Free); break;
            default: result.variables.emplace(var, BasisStatus::AtLower);
        }
    }
    for (const auto& ctr : parent().ctrs()) {
        const bool is_basic = row_status[lazy(ctr).impl().row] == SCIP_BASESTAT_BASIC;
        result.constraints.emplace(ctr, is_basic ? BasisStatus::Basic : Basis::tight_status(parent().get_ctr_type(ctr)));
    }
    return result;
}

void idol::Optimizers::SCIP::set_basis(const Basis& t_basis) {

    if (!supports_basis()) {
        throw Exception("A basis can only be set for linear problems with continuous variables.");
    }

    auto& lib = get_dynamic_lib();
    int n_cols = 0, n_rows = 0;
    SCIP_CHECK(lib.SCIPlpiGetNCols(m_lpi, &n_cols));
    SCIP_CHECK(lib.SCIPlpiGetNRows(m_lpi, &n_rows));
    std::vector<int> col_status(std::max(1, n_cols), SCIP_BASESTAT_LOWER), row_status(std::max(1, n_rows), SCIP_BASESTAT_BASIC);

    for (const auto& var : parent().vars()) {
        auto& status = col_status[lazy(var).impl().column];
        switch (t_basis.status(var, parent().get_var_lb(var), parent().get_var_ub(var))) {
            case BasisStatus::Basic: status = SCIP_BASESTAT_BASIC; break;
            case BasisStatus::AtLower: status = SCIP_BASESTAT_LOWER; break;
            case BasisStatus::AtUpper: status = SCIP_BASESTAT_UPPER; break;
            case BasisStatus::Free: status = SCIP_BASESTAT_ZERO; break;
        }
    }
    for (const auto& ctr : parent().ctrs()) {
        if (t_basis.is_basic(ctr)) { continue; }
        row_status[lazy(ctr).impl().row] = parent().get_ctr_type(ctr) == LessOrEqual ? SCIP_BASESTAT_UPPER : SCIP_BASESTAT_LOWER;
    }

    SCIP_CHECK(lib.SCIPlpiSetBase(m_lpi, col_status.data(), row_status.data()));
}
