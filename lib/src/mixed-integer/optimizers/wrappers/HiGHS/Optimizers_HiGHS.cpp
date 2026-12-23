//
// Created by henri on 14/02/23.
//
#include <csignal>
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/Optimizers_HiGHS.h"
#include "idol/general/optimizers/Algorithm.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/headers/header_HConst.h"
#include <dlfcn.h>
#include <filesystem>

#define HIGHS_SYM_LOAD(name) {   \
name = (name##_t) dlsym(m_handle, #name);          \
const char* err = dlerror();                             \
if (err)                                                 \
throw std::runtime_error(std::string("Missing HiGHS symbol ") + #name + ": " + err); \
}

std::unique_ptr<idol::Optimizers::HiGHS::DynamicLib> idol::Optimizers::HiGHS::m_dynamic_lib;

idol::Optimizers::HiGHS::HiGHS(const Model &t_model, bool t_continuous_relaxation)
    : OptimizerWithLazyUpdates(t_model),
      m_continuous_relaxation(t_continuous_relaxation) {

    auto& lib = get_dynamic_lib();
    m_model = lib.Highs_create();
    lib.Highs_setBoolOptionValue(m_model, "output_flag", get_param_logs());
    if (lib.Highs_setCallback && lib.Highs_startCallback) {
        if (lib.Highs_setCallback(m_model, interruption_callback, this) != kHighsStatusOk ||
            lib.Highs_startCallback(m_model, kHighsCallbackSimplexInterrupt) != kHighsStatusOk ||
            lib.Highs_startCallback(m_model, kHighsCallbackIpmInterrupt) != kHighsStatusOk ||
            lib.Highs_startCallback(m_model, kHighsCallbackMipInterrupt) != kHighsStatusOk) {
            lib.Highs_destroy(m_model);
            m_model = nullptr;
            throw Exception("Could not register HiGHS interruption callbacks.");
        }
    }

}

std::string idol::Optimizers::HiGHS::DynamicLib::find_library() {

    // 1. Environment variable override
    if (const char* env = std::getenv("IDOL_HiGHS_PATH")) {
        std::string path(env);
        if (std::filesystem::exists(path)) {
            return path;
        }
        std::cerr << "WARNING: IDOL_HiGHS_PATH is set, but the file does not exists: " << path << std::endl;
    }

    // 2. Standard locations (macOS + Linux)
    const std::vector<std::string> candidates = {

        // ---- macOS (Homebrew) ----
        "/opt/homebrew/opt/highs/lib/libhighs.dylib",   // Apple Silicon
        "/usr/local/opt/highs/lib/libhighs.dylib",     // Intel mac
        "/opt/homebrew/lib/libhighs.dylib",
        "/usr/local/lib/libhighs.dylib",

        // ---- Linux ----
        "/usr/lib/libhighs.so",
        "/usr/lib64/libhighs.so",
        "/usr/local/lib/libhighs.so",
        "/usr/local/lib64/libhighs.so",
        "/lib/x86_64-linux-gnu/libhighs.so",
        "/usr/lib/x86_64-linux-gnu/libhighs.so",

        // ---- Fallback (let loader resolve) ----
        "libhighs.dylib",
        "libhighs.so"
    };

    for (const auto& path : candidates) {
        if (std::filesystem::exists(path)) {
            return path;
        }
    }

    return "";
}

idol::Optimizers::HiGHS::DynamicLib::DynamicLib() {

    const auto HiGHS_path = find_library();

    if (HiGHS_path.empty()) {
        return;
    }

    m_handle = dlopen(HiGHS_path.c_str(), RTLD_LAZY);

    if (!m_handle) {
        return;
    }

    HIGHS_SYM_LOAD(Highs_create);
    HIGHS_SYM_LOAD(Highs_create);
    HIGHS_SYM_LOAD(Highs_clearSolver);
    HIGHS_SYM_LOAD(Highs_addCol);
    HIGHS_SYM_LOAD(Highs_addRow);
    HIGHS_SYM_LOAD(Highs_deleteColsByRange);
    HIGHS_SYM_LOAD(Highs_deleteRowsByRange);
    HIGHS_SYM_LOAD(Highs_changeColBounds);
    HIGHS_SYM_LOAD(Highs_changeColCost);
    HIGHS_SYM_LOAD(Highs_changeColIntegrality);
    HIGHS_SYM_LOAD(Highs_changeRowBounds);
    HIGHS_SYM_LOAD(Highs_changeCoeff);
    HIGHS_SYM_LOAD(Highs_changeObjectiveSense);
    HIGHS_SYM_LOAD(Highs_changeObjectiveOffset);
    HIGHS_SYM_LOAD(Highs_getObjectiveValue);
    HIGHS_SYM_LOAD(Highs_getNumCol);
    HIGHS_SYM_LOAD(Highs_getNumRow);
    HIGHS_SYM_LOAD(Highs_getNumRows);
    HIGHS_SYM_LOAD(Highs_getInfinity);
    HIGHS_SYM_LOAD(Highs_getRunTime);
    HIGHS_SYM_LOAD(Highs_getModelStatus);
    HIGHS_SYM_LOAD(Highs_run);
    HIGHS_SYM_LOAD(Highs_getSolution);
    HIGHS_SYM_LOAD(Highs_getPrimalRay);
    HIGHS_SYM_LOAD(Highs_getDualRay);
    HIGHS_SYM_LOAD(Highs_setBoolOptionValue);
    HIGHS_SYM_LOAD(Highs_setDoubleOptionValue);
    HIGHS_SYM_LOAD(Highs_setOptionValue);
    HIGHS_SYM_LOAD(Highs_getBoolOptionValue);
    HIGHS_SYM_LOAD(Highs_writeModel);
    HIGHS_SYM_LOAD(Highs_version);
    HIGHS_SYM_LOAD(Highs_getDoubleInfoValue);
    HIGHS_SYM_LOAD(Highs_getIntInfoValue);
    HIGHS_SYM_LOAD(Highs_setIntOptionValue);
    HIGHS_SYM_LOAD(Highs_destroy);
    HIGHS_SYM_LOAD(Highs_getBasis);
    HIGHS_SYM_LOAD(Highs_setBasis);
    HIGHS_SYM_LOAD(Highs_readModel);
    Highs_setCallback = reinterpret_cast<Highs_setCallback_t>(dlsym(m_handle, "Highs_setCallback"));
    Highs_startCallback = reinterpret_cast<Highs_startCallback_t>(dlsym(m_handle, "Highs_startCallback"));
}

void idol::Optimizers::HiGHS::interruption_callback(int, const char*,
        const HighsCallbackDataOut*, HighsCallbackDataIn* t_input, void* t_user) {
    t_input->user_interrupt = static_cast<HiGHS*>(t_user)->is_terminated() ? 1 : 0;
}

void idol::Optimizers::HiGHS::terminate() {
    auto& lib = get_dynamic_lib();
    if (!lib.Highs_setCallback || !lib.Highs_startCallback)
        throw Exception("This HiGHS library does not support interruption callbacks.");
    OptimizerWithLazyUpdates<int, int, int, int>::terminate();
}

idol::Optimizers::HiGHS::DynamicLib::~DynamicLib() {
    // The library is not unloaded: this object is only destroyed at exit. HiGHS runs a global pool of worker threads,
    // which would execute unmapped code once the library is unloaded. They cannot be stopped here either: libhighs is
    // loaded after this object is created, so its own static objects, the scheduler among them, are destroyed first.
}

idol::Optimizers::HiGHS::DynamicLib& idol::Optimizers::HiGHS::get_dynamic_lib(bool t_throw_on_fail) {
    if (!m_dynamic_lib) {
        m_dynamic_lib = std::make_unique<DynamicLib>();
    }
    if (t_throw_on_fail && !m_dynamic_lib->is_available()) {
        throw Exception("HiGHS library is not available");
    }
    return *m_dynamic_lib;
}

void idol::Optimizers::HiGHS::hook_build() {

    auto& lib = get_dynamic_lib();

    lib.Highs_changeObjectiveSense(m_model, 1);
    update_objective_constant();
    set_objective_as_updated();
    set_rhs_as_updated();

    if (lib.Highs_getNumCol(m_model) == 0) {
        lib.Highs_addCol(m_model, 0., 0., 0, 0, nullptr, nullptr);
    }

}

void idol::Optimizers::HiGHS::hook_write(const std::string &t_name) {
    auto& lib = get_dynamic_lib();
    lib.Highs_writeModel(m_model, t_name.c_str());
}

void idol::Optimizers::HiGHS::set_var_type(int t_index, int t_type) {

    auto& lib = get_dynamic_lib();

    if (m_continuous_relaxation || t_type == Continuous) {
        lib.Highs_changeColIntegrality(m_model, t_index, 0);
    } else if (t_type == Integer || t_type == Binary) {
        lib.Highs_changeColIntegrality(m_model, t_index, 1);
    } else {
        throw std::runtime_error("Unknown variable type.");
    }

}

void idol::Optimizers::HiGHS::set_var_attr(int t_index, int t_type, double t_lb, double t_ub, double t_obj) {

    auto& lib = get_dynamic_lib();
    const bool has_lb = !is_neg_inf(t_lb);
    const bool has_ub = !is_pos_inf(t_ub);

    // Set obj
    lib.Highs_changeColCost(m_model, t_index, t_obj);

    set_var_type(t_index, t_type);

    // Set bounds
    if (has_lb && has_ub) {
        lib.Highs_changeColBounds(m_model, t_index, t_lb, t_ub);
    } else if (has_lb) {
        lib.Highs_changeColBounds(m_model, t_index, t_lb, lib.Highs_getInfinity(m_model));
    } else if (has_ub) {
        lib.Highs_changeColBounds(m_model, t_index,-lib.Highs_getInfinity(m_model), t_ub);
    } else {
        lib.Highs_changeColBounds(m_model, t_index,-lib.Highs_getInfinity(m_model), lib.Highs_getInfinity(m_model));
    }

}

int idol::Optimizers::HiGHS::hook_add(const Var &t_var, bool t_add_column) {

    auto& lib = get_dynamic_lib();
    const int index = (int) lib.Highs_getNumCol(m_model);

    double lb = parent().get_var_lb(t_var);
    double ub = parent().get_var_ub(t_var);
    double obj = parent().get_var_obj(t_var);
    const auto& column = parent().get_var_column(t_var);
    const auto type = parent().get_var_type(t_var);

    const double infinity = lib.Highs_getInfinity(m_model);
    lb = is_neg_inf(lb) ? -infinity : lb;
    ub = is_pos_inf(ub) ? infinity : ub;

    if (t_add_column) {

        const auto& column_linear = column;

        unsigned int n_coefficients = column_linear.size();
        auto* ctr_indices = new int[n_coefficients];
        auto* ctr_coefficients = new double[n_coefficients];

        unsigned int i = 0;
        for (const auto& [ctr, constant] : column_linear) {
            if (!has_lazy(ctr)) { // if the constraint has no lazy, it will be created right after
                continue;
            }
            ctr_indices[i] = lazy(ctr).impl();
            ctr_coefficients[i] = constant;
            ++i;
        }
        n_coefficients = i;

        lib.Highs_addCol(m_model,
                        obj,
                       lb,
                       ub,
                       (int) n_coefficients,
                       ctr_indices,
                       ctr_coefficients);

        delete[] ctr_indices;
        delete[] ctr_coefficients;

    } else {
        lib.Highs_addCol(m_model,
                        obj,
                       lb,
                       ub,
                       0,
                       nullptr,
                       nullptr);
    }

    set_var_type(index, type);

    return index;
}

void idol::Optimizers::HiGHS::set_ctr_attr(int t_index, int t_type, double t_rhs) {

    auto& lib = get_dynamic_lib();

    switch (t_type) {
        case LessOrEqual:
            lib.Highs_changeRowBounds(m_model, t_index, -lib.Highs_getInfinity(m_model), t_rhs);
            break;
        case GreaterOrEqual:
            lib.Highs_changeRowBounds(m_model, t_index, t_rhs, lib.Highs_getInfinity(m_model));
            break;
        case Equal:
        lib.Highs_changeRowBounds(m_model, t_index, t_rhs, t_rhs);
            break;
        default:
            throw std::runtime_error("Unknown constraint type.");
    }

}

int idol::Optimizers::HiGHS::hook_add(const Ctr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const int index = (int) lib.Highs_getNumRow(m_model);

    const auto& row = parent().get_ctr_row(t_ctr);
    const double rhs = parent().get_ctr_rhs(t_ctr);
    const auto type = parent().get_ctr_type(t_ctr);

    unsigned int n_coefficients = row.size();
    auto* var_indices = new int[n_coefficients];
    auto* var_coefficients = new double[n_coefficients];

    unsigned int i = 0;
    for (const auto& [var, constant] : row) {
        if (!has_lazy(var)) { // if the variable has no lazy, it will be created right after, with its column
            continue;
        }
        var_indices[i] = lazy(var).impl();
        var_coefficients[i] = constant;
        ++i;
    }
    n_coefficients = i;

    switch (type) {
        case LessOrEqual:
            lib.Highs_addRow(m_model,
                            -lib.Highs_getInfinity(m_model),
                           rhs,
                           (int) n_coefficients,
                           var_indices,
                           var_coefficients);
            break;
        case GreaterOrEqual:
            lib.Highs_addRow(m_model,
                            rhs,
                           lib.Highs_getInfinity(m_model),
                           (int) n_coefficients,
                           var_indices,
                           var_coefficients);
            break;
        case Equal:
            lib.Highs_addRow(m_model,
                            rhs,
                           rhs,
                           (int) n_coefficients,
                           var_indices,
                           var_coefficients);
            break;
        default:
            throw std::runtime_error("Unknown constraint type.");
    }

    delete[] var_indices;
    delete[] var_coefficients;

    return index;
}

void idol::Optimizers::HiGHS::hook_update_matrix(const Ctr &t_ctr, const Var &t_var, double t_constant) {
    auto& lib = get_dynamic_lib();
    const auto& coeff = parent().get_mat_coeff(t_ctr, t_var);
    lib.Highs_changeCoeff(m_model, lazy(t_ctr).impl(), lazy(t_var).impl(), coeff);
}

void idol::Optimizers::HiGHS::hook_update() {

}

void idol::Optimizers::HiGHS::hook_update(const Var &t_var) {

    const auto& model = parent();
    auto& impl = lazy(t_var).impl();
    const double lb = model.get_var_lb(t_var);
    const double ub = model.get_var_ub(t_var);
    const int type = model.get_var_type(t_var);
    const double obj = model.get_var_obj(t_var);

    set_var_attr(impl, type, lb, ub, obj);

}

void idol::Optimizers::HiGHS::hook_update(const Ctr &t_ctr) {

    const auto& model = parent();
    auto& impl = lazy(t_ctr).impl();
    const auto& rhs = model.get_ctr_rhs(t_ctr);
    const auto type = model.get_ctr_type(t_ctr);

    set_ctr_attr(impl, type, rhs);
}

void idol::Optimizers::HiGHS::hook_update_objective() {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    for (const auto& var : model.vars()) {
        const auto& obj = model.get_var_obj(var);
        lib.Highs_changeColCost(m_model, lazy(var).impl(), obj);
    }

    update_objective_constant();

}

void idol::Optimizers::HiGHS::hook_update_rhs() {
    throw Exception("Not implemented.");
}

void idol::Optimizers::HiGHS::hook_remove(const Var &t_var) {

    auto& lib = get_dynamic_lib();
    const int index = lazy(t_var).impl();

    lib.Highs_deleteColsByRange(m_model, index, index);

    for (auto& lazy_var : lazy_vars()) {
        if (lazy_var.has_impl() && lazy_var.impl() > index) {
            lazy_var.impl() -= 1;
        }
    }

}

void idol::Optimizers::HiGHS::hook_remove(const Ctr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const int index = lazy(t_ctr).impl();

    lib.Highs_deleteRowsByRange(m_model, index, index);

    for (auto& lazy_ctr : lazy_ctrs()) {
        if (lazy_ctr.has_impl() && lazy_ctr.impl() > index) {
            lazy_ctr.impl() -= 1;
        }
    }

}

void idol::Optimizers::HiGHS::hook_optimize() {

    auto& lib = get_dynamic_lib();

    delete[] m_extreme_ray;
    m_extreme_ray = nullptr;

    delete[] m_farkas_certificate;
    m_farkas_certificate = nullptr;

    delete[] m_col_dual;
    m_col_dual = nullptr;
    delete[] m_col_value;
    m_col_value = nullptr;
    delete[] m_row_value;
    m_row_value = nullptr;
    delete[] m_row_dual;
    m_row_dual = nullptr;

    auto result = lib.Highs_run(m_model);

    analyze_status(result);

    if (m_solution_status == Unknown && m_solution_reason == Numerical && !is_terminated()) {
        lib.Highs_clearSolver(m_model);
        result = lib.Highs_run(m_model);
        analyze_status(result);
    }

    if (get_param_infeasible_or_unbounded_info() && m_solution_status == Unbounded) {

        HighsInt has_primal_ray;
        m_extreme_ray = new double[lib.Highs_getNumCol(m_model)];
        lib.Highs_getPrimalRay(m_model, &has_primal_ray, m_extreme_ray);

        if (!has_primal_ray) {
            run_without_presolve();
            lib.Highs_getPrimalRay(m_model, &has_primal_ray, m_extreme_ray);
            if (!has_primal_ray) {
                throw Exception("Cannot save primal ray.");
            }
        }

    }

    if (get_param_infeasible_or_unbounded_info() && m_solution_status == Infeasible && get_remaining_time() > 0) {

        HighsInt has_dual_ray;
        m_farkas_certificate = new double[lib.Highs_getNumRow(m_model)];
        lib.Highs_getDualRay(m_model, &has_dual_ray, m_farkas_certificate);

        if (!has_dual_ray) {
            run_without_presolve();
            lib.Highs_getDualRay(m_model, &has_dual_ray, m_farkas_certificate);
            if (!has_dual_ray) {
                throw Exception("Cannot save Farkas certificate.");
            }
        }

    }

}

void idol::Optimizers::HiGHS::analyze_status(HighsInt t_status) {

    if (t_status < 0) {
        m_solution_status = Unknown;
        m_solution_reason = Numerical;
        return;
    }

    auto& lib = get_dynamic_lib();
    const auto status = (HighsModelStatus) lib.Highs_getModelStatus(m_model);
    HighsInt primal_solution_status = kHighsSolutionStatusNone;
    lib.Highs_getIntInfoValue(m_model, "primal_solution_status", &primal_solution_status);
    const auto limited_status = [&](SolutionReason t_reason) {
        m_solution_status = primal_solution_status == kHighsSolutionStatusFeasible ? Feasible : Unknown;
        m_solution_reason = t_reason;
    };

    switch (status) {
        case HighsModelStatus::kNotset:
            m_solution_status = Loaded;
            m_solution_reason = NotSpecified;
            break;
        case HighsModelStatus::kSolveError:
        case HighsModelStatus::kPostsolveError:
        case HighsModelStatus::kLoadError:
        case HighsModelStatus::kModelError:
        case HighsModelStatus::kPresolveError:
        case HighsModelStatus::kUnknown:
            m_solution_status = Unknown;
            m_solution_reason = Numerical;
            break;
        case HighsModelStatus::kModelEmpty:
        case HighsModelStatus::kOptimal:
            m_solution_status = Optimal;
            m_solution_reason = Proved;
            break;
        case HighsModelStatus::kInfeasible:
            m_solution_status = Infeasible;
            m_solution_reason = Proved;
            break;
        case HighsModelStatus::kUnboundedOrInfeasible:
            m_solution_status = InfOrUnbnd;
            m_solution_reason = Proved;
            break;
        case HighsModelStatus::kUnbounded:
            m_solution_status = Unbounded;
            m_solution_reason = Proved;
            break;
        case HighsModelStatus::kTimeLimit:
            limited_status(TimeLimit);
            break;
        case HighsModelStatus::kObjectiveBound:
        case HighsModelStatus::kObjectiveTarget:
            limited_status(ObjLimit);
            break;
        case HighsModelStatus::kIterationLimit:
            limited_status(IterLimit);
            break;
        case HighsModelStatus::kSolutionLimit:
            limited_status(SolutionLimit);
            break;
        case HighsModelStatus::kInterrupt:
        case HighsModelStatus::kHighsInterrupt:
            limited_status(Interrupted);
            break;
        case HighsModelStatus::kMemoryLimit:
            limited_status(MemoryLimit);
            break;
        default:
            throw Exception("Unhandled status: " + std::to_string((int) status));
    }

    if (m_solution_status == Feasible || m_solution_status == Optimal) {
        const unsigned int n_cols = lib.Highs_getNumCol(m_model);
        const unsigned int n_rows = lib.Highs_getNumRows(m_model);
        delete[] m_col_dual; m_col_dual = new double[n_cols];
        delete[] m_col_value; m_col_value = new double[n_cols];
        delete[] m_row_value; m_row_value = new double[n_rows];
        delete[] m_row_dual; m_row_dual = new double[n_rows];
        auto result = lib.Highs_getSolution(m_model, m_col_value, m_col_dual, m_row_value, m_row_dual);
    }

}

void idol::Optimizers::HiGHS::run_without_presolve() {

    auto& lib = get_dynamic_lib();

    HighsInt old_presolve_setting;
    lib.Highs_getBoolOptionValue(m_model, "presolve", &old_presolve_setting);
    if (old_presolve_setting == 0) {
        return;
    }
    lib.Highs_setBoolOptionValue(m_model, "presolve", 0);
    auto result = lib.Highs_run(m_model);
    lib.Highs_setBoolOptionValue(m_model, "presolve", old_presolve_setting);

    if (result != 0) {
        m_solution_status = Unknown;
        m_solution_reason = Numerical;
    }
}

void idol::Optimizers::HiGHS::set_tol_mip_relative_gap(double t_relative_gap_tolerance) {
    OptimizerWithLazyUpdates::set_tol_mip_relative_gap(t_relative_gap_tolerance);
    auto& lib = get_dynamic_lib();
    lib.Highs_setDoubleOptionValue(m_model, "mip_rel_gap", t_relative_gap_tolerance);
}

void idol::Optimizers::HiGHS::set_tol_mip_absolute_gap(double t_absolute_gap_tolerance) {
    OptimizerWithLazyUpdates::set_tol_mip_absolute_gap(t_absolute_gap_tolerance);
    auto& lib = get_dynamic_lib();
    lib.Highs_setDoubleOptionValue(m_model, "mip_abs_gap", t_absolute_gap_tolerance);
}

void idol::Optimizers::HiGHS::set_tol_integer(double t_tol_integer) {
    OptimizerWithLazyUpdates::set_tol_integer(t_tol_integer);
    auto& lib = get_dynamic_lib();
    lib.Highs_setDoubleOptionValue(m_model, "mip_feasibility_tolerance", t_tol_integer);
}

void idol::Optimizers::HiGHS::set_param_time_limit(double t_time_limit) {
    auto& lib = get_dynamic_lib();
    lib.Highs_setDoubleOptionValue(m_model, "time_limit", lib.Highs_getRunTime(m_model) + t_time_limit);
    OptimizerWithLazyUpdates::set_param_time_limit(t_time_limit);
}

void idol::Optimizers::HiGHS::set_param_best_obj_stop(double t_best_obj_stop) {
    auto& lib = get_dynamic_lib();
    lib.Highs_setDoubleOptionValue(m_model, "objective_target", t_best_obj_stop);
    OptimizerWithLazyUpdates::set_param_best_obj_stop(t_best_obj_stop);
}

void idol::Optimizers::HiGHS::set_param_best_bound_stop(double t_best_bound_stop) {
    auto& lib = get_dynamic_lib();
    lib.Highs_setDoubleOptionValue(m_model, "objective_bound", t_best_bound_stop);
    OptimizerWithLazyUpdates::set_param_best_bound_stop(t_best_bound_stop);
}

void idol::Optimizers::HiGHS::set_param_presolve(bool t_value) {
    auto& lib = get_dynamic_lib();
    lib.Highs_setOptionValue(m_model, "presolve", t_value ? "on" : "off");
    OptimizerWithLazyUpdates::set_param_presolve(t_value);
}

void idol::Optimizers::HiGHS::set_param_threads(unsigned int t_value) {
    OptimizerWithLazyUpdates<int, int, int, int>::set_param_threads(t_value);
    auto& lib = get_dynamic_lib();
    lib.Highs_setIntOptionValue(m_model, "threads", t_value);
}

idol::SolutionStatus idol::Optimizers::HiGHS::get_status() const {
    return m_solution_status;
}

idol::SolutionReason idol::Optimizers::HiGHS::get_reason() const {
    return m_solution_reason;
}

double idol::Optimizers::HiGHS::get_best_obj() const {

    if (m_solution_status == Unbounded) {
        return -Inf;
    }

    if (m_solution_status == Infeasible || m_solution_status == InfOrUnbnd ||
        m_solution_status == Unknown || m_solution_status == Loaded) {
        return +Inf;
    }

    auto& lib = get_dynamic_lib();

    return lib.Highs_getObjectiveValue(m_model);
}

double idol::Optimizers::HiGHS::get_best_bound() const {
    if (m_solution_status == Optimal) {
        return get_best_obj();
    }
    if (m_solution_status == Infeasible) {
        return Inf;
    }
    if (m_solution_status == Unbounded) {
        return -Inf;
    }
    if (m_solution_status == Loaded || m_solution_status == InfOrUnbnd) {
        return -Inf;
    }
    const bool is_mip = !m_continuous_relaxation && std::any_of(parent().vars().begin(), parent().vars().end(),
        [this](const auto& var) { return parent().get_var_type(var) != Continuous; });
    if (!is_mip) {
        return -Inf;
    }
    auto& lib = get_dynamic_lib();
    double result;
    lib.Highs_getDoubleInfoValue(m_model, "mip_dual_bound", &result);
    return result;
}

double idol::Optimizers::HiGHS::get_var_primal(const Var &t_var) const {

    if (!m_col_value) {
        throw Exception("Primal solution not available.");
    }
    return m_col_value[lazy(t_var).impl()];
}

double idol::Optimizers::HiGHS::get_var_ray(const Var &t_var) const {

    if (!m_extreme_ray) {
        throw Exception("Extreme ray is not available.");
    }

    return m_extreme_ray[lazy(t_var).impl()];
}

double idol::Optimizers::HiGHS::get_ctr_dual(const Ctr &t_ctr) const {
    if (!m_row_dual) {
        throw Exception("Primal solution not available.");
    }
    return m_row_dual[lazy(t_ctr).impl()];
}

double idol::Optimizers::HiGHS::get_ctr_farkas(const Ctr &t_ctr) const {

    if (!m_farkas_certificate) {
        throw Exception("Farkas certificate not available.");
    }

    return m_farkas_certificate[lazy(t_ctr).impl()];
}

double idol::Optimizers::HiGHS::get_relative_gap() const {
    return relative_gap(get_best_bound(), get_best_obj());
}

double idol::Optimizers::HiGHS::get_absolute_gap() const {
    return absolute_gap(get_best_bound(), get_best_obj());
}

unsigned int idol::Optimizers::HiGHS::get_n_solutions() const {
    const auto status = get_status();
    return status == Optimal || status == Feasible;
}

unsigned int idol::Optimizers::HiGHS::get_solution_index() const {
    return 0;
}

void idol::Optimizers::HiGHS::set_solution_index(unsigned int t_index) {
    if (t_index != 0) {
        throw Exception("Solution index out of bounds");
    }
}

void idol::Optimizers::HiGHS::set_tol_feasibility(double t_tol_feasibility) {
    OptimizerWithLazyUpdates::set_tol_feasibility(t_tol_feasibility);
    auto& lib = get_dynamic_lib();
    lib.Highs_setDoubleOptionValue(m_model, "primal_feasibility_tolerance", t_tol_feasibility);
}

void idol::Optimizers::HiGHS::set_tol_optimality(double t_tol_optimality) {
    OptimizerWithLazyUpdates::set_tol_optimality(t_tol_optimality);
    auto& lib = get_dynamic_lib();
    lib.Highs_setDoubleOptionValue(m_model, "optimality_tolerance", t_tol_optimality);
}

void idol::Optimizers::HiGHS::set_param_logs(bool t_value) {
    auto& lib = get_dynamic_lib();
    lib.Highs_setBoolOptionValue(m_model, "output_flag", t_value);
    OptimizerWithLazyUpdates::set_param_logs(t_value);
}

bool idol::Optimizers::HiGHS::is_available() {
    auto& lib = get_dynamic_lib(false);
    return lib.is_available();
}

std::string idol::Optimizers::HiGHS::get_version() {
    auto& lib = get_dynamic_lib();
    return lib.Highs_version();
}

idol::Model idol::Optimizers::HiGHS::read_from_file(Env& t_env, const std::string& t_filename) {

    const auto& lib = get_dynamic_lib();
    void* model = lib.Highs_create();
    //lib.Highs_setBoolOptionValue(model, "output_flag", false);
    lib.Highs_readModel(model, t_filename.c_str());

    const auto n_vars = lib.Highs_getNumCol(model);
    const auto n_ctrs = lib.Highs_getNumRow(model);

    std::cout << n_vars << " " << n_ctrs << std::endl;

    lib.Highs_destroy(model);

    throw Exception("Not implemented.");
}

idol::Optimizers::HiGHS::~HiGHS() {
    delete[] m_farkas_certificate;
    delete[] m_extreme_ray;
    delete[] m_col_dual;
    delete[] m_col_value;
    delete[] m_row_value;
    delete[] m_row_dual;
    auto& lib = get_dynamic_lib();
    lib.Highs_destroy(m_model);
}

void idol::Optimizers::HiGHS::update_objective_constant() {
    auto& lib = get_dynamic_lib();
    const double constant = parent().get_obj_expr().affine().constant();
    lib.Highs_changeObjectiveOffset(m_model, constant);
}

double idol::Optimizers::HiGHS::get_var_reduced_cost(const idol::Var &t_var) const {
    auto& lib = get_dynamic_lib();
    const unsigned int n_cols = lib.Highs_getNumCol(m_model);
    const unsigned int n_rows = lib.Highs_getNumRows(m_model);
    std::vector<double> col_value(n_cols), col_dual(n_cols), row_value(n_rows), row_dual(n_rows);
    lib.Highs_getSolution(m_model, col_value.data(), col_dual.data(), row_value.data(), row_dual.data());
    return col_dual[lazy(t_var).impl()];
}

int idol::Optimizers::HiGHS::hook_add(const idol::QCtr &t_ctr) {
    throw Exception("Quadratic expressions are not implemented.");
}

void idol::Optimizers::HiGHS::hook_remove(const idol::QCtr &t_ctr) {
    throw Exception("Quadratic expressions are not implemented.");
}

int idol::Optimizers::HiGHS::hook_add(const idol::SOSCtr &t_ctr) {
    throw Exception("SOS constraints are not supported by HiGHS.");
}

void idol::Optimizers::HiGHS::hook_remove(const idol::SOSCtr &t_ctr) {
    throw Exception("SOS constraints are not supported by HiGHS.");
}

bool idol::Optimizers::HiGHS::has_basis() const {

    const bool is_mip = !m_continuous_relaxation && std::any_of(parent().vars().begin(), parent().vars().end(),
        [this](const auto& var) { return parent().get_var_type(var) != Continuous; });
    if (is_mip || parent().qctrs().size() > 0) {
        return false;
    }

    HighsInt validity = kHighsBasisValidityInvalid;
    if (get_dynamic_lib().Highs_getIntInfoValue(m_model, "basis_validity", &validity) != kHighsStatusOk) {
        return false;
    }
    return validity == kHighsBasisValidityValid;
}

idol::Basis idol::Optimizers::HiGHS::get_basis() const {

    if (!has_basis()) {
        throw Exception("No basis is available.");
    }

    auto& lib = get_dynamic_lib();
    std::vector<HighsInt> col_status(std::max<HighsInt>(1, lib.Highs_getNumCol(m_model)));
    std::vector<HighsInt> row_status(std::max<HighsInt>(1, lib.Highs_getNumRow(m_model)));
    lib.Highs_getBasis(m_model, col_status.data(), row_status.data());

    Basis result;
    for (const auto& var : parent().vars()) {
        switch (col_status[lazy(var).impl()]) {
            case kHighsBasisStatusBasic: result.variables.emplace(var, BasisStatus::Basic); break;
            case kHighsBasisStatusUpper: result.variables.emplace(var, BasisStatus::AtUpper); break;
            case kHighsBasisStatusZero: result.variables.emplace(var, BasisStatus::Free); break;
            default: result.variables.emplace(var, BasisStatus::AtLower);
        }
    }
    for (const auto& ctr : parent().ctrs()) {
        const bool is_basic = row_status[lazy(ctr).impl()] == kHighsBasisStatusBasic;
        result.constraints.emplace(ctr, is_basic ? BasisStatus::Basic : Basis::tight_status(parent().get_ctr_type(ctr)));
    }
    return result;
}

void idol::Optimizers::HiGHS::set_basis(const Basis& t_basis) {

    auto& lib = get_dynamic_lib();
    std::vector<HighsInt> col_status(std::max<HighsInt>(1, lib.Highs_getNumCol(m_model)), kHighsBasisStatusLower);
    std::vector<HighsInt> row_status(std::max<HighsInt>(1, lib.Highs_getNumRow(m_model)), kHighsBasisStatusBasic);

    for (const auto& var : parent().vars()) {
        switch (t_basis.status(var, parent().get_var_lb(var), parent().get_var_ub(var))) {
            case BasisStatus::Basic: col_status[lazy(var).impl()] = kHighsBasisStatusBasic; break;
            case BasisStatus::AtLower: col_status[lazy(var).impl()] = kHighsBasisStatusLower; break;
            case BasisStatus::AtUpper: col_status[lazy(var).impl()] = kHighsBasisStatusUpper; break;
            case BasisStatus::Free: col_status[lazy(var).impl()] = kHighsBasisStatusZero; break;
        }
    }
    for (const auto& ctr : parent().ctrs()) {
        if (t_basis.is_basic(ctr)) { continue; }
        // HiGHS gives the status of the row activity, whose bound is the right-hand side.
        row_status[lazy(ctr).impl()] = parent().get_ctr_type(ctr) == LessOrEqual ? kHighsBasisStatusUpper : kHighsBasisStatusLower;
    }

    // HiGHS rejects an invalid basis and keeps its own: the basis is only a warm start.
    lib.Highs_setBasis(m_model, col_status.data(), row_status.data());
}
