//
// Created by henri on 31/01/23.
//

#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/general/utils/SilentMode.h"

#include <dlfcn.h>
#include <filesystem>
#include <regex>

#define GUROBI_CATCH(model, cmd)                                \
{                                                           \
    int err = (lib.cmd);                                          \
    if (err) {                                                         \
        throw Exception("Gurobi exception [" + std::to_string(err) +  \
        "] " + lib.GRBgeterrormsg(lib.GRBgetenv(model)));                   \
    }  \
}

#define GUROBI_SYM_LOAD(name) {   \
name = (idol_##name##_t) dlsym(m_handle, #name);          \
const char* err = dlerror();                             \
if (err)                                                 \
throw std::runtime_error(std::string("Missing Gurobi symbol ") + #name + ": " + err); \
}

std::unique_ptr<idol::Optimizers::Gurobi::DynamicLib> idol::Optimizers::Gurobi::m_dynamic_lib;

std::string idol::Optimizers::Gurobi::DynamicLib::find_library() {

    namespace fs = std::filesystem;

    // 1. Environment variable override
    if (const char* env = std::getenv("IDOL_GUROBI_PATH")) {
        std::string path(env);
        if (std::filesystem::exists(path)) {
            return path;
        }
        std::cerr << "WARNING: IDOL_GUROBI_PATH is set, but the file does not exists: " << path << std::endl;
    }

    // Use GUROBI_HOME
    std::vector<fs::path> candidates;
    if (const char* env = std::getenv("GUROBI_HOME")) {

        const std::filesystem::path home(env);
        std::vector<std::filesystem::path> subdirs = { home / "lib", home / "lib64",home };

        for (const auto& lib_dir : subdirs) {
            if (!fs::exists(lib_dir) || !fs::is_directory(lib_dir)) {
                continue;
            }

#if defined(_WIN32)
            std::regex pattern(R"(gurobi\d+\.(dll|lib))", std::regex::icase);
#elif defined(__APPLE__)
            std::regex pattern(R"(libgurobi\d+\.(dylib|a))", std::regex::icase);
#else
            std::regex pattern(R"(libgurobi\d+\.(so|a))", std::regex::icase);
#endif

            for (const auto& entry : fs::directory_iterator(lib_dir)) {
                if (!entry.is_regular_file()) {
                    continue;
                }

                const auto name = entry.path().filename().string();
                if (std::regex_match(name, pattern)) {
                    candidates.push_back(entry.path());
                }
            }

        }
    }

    if (candidates.empty()) {
        return "";
    }

    // Pick the highest version by parsing the number
    const auto result = *std::max_element(candidates.begin(), candidates.end(),
     [](const fs::path& a, const fs::path& b) {
         std::regex re(R"(\d+)");
         std::smatch ma, mb;

         // Store filenames in local variables
         std::string sa = a.filename().string();
         std::string sb = b.filename().string();

         std::regex_search(sa, ma, re);
         std::regex_search(sb, mb, re);

         int va = std::stoi(ma.str());
         int vb = std::stoi(mb.str());
         return va < vb;
     });

    return result;

}

idol::Optimizers::Gurobi::DynamicLib::DynamicLib() {

    const auto gurobi_path = find_library();

    if (gurobi_path.empty()) {
        return;
    }

    m_handle = dlopen(gurobi_path.c_str(), RTLD_LAZY);

    if (!m_handle) {
        return;
    }

    GUROBI_SYM_LOAD(GRBversion);

    int major, minor, tech;
    GRBversion(&major, &minor, &tech);

    if (major >= 12) {
        GUROBI_SYM_LOAD(GRBloadenvinternal);
    } else {
        GUROBI_SYM_LOAD(GRBloadenv);
    }
    GUROBI_SYM_LOAD(GRBgetintattr);
    GUROBI_SYM_LOAD(GRBgetintattrarray);
    GUROBI_SYM_LOAD(GRBsetintattrarray);
    GUROBI_SYM_LOAD(GRBcomputeIIS);
    GUROBI_SYM_LOAD(GRBgeterrormsg);
    GUROBI_SYM_LOAD(GRBfreeenv);
    GUROBI_SYM_LOAD(GRBgetenv);
    GUROBI_SYM_LOAD(GRBnewmodel);
    GUROBI_SYM_LOAD(GRBfreemodel);
    GUROBI_SYM_LOAD(GRBaddvar);
    GUROBI_SYM_LOAD(GRBaddconstr);
    GUROBI_SYM_LOAD(GRBaddqconstr);
    GUROBI_SYM_LOAD(GRBsetdblattrelement);
    GUROBI_SYM_LOAD(GRBsetcharattrelement);
    GUROBI_SYM_LOAD(GRBsetobjective);
    GUROBI_SYM_LOAD(GRBdelvars);
    GUROBI_SYM_LOAD(GRBdelconstrs);
    GUROBI_SYM_LOAD(GRBdelsos);
    GUROBI_SYM_LOAD(GRBoptimize);
    GUROBI_SYM_LOAD(GRBwrite);
    GUROBI_SYM_LOAD(GRBsetintattr);
    GUROBI_SYM_LOAD(GRBchgcoeffs);
    GUROBI_SYM_LOAD(GRBupdatemodel);
    GUROBI_SYM_LOAD(GRBsetintparam);
    GUROBI_SYM_LOAD(GRBsetdblparam);
    GUROBI_SYM_LOAD(GRBsetstrparam);
    GUROBI_SYM_LOAD(GRBsetcallbackfunc);
    GUROBI_SYM_LOAD(GRBgetintparam);
    GUROBI_SYM_LOAD(GRBgetdblparam);
    GUROBI_SYM_LOAD(GRBgetstrparam);
    GUROBI_SYM_LOAD(GRBgetdblattr);
    GUROBI_SYM_LOAD(GRBgetdblattrarray);
    GUROBI_SYM_LOAD(GRBgetdblattrelement);
    GUROBI_SYM_LOAD(GRBsetdblattr);
    GUROBI_SYM_LOAD(GRBdelqconstrs);
    GUROBI_SYM_LOAD(GRBaddsos);
    GUROBI_SYM_LOAD(GRBcbget);
    GUROBI_SYM_LOAD(GRBcbsolution);
    GUROBI_SYM_LOAD(GRBcbcut);
    GUROBI_SYM_LOAD(GRBcblazy);
    GUROBI_SYM_LOAD(GRBreadmodel);
    GUROBI_SYM_LOAD(GRBgetcharattrarray);
    GUROBI_SYM_LOAD(GRBgetstrattrarray);
    GUROBI_SYM_LOAD(GRBgetconstrs);
    GUROBI_SYM_LOAD(GRBterminate);

}

idol::Optimizers::Gurobi::DynamicLib::~DynamicLib() {
    if (m_handle) {
        dlclose(m_handle);
    }
}

idol::Optimizers::Gurobi::DynamicLib& idol::Optimizers::Gurobi::get_dynamic_lib(bool t_load_library) {
    if (!m_dynamic_lib) {
        m_dynamic_lib = std::make_unique<DynamicLib>();
    }
    if (t_load_library && !m_dynamic_lib->is_available()) {
        throw Exception("Gurobi library is not available");
    }
    return *m_dynamic_lib;
}

char idol::Optimizers::Gurobi::gurobi_var_type(int t_type) {

    if (m_continuous_relaxation) {
        return 'C';
    }

    switch (t_type) {
        case Continuous: return 'C';
        case Integer: return 'I';
        case Binary: return 'B';
        default:;
    }
    throw Exception("Unsupported variable type: " + std::to_string(t_type));
}

char idol::Optimizers::Gurobi::gurobi_ctr_type(int t_type) {
    switch (t_type) {
        case Equal: return '=';
        case LessOrEqual: return '<';
        case GreaterOrEqual: return '>';
        default:;
    }
    throw Exception("Unsupported constraint type: " + std::to_string(t_type));
}

std::pair<idol::SolutionStatus, idol::SolutionReason> idol::Optimizers::Gurobi::gurobi_status(int t_status) const {
    auto& lib = get_dynamic_lib();
    const auto status_with_incumbent = [&](SolutionReason t_reason) {
        int n_solutions = 0;
        GUROBI_CATCH(m_model, GRBgetintattr(m_model, "SolCount", &n_solutions));
        return std::make_pair(n_solutions > 0 ? Feasible : Unknown, t_reason);
    };
    switch (t_status) {
        case idol_GRB_LOADED: return { Loaded, NotSpecified };
        case idol_GRB_SUBOPTIMAL: return status_with_incumbent(Numerical);
        case idol_GRB_OPTIMAL: return { Optimal, Proved };
        case idol_GRB_INFEASIBLE: return { Infeasible, Proved };
        case idol_GRB_INF_OR_UNBD: return {InfOrUnbnd, Proved };
        case idol_GRB_UNBOUNDED: return { Unbounded, Proved };
        case idol_GRB_CUTOFF: return { Unknown, ObjLimit };
        case idol_GRB_USER_OBJ_LIMIT: return status_with_incumbent(ObjLimit);
        case idol_GRB_TIME_LIMIT: return status_with_incumbent(TimeLimit);
        case idol_GRB_ITERATION_LIMIT: return status_with_incumbent(IterLimit);
        case idol_GRB_NODE_LIMIT: return status_with_incumbent(NodeLimit);
        case idol_GRB_INTERRUPTED: return status_with_incumbent(Interrupted);
        case idol_GRB_NUMERIC: return status_with_incumbent(Numerical);
        case idol_GRB_SOLUTION_LIMIT: return status_with_incumbent(SolutionLimit);
        case idol_GRB_MEM_LIMIT: return status_with_incumbent(MemoryLimit);
        case idol_GRB_WORK_LIMIT: return status_with_incumbent(NotSpecified);
        case idol_GRB_INPROGRESS: return { Unknown, NotSpecified };
        default:;
    }
    throw Exception("Unsupported Gurobi status: " + std::to_string(t_status));
}

double idol::Optimizers::Gurobi::gurobi_numeric(double t_value) {
    if (is_pos_inf(t_value)) {
        return idol_GRB_INFINITY;
    }
    if (is_neg_inf(t_value)) {
        return -idol_GRB_INFINITY;
    }
    return t_value;
}

GRBenv* idol::Optimizers::Gurobi::get_new_env() {
    SilentMode silent_mode(true);
    GRBenv* result = NULL;
    auto& lib = get_dynamic_lib();
    int major, minor, tech, error;
    lib.GRBversion(&major, &minor, &tech);
    if (major >= 12) {
        error = lib.GRBloadenvinternal(&result, NULL, major, minor, tech);
    } else {
        error = lib.GRBloadenv(&result, NULL);
    }
    if (error || !result) {
        throw Exception("Could not create gurobi environment.");
    }
    return result;
}

idol::Optimizers::Gurobi::Gurobi(const Model &t_model, bool t_continuous_relaxation, GRBenv *t_env)
    : OptimizerWithLazyUpdates(t_model),
      m_continuous_relaxation(t_continuous_relaxation),
      m_env(t_env) {

    auto& lib = get_dynamic_lib();
    lib.GRBnewmodel(t_env, &m_model, "idol-model", 0, nullptr, nullptr, nullptr, nullptr, nullptr);

}

idol::Optimizers::Gurobi::Gurobi(const Model& t_model, bool t_continuous_relaxation) : Gurobi(t_model, t_continuous_relaxation, get_new_env()) {

}

idol::Optimizers::Gurobi::~Gurobi() {
    auto& lib = get_dynamic_lib();
    if (m_model) {
        lib.GRBfreemodel(m_model);
        m_model = nullptr;
    }
    lib.GRBfreeenv(m_env);
    m_env = nullptr;
}

void idol::Optimizers::Gurobi::hook_build() {

    const auto& model = parent();
    const auto& objective = model.get_obj_expr();

    if (!objective.has_quadratic()) {
        auto& lib = get_dynamic_lib();
        GUROBI_CATCH(m_model, GRBsetintattr(m_model, "ModelSense", 1))
        update_objective_constant();
        set_objective_as_updated();
    }

    set_rhs_as_updated();

}

int idol::Optimizers::Gurobi::hook_add(const Var& t_var, bool t_add_column) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto& column = model.get_var_column(t_var);
    const auto lb = model.get_var_lb(t_var);
    const auto ub = model.get_var_ub(t_var);
    const auto objective = model.get_var_obj(t_var);
    const auto type = gurobi_var_type(model.get_var_type(t_var));
    const auto& name = t_var.name();

    std::vector<int> indices;
    std::vector<double> values;

    if (t_add_column) {

        indices.reserve(column.size());
        values.reserve(column.size());

        for (const auto& [ctr, constant] : column) {

            if (!has_lazy(ctr)) { // if the constraint has no lazy, it will be created right after
                continue;
            }

            auto& impl = lazy(ctr).impl();
            indices.push_back(impl);
            values.push_back(gurobi_numeric(constant));

        }

    }

    const unsigned int index = model.get_var_index(t_var);

    GUROBI_CATCH(
        m_model,
        GRBaddvar(m_model,
            (int) indices.size(),
            indices.data(),
            values.data(),
            objective,
            lb,
            ub,
            type,
            name.c_str()
            )
    )

    return index;
}

int idol::Optimizers::Gurobi::hook_add(const Ctr& t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto& row = model.get_ctr_row(t_ctr);
    const auto type = gurobi_ctr_type(model.get_ctr_type(t_ctr));
    const auto rhs = model.get_ctr_rhs(t_ctr);
    const auto& name = t_ctr.name();

    std::vector<int> vars;
    std::vector<double> vals;
    vars.reserve(row.size());
    vals.reserve(row.size());

    for (const auto& [var, constant] : row) {
        if (!has_lazy(var)) { // if the variable has no lazy, it will be created right after, with its column
            continue;
        }
        vars.push_back(lazy(var).impl());
        vals.push_back(gurobi_numeric(constant));
    }

    const unsigned int index = model.get_ctr_index(t_ctr);

    GUROBI_CATCH(
        m_model,
        GRBaddconstr(
            m_model,
            (int) vars.size(),
            vars.data(),
            vals.data(),
            type,
            rhs,
            name.c_str()
        )
    )

    return index;
}

int idol::Optimizers::Gurobi::hook_add(const idol::QCtr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto& expr = model.get_qctr_expr(t_ctr);
    const auto type = gurobi_ctr_type(model.get_qctr_type(t_ctr));
    const auto& name = t_ctr.name();

    // Linear part
    const auto& linear_terms = expr.affine().linear();
    std::vector<int> linear_indices;
    std::vector<double> linear_values;
    linear_indices.reserve(linear_terms.size());
    linear_values.reserve(linear_terms.size());

    for (const auto& [var, coeff] : linear_terms) {
        linear_indices.push_back(lazy(var).impl());
        linear_values.push_back(gurobi_numeric(coeff));
    }

    /// Constant
    double linear_constant = gurobi_numeric(expr.affine().constant());

    // Quadratic part
    std::vector<int> quadratic_indices1, quadratic_indices2;
    std::vector<double> quadratic_values;
    quadratic_indices1.reserve(expr.size());
    quadratic_indices2.reserve(expr.size());
    quadratic_values.reserve(expr.size());

    for (const auto& [pair, coeff] : expr) {
        quadratic_indices1.push_back(lazy(pair.first).impl());
        quadratic_indices2.push_back(lazy(pair.second).impl());
        quadratic_values.push_back(gurobi_numeric(coeff));
    }

    const unsigned int index = model.get_qctr_index(t_ctr);

    GUROBI_CATCH(
        m_model,
        GRBaddqconstr(
            m_model,
            (int) linear_indices.size(),
            linear_indices.data(),
            linear_values.data(),
            (int) quadratic_indices1.size(),
            quadratic_indices1.data(),
            quadratic_indices2.data(),
            quadratic_values.data(),
            type,
            linear_constant,
            name.c_str()
        )
    )

    return index;
}

void idol::Optimizers::Gurobi::hook_update(const Var& t_var) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    int index = lazy(t_var).impl();
    const double lb = model.get_var_lb(t_var);
    const double ub = model.get_var_ub(t_var);
    const int type = model.get_var_type(t_var);
    const double obj = model.get_var_obj(t_var);

    GUROBI_CATCH(
        m_model,
        GRBsetdblattrelement(m_model, "LB", index, gurobi_numeric(lb))
    )

    GUROBI_CATCH(
        m_model,
        GRBsetdblattrelement(m_model, "UB", index, gurobi_numeric(ub))
    )

    GUROBI_CATCH(
        m_model,
        GRBsetcharattrelement(m_model, "VType", index, gurobi_var_type(type))
    )

    GUROBI_CATCH(
        m_model,
        GRBsetdblattrelement(m_model, "Obj", index, gurobi_numeric(obj))
    )

}

void idol::Optimizers::Gurobi::hook_update(const Ctr& t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    auto index = lazy(t_ctr).impl();

    const auto& rhs = model.get_ctr_rhs(t_ctr);
    const auto type = model.get_ctr_type(t_ctr);

    GUROBI_CATCH(
        m_model,
        GRBsetdblattrelement(m_model, "RHS", index, gurobi_numeric(rhs))
    )

    GUROBI_CATCH(
        m_model,
        GRBsetcharattrelement(m_model, "Sense", index, gurobi_ctr_type(type))
    )

}

void idol::Optimizers::Gurobi::hook_update_objective() {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto& objective = model.get_obj_expr();
    // Linear part
    const auto& linear_terms = objective.affine().linear();
    std::vector<int> linear_indices;
    std::vector<double> linear_values;
    linear_indices.reserve(linear_terms.size());
    linear_values.reserve(linear_terms.size());

    for (const auto& [var, coeff] : linear_terms) {
        linear_indices.push_back(lazy(var).impl());
        linear_values.push_back(gurobi_numeric(coeff));
    }

    // Constant
    double linear_constant = gurobi_numeric(objective.affine().constant());

    // Quadratic part
    std::vector<int> quadratic_indices1, quadratic_indices2;
    std::vector<double> quadratic_values;
    quadratic_indices1.reserve(objective.size());
    quadratic_indices2.reserve(objective.size());
    quadratic_values.reserve(objective.size());

    for (const auto& [pair, coeff] : objective) {
        quadratic_indices1.push_back(lazy(pair.first).impl());
        quadratic_indices2.push_back(lazy(pair.second).impl());
        quadratic_values.push_back(gurobi_numeric(coeff));
    }

    GUROBI_CATCH(
                m_model,
                GRBsetobjective(m_model,
                              1,
                              linear_constant,
                              (int) linear_indices.size(),
                              linear_indices.data(),
                              linear_values.data(),
                              quadratic_indices1.size(),
                              quadratic_indices1.data(),
                              quadratic_indices2.data(),
                              quadratic_values.data()
                              )
            )

}

void idol::Optimizers::Gurobi::hook_update_rhs() {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    for (const auto& ctr : model.ctrs()) {
        int constr_index = lazy(ctr).impl();
        double rhs = gurobi_numeric(model.get_ctr_rhs(ctr));

        GUROBI_CATCH(
            m_model,
            GRBsetdblattrelement(m_model, "RHS", constr_index, rhs)
        )
    }

}

void idol::Optimizers::Gurobi::hook_remove(const Var& t_var) {

    auto& lib = get_dynamic_lib();
    const auto index = lazy(t_var).impl();

    GUROBI_CATCH(m_model, GRBdelvars(m_model, 1, (int*) &index));
    // Gurobi applies deletions at the next update only: until then, its indices would differ from the shifted ones.
    GUROBI_CATCH(m_model, GRBupdatemodel(m_model));
    for (auto& lazy : lazy_vars()) {
        if (!lazy.has_impl()) { continue; }
        if (lazy.impl() <= index) { continue; }
        lazy.impl()--;
    }

}

void idol::Optimizers::Gurobi::hook_remove(const Ctr& t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto index = lazy(t_ctr).impl();

    GUROBI_CATCH(m_model, GRBdelconstrs(m_model, 1, (int*) &index));
    // Gurobi applies deletions at the next update only: until then, its indices would differ from the shifted ones.
    GUROBI_CATCH(m_model, GRBupdatemodel(m_model));
    for (auto& lazy : lazy_ctrs()) {
        if (!lazy.has_impl()) { continue; }
        if (lazy.impl() <= index) { continue; }
        lazy.impl()--;
    }

}

void idol::Optimizers::Gurobi::hook_optimize() {
    set_solution_index(0);

    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBoptimize(m_model)
    )

}

void idol::Optimizers::Gurobi::terminate() {
    OptimizerWithLazyUpdates<int, int, int, int>::terminate();
    if (m_model) get_dynamic_lib().GRBterminate(m_model);
}

void idol::Optimizers::Gurobi::hook_write(const std::string &t_name) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBwrite(m_model, t_name.c_str())
    )
}

void idol::Optimizers::Gurobi::hook_update_matrix(const Ctr &t_ctr, const Var &t_var, double t_constant) {

    auto& lib = get_dynamic_lib();
    const auto var_impl = lazy(t_var).impl();
    const auto ctr_impl = lazy(t_ctr).impl();

    GUROBI_CATCH(
        m_model,
        GRBchgcoeffs(
            m_model,
            1,
            (int*) &ctr_impl,
            (int*) &var_impl,
            &t_constant
        )
    )

}

void idol::Optimizers::Gurobi::hook_update() {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBupdatemodel(m_model)
    )
}

void idol::Optimizers::Gurobi::set_param_time_limit(double t_time_limit) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), "TimeLimit", t_time_limit)
    )
    Optimizer::set_param_time_limit(t_time_limit);
}

void idol::Optimizers::Gurobi::set_param_threads(unsigned int t_thread_limit) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), "Threads", (int) t_thread_limit)
    )
    Optimizer::set_param_threads(t_thread_limit);
}

void idol::Optimizers::Gurobi::set_param_best_obj_stop(double t_best_obj_stop) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), "BestObjStop", t_best_obj_stop)
    )
    Optimizer::set_param_best_obj_stop(t_best_obj_stop);
}

void idol::Optimizers::Gurobi::set_param_best_bound_stop(double t_best_bound_stop) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), "BestBdStop", t_best_bound_stop)
    )
    Optimizer::set_param_best_bound_stop(t_best_bound_stop);
}

void idol::Optimizers::Gurobi::set_param_presolve(bool t_value) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), "Presolve", t_value)
    )
    Optimizer::set_param_presolve(t_value);
}

void idol::Optimizers::Gurobi::set_param_infeasible_or_unbounded_info(bool t_value) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), "DualReductions", !t_value)
    )
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), "InfUnbdInfo", t_value)
    )
    Optimizer::set_param_infeasible_or_unbounded_info(t_value);
}

int idol::impl::grb_callback(GRBmodel *t_model, void *t_cbdata, int t_where, void *t_usrdata) {

    auto* cb = static_cast<idol::GurobiCallbackI*>(t_usrdata);

    cb->m_where = t_where;
    cb->m_cbdata = t_cbdata;

    cb->call();

    cb->m_where = 0;
    cb->m_cbdata = nullptr;

    return 0;
}

void idol::Optimizers::Gurobi::add_callback(Callback *t_ptr_to_callback) {

    if (!m_gurobi_callback) {
        auto& lib = get_dynamic_lib();
        m_gurobi_callback = std::make_unique<GurobiCallbackI>(*this);
        lib.GRBsetcallbackfunc(m_model, &idol::impl::grb_callback, m_gurobi_callback.get());
    }

    m_gurobi_callback->add_callback(t_ptr_to_callback);
}

void idol::Optimizers::Gurobi::set_lazy_cut(bool t_value) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), "LazyConstraints", t_value)
    )
}

idol::SolutionStatus idol::Optimizers::Gurobi::get_status() const {
    auto& lib = get_dynamic_lib();
    int status = 0;
    GUROBI_CATCH(
        m_model,
        GRBgetintattr(m_model, "Status", &status)
    )

    return gurobi_status(status).first;
}

idol::IIS idol::Optimizers::Gurobi::get_iis() const {
    if (get_status() != Infeasible) {
        throw Exception("IIS requires a model proven infeasible by Gurobi.");
    }

    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(m_model, GRBcomputeIIS(m_model))

    IIS result;
    int minimal = 0;
    GUROBI_CATCH(m_model, GRBgetintattr(m_model, "IISMinimal", &minimal))
    result.minimal = minimal != 0;

    const auto flags = [&](const char* attribute, std::size_t count) {
        std::vector<int> values(count);
        if (count > 0) {
            GUROBI_CATCH(m_model, GRBgetintattrarray(m_model, attribute, 0, static_cast<int>(count), values.data()))
        }
        return values;
    };

    const auto& model = parent();
    const auto lower = flags("IISLB", model.vars().size());
    const auto upper = flags("IISUB", model.vars().size());
    for (const auto& var : model.vars()) {
        const auto index = lazy(var).impl();
        if (lower[index]) { result.lower_bounds.push_back(var); }
        if (upper[index]) { result.upper_bounds.push_back(var); }
    }

    const auto rows = flags("IISConstr", model.ctrs().size());
    for (const auto& ctr : model.ctrs()) {
        if (rows[lazy(ctr).impl()]) { result.constraints.push_back(ctr); }
    }

    const auto quadratic_rows = flags("IISQConstr", model.qctrs().size());
    for (const auto& ctr : model.qctrs()) {
        if (quadratic_rows[lazy(ctr).impl()]) { result.quadratic_constraints.push_back(ctr); }
    }

    const auto sos_rows = flags("IISSOS", model.sosctrs().size());
    for (const auto& ctr : model.sosctrs()) {
        if (sos_rows[lazy(ctr).impl()]) { result.sos_constraints.push_back(ctr); }
    }

    if (result.lower_bounds.empty() && result.upper_bounds.empty() &&
        result.constraints.empty() && result.quadratic_constraints.empty() &&
        result.sos_constraints.empty()) {
        throw Exception("Gurobi returned no IIS members.");
    }

    return result;
}

idol::SolutionReason idol::Optimizers::Gurobi::get_reason() const {
    auto& lib = get_dynamic_lib();
    int status = 0;
    GUROBI_CATCH(
        m_model,
        GRBgetintattr(m_model, "Status", &status)
    )

    return gurobi_status(status).second;
}

double idol::Optimizers::Gurobi::get_best_obj() const {

    const auto status = get_status();

    if (status == Unbounded) {
        return -Inf;
    }

    if (status == Infeasible || status == InfOrUnbnd || status == Unknown || status == Loaded) {
        return +Inf;
    }

    auto& lib = get_dynamic_lib();

    int solution_index = 0;
    GUROBI_CATCH(
        m_model,
        GRBgetintparam(lib.GRBgetenv(m_model), "SolutionNumber", &solution_index)
    )

    if (solution_index == 0) {
        double result = 0.0;
        GUROBI_CATCH(
            m_model,
            GRBgetdblattr(m_model, "ObjVal", &result)
        )
        return result;
    }

    double result = 0.0;
    GUROBI_CATCH(
        m_model,
        GRBgetdblattr(m_model, "PoolObjVal", &result)
    )
    return result;

}

double idol::Optimizers::Gurobi::get_best_bound() const {

    const auto status = get_status();

    if (status == Unbounded) {
        return -Inf;
    }

    if (status == Infeasible) {
        return +Inf;
    }

    if (status == Loaded || status == InfOrUnbnd) {
        return -Inf;
    }

    auto& lib = get_dynamic_lib();

    int solution_index = 0;
    GUROBI_CATCH(
        m_model,
        GRBgetintparam(lib.GRBgetenv(m_model), "SolutionNumber", &solution_index)
    )

    if (solution_index == 0) {
        double result = 0.0;
        GUROBI_CATCH(
            m_model,
            GRBgetdblattr(m_model, "ObjBound", &result)
        )
        return result;
    }

    double result = 0.0;
    GUROBI_CATCH(
        m_model,
        GRBgetdblattr(m_model, "PoolObjBound", &result)
    )
    return result;

}

double idol::Optimizers::Gurobi::get_var_primal(const Var &t_var) const {

    if (const auto status = get_status() ; status != Optimal && status != Feasible) {
        throw Exception("Primal solution not available.");
    }

    auto& lib = get_dynamic_lib();
    auto index = lazy(t_var).impl();
    double result = 0.0;

    int solution_index = 0;
    GUROBI_CATCH(
        m_model,
        GRBgetintparam(lib.GRBgetenv(m_model), "SolutionNumber", &solution_index)
    )

    if (solution_index == 0) {
        GUROBI_CATCH(
            m_model,
            GRBgetdblattrarray(m_model, "X", index, 1, &result)
        )
        return result;
    }

    GUROBI_CATCH(
        m_model,
        GRBgetdblattrarray(m_model, "Xn", index, 1, &result)
    )

    return result;
}

double idol::Optimizers::Gurobi::get_var_ray(const Var &t_var) const {

    if (const auto status = get_status() ; status != Unbounded) {
        throw Exception("Ray not available.");
    }

    auto& lib = get_dynamic_lib();
    int index = lazy(t_var).impl();
    double result = 0.0;

    GUROBI_CATCH(
        m_model,
        GRBgetdblattrelement(m_model, "UnbdRay", index, &result)
    )

    return result;
}

double idol::Optimizers::Gurobi::get_ctr_dual(const Ctr &t_ctr) const {

    if (const auto status = get_status() ; status != Optimal && status != Feasible) {
        throw Exception("Dual solution not available.");
    }

    auto& lib = get_dynamic_lib();
    int index = lazy(t_ctr).impl();
    double result = 0.0;

    GUROBI_CATCH(
        m_model,
        GRBgetdblattrelement(m_model, "Pi", index, &result)
    )

    return result;
}

double idol::Optimizers::Gurobi::get_ctr_farkas(const Ctr &t_ctr) const {

    if (const auto status = get_status() ; status != Infeasible) {
        throw Exception("Farkas solution not available.");
    }

    auto& lib = get_dynamic_lib();
    int index = lazy(t_ctr).impl();
    double result = 0.0;

    GUROBI_CATCH(
        m_model,
        GRBgetdblattrelement(m_model, "FarkasDual", index, &result)
    )

    return -result;
}

double idol::Optimizers::Gurobi::get_relative_gap() const {
    return relative_gap(get_best_bound(), get_best_obj());
}

double idol::Optimizers::Gurobi::get_absolute_gap() const {
    return absolute_gap(get_best_bound(), get_best_obj());
}

unsigned int idol::Optimizers::Gurobi::get_n_solutions() const {

    if (const auto status = get_status() ; status == Unbounded || status == Infeasible || status == InfOrUnbnd) {
        return 0;
    }

    auto& lib = get_dynamic_lib();
    int solution_index = 0;

    GUROBI_CATCH(
        m_model,
        GRBgetintattr(m_model, "SolCount", &solution_index)
    )

    return solution_index;
}

unsigned int idol::Optimizers::Gurobi::get_solution_index() const {
    int result = 0;
    auto& lib = get_dynamic_lib();

    GUROBI_CATCH(
        m_model,
        GRBgetintparam(lib.GRBgetenv(m_model), "SolutionNumber", &result)
    )

    return result;
}

void idol::Optimizers::Gurobi::set_solution_index(unsigned int t_index) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), "SolutionNumber", (int) t_index)
    )
}

void idol::Optimizers::Gurobi::set_max_n_solution_in_pool(unsigned int t_value) {
    auto& lib = get_dynamic_lib();
    int value = std::min<int>(2000000000, (int) t_value);
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), "PoolSolutions", value)
    )
}

void idol::Optimizers::Gurobi::set_param_logs(bool t_value) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), "OutputFlag", t_value ? 1 : 0)
    )
    Optimizer::set_param_logs(t_value);
}

void idol::Optimizers::Gurobi::set_param(const std::string& t_param, int t_value) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetintparam(lib.GRBgetenv(m_model), t_param.c_str(), t_value)
    )
}

void idol::Optimizers::Gurobi::set_param(const std::string& t_param, double t_value) {
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), t_param.c_str(), t_value)
    )
}

void idol::Optimizers::Gurobi::set_tol_mip_relative_gap(double t_relative_gap_tolerance) {
    Optimizer::set_tol_mip_relative_gap(t_relative_gap_tolerance);
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), "MIPGap", t_relative_gap_tolerance)
    )
}

void idol::Optimizers::Gurobi::set_tol_mip_absolute_gap(double t_absolute_gap_tolerance) {
    Optimizer::set_tol_mip_absolute_gap(t_absolute_gap_tolerance);
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), "MIPGapAbs", t_absolute_gap_tolerance)
    )
}

void idol::Optimizers::Gurobi::set_tol_feasibility(double t_tol_feasibility) {
    Optimizer::set_tol_feasibility(t_tol_feasibility);
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), "FeasibilityTol", t_tol_feasibility)
    )
}

void idol::Optimizers::Gurobi::set_tol_optimality(double t_tol_optimality) {
    Optimizer::set_tol_optimality(t_tol_optimality);
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), "OptimalityTol", t_tol_optimality)
    )
}

void idol::Optimizers::Gurobi::set_tol_integer(double t_tol_integer) {
    Optimizer::set_tol_integer(t_tol_integer);
    auto& lib = get_dynamic_lib();
    GUROBI_CATCH(
        m_model,
        GRBsetdblparam(lib.GRBgetenv(m_model), "IntFeasTol", t_tol_integer)
    )
}

bool idol::Optimizers::Gurobi::is_available() {
    auto& lib = get_dynamic_lib(false);
    return lib.is_available();
}

std::string idol::Optimizers::Gurobi::get_version() {
    auto& lib = get_dynamic_lib();
    int major, minor, tech;
    lib.GRBversion(&major, &minor, &tech);
    return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(tech);
}

idol::Model idol::Optimizers::Gurobi::read_from_file(Env& t_env, const std::string& t_filename) {

    const auto& lib = get_dynamic_lib();
    GRBenv   *env = get_new_env();
    GRBmodel *model = NULL;
    int error = lib.GRBreadmodel(env, t_filename.c_str(), &model);
    if (error) { throw Exception("Could not create model for read with gurobi."); }

    int n_vars, n_ctrs;
    GUROBI_CATCH(model, GRBgetintattr(model, "NumVars", &n_vars));
    GUROBI_CATCH(model, GRBgetintattr(model, "NumConstrs", &n_ctrs));

    Model result(t_env);
    result.reserve_vars(n_vars);
    result.reserve_ctrs(n_ctrs);

    // Read variables
    std::vector<double> lb(n_vars), ub(n_vars), obj(n_vars);
    std::vector<char> vtype(n_vars);
    std::vector<char*> names(n_vars);

    GUROBI_CATCH(model, GRBgetdblattrarray(model, "LB", 0, n_vars, lb.data()));
    GUROBI_CATCH(model, GRBgetdblattrarray(model, "UB", 0, n_vars, ub.data()));
    GUROBI_CATCH(model, GRBgetdblattrarray(model, "OBJ", 0, n_vars, obj.data()));
    GUROBI_CATCH(model, GRBgetcharattrarray(model, "VType", 0, n_vars, vtype.data()));
    GUROBI_CATCH(model, GRBgetstrattrarray(model, "Varname", 0, n_vars, names.data()));

    for (int j = 0; j < n_vars; ++j) {

        VarType type;
        switch (vtype[j]) {
            case 'C': type = Continuous; break;
            case 'B': type = Binary; break;
            case 'I': type = Integer; break;
            default: throw Exception("Unexpected variable type while parsing with Gurobi.");
        }

        result.add_var( lb[j], ub[j], type, obj[j], std::string(names[j]) );

    }

    double objective_constant = 0.;
    GUROBI_CATCH(model, GRBgetdblattr(model, "ObjCon", &objective_constant));
    result.set_obj_const(objective_constant);

    std::vector<double> rhs(n_ctrs);
    std::vector<char> sense(n_ctrs);
    std::vector<char*> ctr_names(n_ctrs);
    std::vector<int> cbeg(n_ctrs);

    GUROBI_CATCH(model, GRBgetdblattrarray(model, "RHS", 0, n_ctrs, rhs.data()));
    GUROBI_CATCH(model, GRBgetcharattrarray(model, "Sense", 0, n_ctrs, sense.data()));
    GUROBI_CATCH(model, GRBgetstrattrarray(model, "ConstrName", 0, n_ctrs, ctr_names.data()));

    int numnz;
    GUROBI_CATCH(model, GRBgetintattr(model, "NumNZs", &numnz));
    std::vector<int> cind(numnz);
    std::vector<double> cval(numnz);
    GUROBI_CATCH(model, GRBgetconstrs(model, &numnz, cbeg.data(), cind.data(), cval.data(), 0, n_ctrs));

    for (int i = 0; i < n_ctrs; ++i) {

        int start = cbeg[i];
        int end   = (i == n_ctrs - 1) ? numnz : cbeg[i + 1];

        LinExpr expr;
        for (int k = start; k < end; ++k) {
            const auto& var = result.get_var_by_index(cind[k]);
            const double coef = cval[k];
            expr += coef * var;
        }

        switch (sense[i]) {
        case '<': result.add_ctr(expr <= rhs[i], ctr_names[i]); break;
        case '>': result.add_ctr(expr >= rhs[i], ctr_names[i]); break;
        case '=': result.add_ctr(expr == rhs[i], ctr_names[i]); break;
            default: throw Exception("Unexpected constraint type while parsing with Gurobi.");
        }
    }

    int sense_obj;
    GUROBI_CATCH(model, GRBgetintattr(model, "ModelSense", &sense_obj));
    if (sense_obj < 0) {
        // We are maximizing
        std::cerr << "Given file contains a maximization problem, idol only supports minimization problems, multiplying the objective function by -1" << std::endl;
        result.set_obj_expr(-1. * result.get_obj_expr());
    }

    // Quadratic Constraints
    int nqconstrs = 0;
    GUROBI_CATCH(model, GRBgetintattr(model, "NumQConstrs", &nqconstrs));

    if (nqconstrs > 0) {
        throw Exception("The model contains quadratic constraints. Reading such input files is not yet supported.");
    }

    // SOS-Type Constraints
    int nsos = 0;

    GUROBI_CATCH(model, GRBgetintattr(model, "NumSOS", &nsos));
    if (nsos > 0) {
        throw Exception("The model contains SOS-type constraints. Reading such input files is not yet supported.");
    }

    lib.GRBfreemodel(model);
    lib.GRBfreeenv(env);

    return std::move(result);
}

idol::VarType idol::Optimizers::Gurobi::idol_var_type(char t_type) {

    switch (t_type) {
        case 'I': return Integer;
        case 'B': return Binary;
        case 'C': return Continuous;
        default:;
    }

    throw Exception("Unexpected variable type.");
}

idol::CtrType idol::Optimizers::Gurobi::idol_ctr_type(char t_type) {

    switch (t_type) {
        case '<': return LessOrEqual;
        case '>': return GreaterOrEqual;
        case '=': return Equal;
        default:;
    }

    throw Exception("Unexpected constraint type.");
}

void idol::Optimizers::Gurobi::update_objective_constant() {
    auto& lib = get_dynamic_lib();
    const double constant = parent().get_obj_expr().affine().constant();
    GUROBI_CATCH(
        m_model,
        GRBsetdblattr(m_model, "ObjCon", constant)
    )
}

double idol::Optimizers::Gurobi::get_var_reduced_cost(const idol::Var &t_var) const {

    if (const auto status = get_status() ; status != Optimal && status != Feasible) {
        throw Exception("Reduced cost not available.");
    }

    auto& lib = get_dynamic_lib();
    int index = lazy(t_var).impl();
    double result = 0.0;

    GUROBI_CATCH(
        m_model,
        GRBgetdblattrelement(m_model, "RC", index, &result)
    )

    return result;
}

void idol::Optimizers::Gurobi::hook_remove(const idol::QCtr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto index = lazy(t_ctr).impl();

    lib.GRBdelqconstrs(m_model, 1, (int*) &index);
    for (auto& lazy : lazy_vars()) {
        if (!lazy.has_impl()) { continue; }
        if (lazy.impl() <= index) { continue; }
        lazy.impl()--;
    }

}

int idol::Optimizers::Gurobi::hook_add(const idol::SOSCtr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();
    const auto src_vars = model.get_sosctr_vars(t_ctr);
    const auto n = src_vars.size();

    std::vector<int> indices(n);
    for (int i = 0; i < n; ++i) {
        indices[i] = lazy(src_vars[i]).impl();
    }

    auto* weights = model.get_sosctr_weights(t_ctr).data();
    const auto type = model.is_sos1(t_ctr) ? 1 : 2;
    int beginning_index = 0;

    const unsigned int index = model.get_sosctr_index(t_ctr);

    GUROBI_CATCH(
        m_model,
        GRBaddsos(
            m_model,
            1,
            n,
            (int*) &type,
            &beginning_index,
            indices.data(),
            (double*) weights
        )
    )

    return index;
}

void idol::Optimizers::Gurobi::hook_remove(const idol::SOSCtr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto index = lazy(t_ctr).impl();

    lib.GRBdelsos(m_model, 1, (int*) &index);
    for (auto& lazy : lazy_vars()) {
        if (!lazy.has_impl()) { continue; }
        if (lazy.impl() <= index) { continue; }
        lazy.impl()--;
    }
}

bool idol::Optimizers::Gurobi::has_basis() const {

    if (!m_model || parent().qctrs().size() > 0) {
        return false;
    }

    auto& lib = get_dynamic_lib();
    int is_mip = 1;
    if (lib.GRBgetintattr(m_model, "IsMIP", &is_mip) || is_mip) {
        return false;
    }

    int status = 0;
    if (parent().vars().size() > 0) {
        return lib.GRBgetintattrarray(m_model, "VBasis", 0, 1, &status) == 0;
    }
    if (parent().ctrs().size() > 0) {
        return lib.GRBgetintattrarray(m_model, "CBasis", 0, 1, &status) == 0;
    }
    return false;
}

idol::Basis idol::Optimizers::Gurobi::get_basis() const {

    if (!has_basis()) {
        throw Exception("No basis is available.");
    }

    auto& lib = get_dynamic_lib();
    std::vector<int> var_status(parent().vars().size());
    std::vector<int> ctr_status(parent().ctrs().size());
    if (!var_status.empty()) {
        GUROBI_CATCH(m_model, GRBgetintattrarray(m_model, "VBasis", 0, (int) var_status.size(), var_status.data()))
    }
    if (!ctr_status.empty()) {
        GUROBI_CATCH(m_model, GRBgetintattrarray(m_model, "CBasis", 0, (int) ctr_status.size(), ctr_status.data()))
    }

    Basis result;
    for (const auto& var : parent().vars()) {
        switch (var_status[lazy(var).impl()]) {
            case 0: result.variables.emplace(var, BasisStatus::Basic); break;
            case -2: result.variables.emplace(var, BasisStatus::AtUpper); break;
            case -3: result.variables.emplace(var, BasisStatus::Free); break;
            default: result.variables.emplace(var, BasisStatus::AtLower);
        }
    }
    for (const auto& ctr : parent().ctrs()) {
        const bool is_basic = ctr_status[lazy(ctr).impl()] == 0;
        result.constraints.emplace(ctr, is_basic ? BasisStatus::Basic : Basis::tight_status(parent().get_ctr_type(ctr)));
    }
    return result;
}

void idol::Optimizers::Gurobi::set_basis(const Basis& t_basis) {

    std::vector<int> var_status(parent().vars().size());
    std::vector<int> ctr_status(parent().ctrs().size());

    for (const auto& var : parent().vars()) {
        switch (t_basis.status(var, parent().get_var_lb(var), parent().get_var_ub(var))) {
            case BasisStatus::Basic: var_status[lazy(var).impl()] = 0; break;
            case BasisStatus::AtLower: var_status[lazy(var).impl()] = -1; break;
            case BasisStatus::AtUpper: var_status[lazy(var).impl()] = -2; break;
            case BasisStatus::Free: var_status[lazy(var).impl()] = -3; break;
        }
    }
    for (const auto& ctr : parent().ctrs()) {
        ctr_status[lazy(ctr).impl()] = t_basis.is_basic(ctr) ? 0 : -1;
    }

    auto& lib = get_dynamic_lib();
    if (!var_status.empty()) {
        GUROBI_CATCH(m_model, GRBsetintattrarray(m_model, "VBasis", 0, (int) var_status.size(), var_status.data()))
    }
    if (!ctr_status.empty()) {
        GUROBI_CATCH(m_model, GRBsetintattrarray(m_model, "CBasis", 0, (int) ctr_status.size(), ctr_status.data()))
    }
}
