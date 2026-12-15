//
// Created by henri on 16.12.26.
//
#include "idol/bilevel/optimizers/wrappers/Beers/Optimizers_Beers.h"
#include "idol/general/utils/exceptions/Exception.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include <dlfcn.h>
#include <filesystem>
#include <iostream>
#include <sstream>

// The C interface of Beers (beers/c_api/beers_c_api.h in Beers), declared here: Beers is loaded at run time.
#define BEERS_OK 0
#define BEERS_STATUS_OPTIMAL 1
#define BEERS_STATUS_SUBOPTIMAL 2
#define BEERS_STATUS_INFEASIBLE 3
#define BEERS_STATUS_TIME_LIMIT 6
#define BEERS_STATUS_NUMERIC 7
#define BEERS_STATUS_MEMORY_LIMIT 8
#define BEERS_STATUS_SOLUTION_LIMIT 9
#define BEERS_STATUS_OBJECTIVE_TARGET 10
#define BEERS_STATUS_UNBOUNDED_RELAXATION 11
#define BEERS_STATUS_UNBOUNDED 12

struct BeersProblem;

#define BEERS_SYM_PTR(name) name##_t name = nullptr

class idol::Optimizers::Bilevel::Beers::DynamicLib {
    void* m_handle = nullptr;
    static std::string find_library();
public:
    using beers_version_t = const char* (*)();
    using beers_create_t = BeersProblem* (*)();
    using beers_free_t = void (*)(BeersProblem*);
    using beers_pass_model_t = int (*)(BeersProblem*, int, int, const double*, double, const double*, const double*,
                                       const double*, const double*, const int*, const int*, const double*);
    using beers_pass_follower_t = int (*)(BeersProblem*, int, const int*, const double*, int, const int*);
    using beers_set_time_limit_t = int (*)(BeersProblem*, double);
    using beers_set_threads_t = int (*)(BeersProblem*, int);
    using beers_set_output_t = int (*)(BeersProblem*, int);
    using beers_set_option_t = int (*)(BeersProblem*, const char*, const char*);
    using beers_solve_t = int (*)(BeersProblem*);
    using beers_get_status_t = int (*)(const BeersProblem*);
    using beers_get_objective_value_t = double (*)(const BeersProblem*);
    using beers_get_best_bound_t = double (*)(const BeersProblem*);
    using beers_has_solution_t = int (*)(const BeersProblem*);
    using beers_get_solution_t = int (*)(const BeersProblem*, double*);
    using beers_get_last_error_t = const char* (*)(const BeersProblem*);

    BEERS_SYM_PTR(beers_version);
    BEERS_SYM_PTR(beers_create);
    BEERS_SYM_PTR(beers_free);
    BEERS_SYM_PTR(beers_pass_model);
    BEERS_SYM_PTR(beers_pass_follower);
    BEERS_SYM_PTR(beers_set_time_limit);
    BEERS_SYM_PTR(beers_set_threads);
    BEERS_SYM_PTR(beers_set_output);
    BEERS_SYM_PTR(beers_set_option);
    BEERS_SYM_PTR(beers_solve);
    BEERS_SYM_PTR(beers_get_status);
    BEERS_SYM_PTR(beers_get_objective_value);
    BEERS_SYM_PTR(beers_get_best_bound);
    BEERS_SYM_PTR(beers_has_solution);
    BEERS_SYM_PTR(beers_get_solution);
    BEERS_SYM_PTR(beers_get_last_error);

    DynamicLib();

    // The library is not unloaded: its worker threads may outlive the static objects of the process (see SCIP).
    ~DynamicLib() = default;

    [[nodiscard]] bool is_available() const { return m_handle != nullptr; }
};

#define BEERS_SYM_LOAD(name) {                                                                         \
    name = reinterpret_cast<name##_t>(dlsym(m_handle, #name));                                         \
    if (!name) {                                                                                       \
        throw std::runtime_error(std::string("Missing Beers symbol ") + #name + ".");                  \
    }                                                                                                  \
}

std::unique_ptr<idol::Optimizers::Bilevel::Beers::DynamicLib> idol::Optimizers::Bilevel::Beers::m_dynamic_lib;

std::string idol::Optimizers::Bilevel::Beers::DynamicLib::find_library() {

    // 1. Environment variable override
    if (const char* env = std::getenv("IDOL_BEERS_PATH")) {
        std::string path(env);
        if (std::filesystem::exists(path)) {
            return path;
        }
        std::cerr << "WARNING: IDOL_BEERS_PATH is set, but the file does not exists: " << path << std::endl;
    }

    // 2. Standard locations (macOS + Linux)
    const std::vector<std::string> candidates = {

            // ---- macOS (Homebrew) ----
            "/opt/homebrew/opt/beers/lib/libbeers.dylib",   // Apple Silicon
            "/usr/local/opt/beers/lib/libbeers.dylib",     // Intel mac
            "/opt/homebrew/lib/libbeers.dylib",
            "/usr/local/lib/libbeers.dylib",

            // ---- Linux ----
            "/usr/lib/libbeers.so",
            "/usr/lib64/libbeers.so",
            "/usr/local/lib/libbeers.so",
            "/usr/local/lib64/libbeers.so",
            "/lib/x86_64-linux-gnu/libbeers.so",
            "/usr/lib/x86_64-linux-gnu/libbeers.so",

            // ---- Fallback (let loader resolve) ----
            "libbeers.dylib",
            "libbeers.so"
    };

    for (const auto& path : candidates) {
        if (std::filesystem::exists(path)) {
            return path;
        }
    }

    return "";
}

idol::Optimizers::Bilevel::Beers::DynamicLib::DynamicLib() {

    const auto path = find_library();

    if (path.empty()) {
        return;
    }

    // Beers is a fork of HiGHS and exports the symbols of HiGHS: they are kept local to it, so that they do not bind
    // to an upstream HiGHS loaded in the same process (see the HiGHS wrapper), or the converse.
    m_handle = dlopen(path.c_str(), RTLD_LAZY | RTLD_LOCAL);

    if (!m_handle) {
        return;
    }

    BEERS_SYM_LOAD(beers_version);
    BEERS_SYM_LOAD(beers_create);
    BEERS_SYM_LOAD(beers_free);
    BEERS_SYM_LOAD(beers_pass_model);
    BEERS_SYM_LOAD(beers_pass_follower);
    BEERS_SYM_LOAD(beers_set_time_limit);
    BEERS_SYM_LOAD(beers_set_threads);
    BEERS_SYM_LOAD(beers_set_output);
    BEERS_SYM_LOAD(beers_set_option);
    BEERS_SYM_LOAD(beers_solve);
    BEERS_SYM_LOAD(beers_get_status);
    BEERS_SYM_LOAD(beers_get_objective_value);
    BEERS_SYM_LOAD(beers_get_best_bound);
    BEERS_SYM_LOAD(beers_has_solution);
    BEERS_SYM_LOAD(beers_get_solution);
    BEERS_SYM_LOAD(beers_get_last_error);
}

idol::Optimizers::Bilevel::Beers::DynamicLib& idol::Optimizers::Bilevel::Beers::get_dynamic_lib(bool t_throw_on_fail) {
    if (!m_dynamic_lib) {
        m_dynamic_lib = std::make_unique<DynamicLib>();
    }
    if (t_throw_on_fail && !m_dynamic_lib->is_available()) {
        throw Exception("Beers library is not available. Set IDOL_BEERS_PATH to the path of libbeers.");
    }
    return *m_dynamic_lib;
}

bool idol::Optimizers::Bilevel::Beers::is_available() {
    try {
        return get_dynamic_lib(false).is_available();
    } catch (const std::exception&) {
        return false;
    }
}

std::string idol::Optimizers::Bilevel::Beers::get_version() {
    return get_dynamic_lib().beers_version();
}

idol::Optimizers::Bilevel::Beers::Beers(const idol::Model &t_parent,
                                        const idol::Bilevel::Description &t_description,
                                        std::vector<std::pair<std::string, std::string>> t_external_params)
        : Optimizer(t_parent),
          m_description(t_description),
          m_external_params(std::move(t_external_params)) {

    get_dynamic_lib();

}

void idol::Optimizers::Bilevel::Beers::validate_edit(ModelEdit t_edit, const Var* t_var, const Ctr* t_ctr) const {
    Optimizer::validate_edit(t_edit, t_var, t_ctr);
    if (t_edit == ModelEdit::AddQCtr || t_edit == ModelEdit::AddSOSCtr) {
        throw Exception("Beers supports only linear constraints.");
    }
}

void idol::Optimizers::Bilevel::Beers::check_problem_class() const {

    const auto& model = parent();

    if (model.qctrs().size() > 0 || model.sosctrs().size() > 0) {
        throw Exception("Beers supports only linear constraints.");
    }

    if (model.get_obj_expr().has_quadratic() || m_description.lower_level_obj().has_quadratic()) {
        throw Exception("Beers supports only linear objectives.");
    }

    for (const auto& var : model.vars()) {
        if (model.get_var_type(var) != Continuous) {
            throw Exception("Beers solves LP-LP bilevel problems; variable " + var.name() + " is not continuous.");
        }
    }

}

void idol::Optimizers::Bilevel::Beers::hook_optimize() {

    reset_results();
    check_problem_class();

    const auto& model = parent();
    auto& lib = get_dynamic_lib();

    const auto n_vars = (int) model.vars().size();
    const auto n_ctrs = (int) model.ctrs().size();

    // The model, column by column (the column of a variable lists its coefficients in the constraints).
    std::vector<double> cost(n_vars), lower(n_vars), upper(n_vars);
    std::vector<int> start(n_vars + 1, 0), index;
    std::vector<double> value;
    const auto& objective = model.get_obj_expr().affine();
    for (int j = 0; j < n_vars; ++j) {
        const auto& var = model.get_var_by_index(j);
        cost[j] = objective.linear().get(var);
        lower[j] = model.get_var_lb(var);
        upper[j] = model.get_var_ub(var);
        for (const auto& [ctr, coefficient] : model.get_var_column(var)) {
            index.emplace_back((int) model.get_ctr_index(ctr));
            value.emplace_back(coefficient);
        }
        start[j + 1] = (int) index.size();
    }

    std::vector<double> row_lower(n_ctrs, -Inf), row_upper(n_ctrs, Inf);
    for (int i = 0; i < n_ctrs; ++i) {
        const auto& ctr = model.get_ctr_by_index(i);
        const double rhs = model.get_ctr_rhs(ctr);
        switch (model.get_ctr_type(ctr)) {
            case LessOrEqual: row_upper[i] = rhs; break;
            case GreaterOrEqual: row_lower[i] = rhs; break;
            case Equal: row_lower[i] = rhs; row_upper[i] = rhs; break;
            default: throw Exception("Unexpected constraint type.");
        }
    }

    // The follower: its variables with their coefficients in its objective, and its constraints. The coefficients of
    // the leader's variables in the follower's objective are constant for the follower, and are left out.
    std::vector<int> follower_cols, follower_rows;
    std::vector<double> follower_cost;
    const auto& follower_objective = m_description.lower_level_obj().affine().linear();
    for (int j = 0; j < n_vars; ++j) {
        const auto& var = model.get_var_by_index(j);
        if (m_description.is_lower(var)) {
            follower_cols.emplace_back(j);
            follower_cost.emplace_back(follower_objective.get(var));
        }
    }
    for (int i = 0; i < n_ctrs; ++i) {
        if (m_description.is_lower(model.get_ctr_by_index(i))) {
            follower_rows.emplace_back(i);
        }
    }

    std::unique_ptr<BeersProblem, decltype(lib.beers_free)> problem(lib.beers_create(), lib.beers_free);
    if (!problem) {
        throw Exception("Beers could not create a problem.");
    }

    const auto throw_if_error = [&](int t_code) {
        if (t_code != BEERS_OK) {
            throw Exception(std::string("Beers: ") + lib.beers_get_last_error(problem.get()));
        }
    };

    throw_if_error(lib.beers_pass_model(problem.get(), n_vars, n_ctrs, cost.data(),
                                        objective.constant(), lower.data(), upper.data(),
                                        row_lower.data(), row_upper.data(), start.data(), index.data(),
                                        value.data()));
    throw_if_error(lib.beers_pass_follower(problem.get(), (int) follower_cols.size(), follower_cols.data(),
                                           follower_cost.data(), (int) follower_rows.size(), follower_rows.data()));

    // Parameters: the explicit settings of the factory come last, and take precedence.
    throw_if_error(lib.beers_set_time_limit(problem.get(), std::max(0., get_remaining_time())));
    throw_if_error(lib.beers_set_threads(problem.get(), (int) get_param_thread_limit()));
    throw_if_error(lib.beers_set_output(problem.get(), get_param_logs()));
    const auto set_double_option = [&](const char* t_name, double t_value) {
        std::ostringstream str;
        str.precision(17);
        str << t_value;
        throw_if_error(lib.beers_set_option(problem.get(), t_name, str.str().c_str()));
    };
    set_double_option("mip_rel_gap", get_tol_mip_relative_gap());
    set_double_option("mip_abs_gap", get_tol_mip_absolute_gap());
    if (const double best_obj_stop = get_param_best_obj_stop() ; !is_neg_inf(best_obj_stop)) {
        set_double_option("objective_target", best_obj_stop);
    }
    for (const auto& [param, param_value] : m_external_params) {
        throw_if_error(lib.beers_set_option(problem.get(), param.c_str(), param_value.c_str()));
    }

    throw_if_error(lib.beers_solve(problem.get()));

    m_has_results = true;
    m_beers_status = lib.beers_get_status(problem.get());
    m_best_obj = lib.beers_get_objective_value(problem.get());
    m_best_bound = lib.beers_get_best_bound(problem.get());
    if (lib.beers_has_solution(problem.get())) {
        m_solution.resize(n_vars);
        throw_if_error(lib.beers_get_solution(problem.get(), m_solution.data()));
    }

}

void idol::Optimizers::Bilevel::Beers::reset_results() {
    m_has_results = false;
    m_beers_status = 0;
    m_best_obj = Inf;
    m_best_bound = -Inf;
    m_solution.clear();
}

void idol::Optimizers::Bilevel::Beers::throw_if_no_results() const {
    if (m_has_results) {
        return;
    }
    throw Exception("It seems like the model has been modified since your last solve.\n"
                    "Please, call Model::optimize first. ");
}

idol::SolutionStatus idol::Optimizers::Bilevel::Beers::get_status() const {
    throw_if_no_results();
    const bool has_solution = !m_solution.empty();
    switch (m_beers_status) {
        case BEERS_STATUS_OPTIMAL: return Optimal;
        case BEERS_STATUS_INFEASIBLE: return Infeasible;
        case BEERS_STATUS_UNBOUNDED: return Unbounded;
        // A ray of the relaxation does not decide the bilevel problem.
        case BEERS_STATUS_UNBOUNDED_RELAXATION: [[fallthrough]];
        case BEERS_STATUS_SUBOPTIMAL: [[fallthrough]];
        case BEERS_STATUS_TIME_LIMIT: [[fallthrough]];
        case BEERS_STATUS_NUMERIC: [[fallthrough]];
        case BEERS_STATUS_MEMORY_LIMIT: [[fallthrough]];
        case BEERS_STATUS_SOLUTION_LIMIT: [[fallthrough]];
        case BEERS_STATUS_OBJECTIVE_TARGET: return has_solution ? Feasible : Unknown;
        default: return Unknown;
    }
}

idol::SolutionReason idol::Optimizers::Bilevel::Beers::get_reason() const {
    throw_if_no_results();
    switch (m_beers_status) {
        case BEERS_STATUS_OPTIMAL: [[fallthrough]];
        case BEERS_STATUS_INFEASIBLE: [[fallthrough]];
        case BEERS_STATUS_UNBOUNDED: return Proved;
        case BEERS_STATUS_TIME_LIMIT: return TimeLimit;
        case BEERS_STATUS_NUMERIC: return Numerical;
        case BEERS_STATUS_MEMORY_LIMIT: return MemoryLimit;
        case BEERS_STATUS_SOLUTION_LIMIT: return SolutionLimit;
        case BEERS_STATUS_OBJECTIVE_TARGET: return ObjLimit;
        default: return NotSpecified;
    }
}

double idol::Optimizers::Bilevel::Beers::get_best_obj() const {
    const auto status = get_status();
    if (status == Unbounded) { return -Inf; }
    if (status != Optimal && status != Feasible) { return Inf; }
    return m_best_obj;
}

double idol::Optimizers::Bilevel::Beers::get_best_bound() const {
    const auto status = get_status();
    if (status == Infeasible) { return Inf; }
    if (status == Unbounded) { return -Inf; }
    if (is_pos_inf(m_best_bound) || is_neg_inf(m_best_bound) || std::isnan(m_best_bound)) { return -Inf; }
    return m_best_bound;
}

double idol::Optimizers::Bilevel::Beers::get_var_primal(const idol::Var &t_var) const {
    const auto status = get_status();
    if ((status != Optimal && status != Feasible) || m_solution.empty()) {
        throw Exception("Primal solution not available.");
    }
    return m_solution[parent().get_var_index(t_var)];
}

double idol::Optimizers::Bilevel::Beers::get_var_reduced_cost(const idol::Var &t_var) const {
    throw Exception("Reduced costs are not available with Beers.");
}

double idol::Optimizers::Bilevel::Beers::get_var_ray(const idol::Var &t_var) const {
    throw Exception("Rays are not available with Beers.");
}

double idol::Optimizers::Bilevel::Beers::get_ctr_dual(const idol::Ctr &t_ctr) const {
    throw Exception("Duals are not available with Beers.");
}

double idol::Optimizers::Bilevel::Beers::get_ctr_farkas(const idol::Ctr &t_ctr) const {
    throw Exception("Farkas certificates are not available with Beers.");
}

double idol::Optimizers::Bilevel::Beers::get_relative_gap() const {
    return relative_gap(get_best_bound(), get_best_obj());
}

double idol::Optimizers::Bilevel::Beers::get_absolute_gap() const {
    return absolute_gap(get_best_bound(), get_best_obj());
}

unsigned int idol::Optimizers::Bilevel::Beers::get_n_solutions() const {
    const auto status = get_status();
    return status == Optimal || status == Feasible;
}

unsigned int idol::Optimizers::Bilevel::Beers::get_solution_index() const {
    return 0;
}

void idol::Optimizers::Bilevel::Beers::set_solution_index(unsigned int t_index) {
    if (t_index == 0 && get_n_solutions() == 1) {
        return;
    }
    throw Exception("Solution index out of bounds.");
}

void idol::Optimizers::Bilevel::Beers::build() {}

void idol::Optimizers::Bilevel::Beers::add(const idol::Var &t_var) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::add(const idol::Ctr &t_ctr) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::add(const idol::QCtr &t_ctr) {
    throw Exception("Beers supports only linear constraints.");
}

void idol::Optimizers::Bilevel::Beers::add(const idol::SOSCtr &t_ctr) {
    throw Exception("Beers supports only linear constraints.");
}

void idol::Optimizers::Bilevel::Beers::remove(const idol::Var &t_var) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::remove(const idol::Ctr &t_ctr) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::remove(const idol::QCtr &t_ctr) {
    throw Exception("Beers supports only linear constraints.");
}

void idol::Optimizers::Bilevel::Beers::remove(const idol::SOSCtr &t_ctr) {
    throw Exception("Beers supports only linear constraints.");
}

void idol::Optimizers::Bilevel::Beers::update() { reset_results(); }

void idol::Optimizers::Bilevel::Beers::write(const std::string &t_name) {
    throw Exception("Writing a model is not available with Beers.");
}

void idol::Optimizers::Bilevel::Beers::update_obj() { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_rhs() { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_obj_constant() { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_mat_coeff(const idol::Ctr &t_ctr, const idol::Var &t_var) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_ctr_type(const idol::Ctr &t_ctr) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_ctr_rhs(const idol::Ctr &t_ctr) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_var_type(const idol::Var &t_var) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_var_lb(const idol::Var &t_var) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_var_ub(const idol::Var &t_var) { reset_results(); }

void idol::Optimizers::Bilevel::Beers::update_var_obj(const idol::Var &t_var) { reset_results(); }
