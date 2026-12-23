//
// Created by henri on 14/02/23.
//
#include "idol/mixed-integer/optimizers/wrappers/GLPK/Optimizers_GLPK.h"
#include "idol/general/optimizers/Algorithm.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/general/utils/Finally.h"
#include "idol/mixed-integer/optimizers/callbacks/Callback.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/constraints/TempCtr.h"
#include <dlfcn.h>
#include <filesystem>
#include <list>

#include "idol/general/utils/SilentMode.h"

#define GLPK_SYM_LOAD(name) {   \
name = (name##_t) dlsym(m_handle, #name);          \
const char* err = dlerror();                             \
if (err)                                                 \
    throw std::runtime_error(std::string("Missing GLPK symbol ") + #name + ": " + err); \
}

std::unique_ptr<idol::Optimizers::GLPK::DynamicLib> idol::Optimizers::GLPK::m_dynamic_lib;

class idol::GLPKCallbackI : public CallbackI {
    Optimizers::GLPK& m_parent;
    std::list<std::unique_ptr<Callback>> m_callbacks;
    std::vector<TempCtr> m_pending_user_cuts;
    glp_tree* m_tree = nullptr;
    int m_reason = 0;

    void add_row(const TempCtr& t_cut, bool t_lazy) {
        auto& lib = Optimizers::GLPK::get_dynamic_lib();
        std::vector<int> indices(1);
        std::vector<double> values(1);
        for (const auto& [var, coefficient] : t_cut.lhs()) {
            if (!m_parent.parent().has(var)) {
                throw Exception("GLPK callback cut contains a variable outside the model.");
            }
            indices.push_back(m_parent.lazy(var).impl());
            values.push_back(coefficient);
        }

        const auto add_inequality = [&](int type) {
            if (t_lazy) {
                auto* problem = lib.glp_ios_get_prob(m_tree);
                const int row = lib.glp_add_rows(problem, 1);
                lib.glp_set_row_bnds(problem, row, type, t_cut.rhs(), t_cut.rhs());
                lib.glp_set_mat_row(problem, row, static_cast<int>(indices.size() - 1), indices.data(), values.data());
            } else {
                lib.glp_ios_add_row(m_tree, nullptr, 0, 0, static_cast<int>(indices.size() - 1),
                                    indices.data(), values.data(), type, t_cut.rhs());
            }
        };

        switch (t_cut.type()) {
            case LessOrEqual: add_inequality(GLP_UP); break;
            case GreaterOrEqual: add_inequality(GLP_LO); break;
            case Equal:
                if (t_lazy) { add_inequality(GLP_FX); }
                else { add_inequality(GLP_LO); add_inequality(GLP_UP); }
                break;
            default: throw Exception("Unsupported GLPK callback cut sense.");
        }
    }

public:
    explicit GLPKCallbackI(Optimizers::GLPK& t_parent) : m_parent(t_parent) {}

    void add_callback(Callback* t_callback) { m_callbacks.emplace_back(t_callback); }
    void reset() { m_pending_user_cuts.clear(); }
    void verify_pending_cuts() const {
        if (!m_pending_user_cuts.empty()) {
            throw Exception("GLPK did not reach cut generation after a user cut was submitted.");
        }
    }

    void call(glp_tree* t_tree) {
        auto& lib = Optimizers::GLPK::get_dynamic_lib();
        m_tree = t_tree;
        m_reason = lib.glp_ios_reason(t_tree);

        if (m_reason == GLP_ICUTGEN) {
            for (const auto& cut : m_pending_user_cuts) { add_row(cut, false); }
            m_pending_user_cuts.clear();
        }

        std::optional<CallbackEvent> event;
        if (m_reason == GLP_IROWGEN) {
            bool integral = true;
            auto* problem = lib.glp_ios_get_prob(t_tree);
            for (const auto& var : m_parent.parent().vars()) {
                if (m_parent.parent().get_var_type(var) == Continuous) { continue; }
                const double value = lib.glp_get_col_prim(problem, m_parent.lazy(var).impl());
                if (!is_integer(value, m_parent.get_tol_integer())) { integral = false; break; }
            }
            if (integral) { event = IncumbentSolution; }
        } else if (m_reason == GLP_IHEUR || m_reason == GLP_ICUTGEN) {
            event = InvalidSolution;
        }

        if (event) {
            for (auto& callback : m_callbacks) { execute(*callback, *event); }
        }
        m_tree = nullptr;
        m_reason = 0;
    }

protected:
    [[nodiscard]] const Model& original_model() const override { return m_parent.parent(); }
    [[nodiscard]] const Timer& time() const override { return m_parent.time(); }
    void terminate() override { m_parent.terminate(); }

    void add_lazy_cut(const TempCtr& t_cut) override {
        if (m_reason != GLP_IROWGEN) {
            throw Exception("GLPK lazy constraints can only be added during row generation.");
        }
        add_row(t_cut, true);
    }

    void add_user_cut(const TempCtr& t_cut) override {
        if (m_reason == GLP_IHEUR) {
            m_pending_user_cuts.push_back(t_cut);
            return;
        }
        if (m_reason != GLP_ICUTGEN) {
            throw Exception("GLPK user cuts can only be added during fractional-node cut generation.");
        }
        add_row(t_cut, false);
    }

    void submit_heuristic_solution(PrimalPoint t_solution) override {
        if (m_reason != GLP_IHEUR) {
            throw Exception("GLPK heuristic solutions can only be submitted during its heuristic callback.");
        }
        const auto& model = m_parent.parent();
        const double feasibility_tolerance = m_parent.get_tol_feasibility();
        std::vector<double> values(model.vars().size() + 1);
        for (const auto& var : model.vars()) {
            const double value = t_solution.get(var);
            if (!std::isfinite(value) ||
                (!is_neg_inf(model.get_var_lb(var)) && value < model.get_var_lb(var) - feasibility_tolerance) ||
                (!is_pos_inf(model.get_var_ub(var)) && value > model.get_var_ub(var) + feasibility_tolerance) ||
                (model.get_var_type(var) != Continuous && !is_integer(value, m_parent.get_tol_integer()))) {
                throw Exception("GLPK heuristic solution violates a variable bound or integrality.");
            }
            values[m_parent.lazy(var).impl()] = value;
        }
        for (const auto& ctr : model.ctrs()) {
            double activity = 0.;
            for (const auto& [var, coefficient] : model.get_ctr_row(ctr)) {
                activity += coefficient * values[m_parent.lazy(var).impl()];
            }
            if (!is(activity, model.get_ctr_type(ctr), model.get_ctr_rhs(ctr), feasibility_tolerance)) {
                throw Exception("GLPK heuristic solution violates a model constraint.");
            }
        }
        Optimizers::GLPK::get_dynamic_lib().glp_ios_heur_sol(m_tree, values.data());
    }

    [[nodiscard]] PrimalPoint primal_solution() const override {
        if (m_reason != GLP_IROWGEN && m_reason != GLP_IHEUR && m_reason != GLP_ICUTGEN) {
            throw Exception("GLPK node solution is not available in this callback context.");
        }
        auto& lib = Optimizers::GLPK::get_dynamic_lib();
        auto* problem = lib.glp_ios_get_prob(m_tree);
        PrimalPoint result;
        result.set_status(Optimal);
        result.set_reason(Proved);
        result.set_objective_value(lib.glp_get_obj_val(problem));
        for (const auto& var : m_parent.parent().vars()) {
            result.set(var, lib.glp_get_col_prim(problem, m_parent.lazy(var).impl()));
        }
        return result;
    }

    [[nodiscard]] double best_obj() const override {
        auto& lib = Optimizers::GLPK::get_dynamic_lib();
        auto* problem = lib.glp_ios_get_prob(m_tree);
        if (lib.glp_mip_status(problem) != GLP_FEAS && lib.glp_mip_status(problem) != GLP_OPT) {
            return Inf;
        }
        return lib.glp_mip_obj_val(problem);
    }

    [[nodiscard]] double best_bound() const override {
        auto& lib = Optimizers::GLPK::get_dynamic_lib();
        const int node = lib.glp_ios_best_node(m_tree);
        if (node == 0) { return -Inf; }
        return lib.glp_ios_node_bound(m_tree, node);
    }

    [[nodiscard]] unsigned int node_count() const override {
        int total = 0;
        Optimizers::GLPK::get_dynamic_lib().glp_ios_tree_size(m_tree, nullptr, nullptr, &total);
        return static_cast<unsigned int>(total);
    }
};

idol::Optimizers::GLPK::GLPK(const Model &t_model, bool t_continuous_relaxation)
    : OptimizerWithLazyUpdates(t_model),
      m_continuous_relaxation(t_continuous_relaxation) {

    auto& lib = get_dynamic_lib();

    m_model = lib.glp_create_prob();

    lib.glp_init_smcp(&m_simplex_parameters);
    m_simplex_parameters.presolve = GLP_OFF;

    lib.glp_init_iocp(&m_mip_parameters);
    m_mip_parameters.cb_func = interruption_callback;
    m_mip_parameters.cb_info = this;

}

idol::Optimizers::GLPK::~GLPK() = default;

void idol::Optimizers::GLPK::add_callback(Callback* t_callback) {
    if (!m_callback) { m_callback = std::make_unique<GLPKCallbackI>(*this); }
    m_callback->add_callback(t_callback);
}

void idol::Optimizers::GLPK::interruption_callback(glp_tree* t_tree, void* t_user) {
    auto* optimizer = static_cast<GLPK*>(t_user);
    if (optimizer->is_terminated()) {
        get_dynamic_lib().glp_ios_terminate(t_tree);
        return;
    }
    if (!optimizer->m_callback) { return; }
    try {
        optimizer->m_callback->call(t_tree);
    } catch (...) {
        optimizer->m_callback_error = std::current_exception();
        get_dynamic_lib().glp_ios_terminate(t_tree);
    }
}

void idol::Optimizers::GLPK::terminate() {
    if (m_continuous_relaxation || get_dynamic_lib().glp_get_num_int(m_model) == 0)
        throw Exception("GLPK simplex does not support asynchronous interruption.");
    OptimizerWithLazyUpdates<int, int, int, int>::terminate();
}

void idol::Optimizers::GLPK::set_tol_mip_relative_gap(double t_tol_mip_relative_gap) {
    OptimizerWithLazyUpdates<int, int, int, int>::set_tol_mip_relative_gap(t_tol_mip_relative_gap);
    m_mip_parameters.mip_gap = t_tol_mip_relative_gap;
}

void idol::Optimizers::GLPK::set_tol_mip_absolute_gap(double t_mip_tol_absolute_gap) {
    OptimizerWithLazyUpdates<int, int, int, int>::set_tol_mip_absolute_gap(t_mip_tol_absolute_gap);
    m_mip_parameters.tol_obj = t_mip_tol_absolute_gap;
}

void idol::Optimizers::GLPK::set_tol_feasibility(double t_tol_feasibility) {
    OptimizerWithLazyUpdates<int, int, int, int>::set_tol_feasibility(t_tol_feasibility);
    m_simplex_parameters.tol_bnd = t_tol_feasibility;
}

void idol::Optimizers::GLPK::set_tol_integer(double t_tol_integer) {
    OptimizerWithLazyUpdates<int, int, int, int>::set_tol_integer(t_tol_integer);
    m_mip_parameters.tol_int = t_tol_integer;
}

std::string idol::Optimizers::GLPK::DynamicLib::find_library() {

    // 1. Environment variable override
    if (const char* env = std::getenv("IDOL_GLPK_PATH")) {
        std::string path(env);
        if (std::filesystem::exists(path)) {
            return path;
        }
        std::cerr << "WARNING: IDOL_GLPK_PATH is set, but the file does not exists: " << path << std::endl;
    }

    // 2. Standard locations (macOS + Linux)
    const std::vector<std::string> candidates = {

        // ---- macOS (Homebrew) ----
        "/opt/homebrew/opt/glpk/lib/libglpk.dylib",   // Apple Silicon
        "/usr/local/opt/glpk/lib/libglpk.dylib",     // Intel mac
        "/opt/homebrew/lib/libglpk.dylib",
        "/usr/local/lib/libglpk.dylib",

        // ---- Linux ----
        "/usr/lib/libglpk.so",
        "/usr/lib64/libglpk.so",
        "/usr/local/lib/libglpk.so",
        "/usr/local/lib64/libglpk.so",
        "/lib/x86_64-linux-gnu/libglpk.so",
        "/usr/lib/x86_64-linux-gnu/libglpk.so",

        // ---- Fallback (let loader resolve) ----
        "libglpk.dylib",
        "libglpk.so"
    };

    for (const auto& path : candidates) {
        if (std::filesystem::exists(path)) {
            return path;
        }
    }

    return "";
}

idol::Optimizers::GLPK::DynamicLib::DynamicLib() {

    const auto glpk_path = find_library();

    if (glpk_path.empty()) {
        return;
    }

    m_handle = dlopen(glpk_path.c_str(), RTLD_LAZY);

    if (!m_handle) {
        return;
    }

    GLPK_SYM_LOAD(glp_init_smcp);
    GLPK_SYM_LOAD(glp_init_iocp);
    GLPK_SYM_LOAD(glp_create_prob);
    GLPK_SYM_LOAD(glp_delete_prob);
    GLPK_SYM_LOAD(glp_simplex);
    GLPK_SYM_LOAD(glp_intopt);
    GLPK_SYM_LOAD(glp_ios_terminate);
    GLPK_SYM_LOAD(glp_ios_reason);
    GLPK_SYM_LOAD(glp_ios_get_prob);
    GLPK_SYM_LOAD(glp_ios_tree_size);
    GLPK_SYM_LOAD(glp_ios_best_node);
    GLPK_SYM_LOAD(glp_ios_node_bound);
    GLPK_SYM_LOAD(glp_ios_add_row);
    GLPK_SYM_LOAD(glp_ios_heur_sol);
    GLPK_SYM_LOAD(glp_add_rows);
    GLPK_SYM_LOAD(glp_add_cols);
    GLPK_SYM_LOAD(glp_set_row_bnds);
    GLPK_SYM_LOAD(glp_set_col_bnds);
    GLPK_SYM_LOAD(glp_set_col_kind);
    GLPK_SYM_LOAD(glp_set_obj_coef);
    GLPK_SYM_LOAD(glp_get_num_rows);
    GLPK_SYM_LOAD(glp_get_num_cols);
    GLPK_SYM_LOAD(glp_get_col_prim);
    GLPK_SYM_LOAD(glp_get_col_dual);
    GLPK_SYM_LOAD(glp_get_row_dual);
    GLPK_SYM_LOAD(glp_set_col_name);
    GLPK_SYM_LOAD(glp_set_row_name);
    GLPK_SYM_LOAD(glp_set_mat_col);
    GLPK_SYM_LOAD(glp_set_mat_row);
    GLPK_SYM_LOAD(glp_set_obj_dir);
    GLPK_SYM_LOAD(glp_get_col_stat);
    GLPK_SYM_LOAD(glp_std_basis);
    GLPK_SYM_LOAD(glp_get_num_int);
    GLPK_SYM_LOAD(glp_get_status);
    GLPK_SYM_LOAD(glp_get_row_stat);
    GLPK_SYM_LOAD(glp_del_cols);
    GLPK_SYM_LOAD(glp_del_rows);
    GLPK_SYM_LOAD(glp_set_col_stat);
    GLPK_SYM_LOAD(glp_set_row_stat);
    GLPK_SYM_LOAD(glp_mip_col_val);
    GLPK_SYM_LOAD(glp_get_col_lb);
    GLPK_SYM_LOAD(glp_get_col_ub);
    GLPK_SYM_LOAD(glp_get_obj_coef);
    GLPK_SYM_LOAD(glp_get_col_kind);
    GLPK_SYM_LOAD(glp_get_col_name);
    GLPK_SYM_LOAD(glp_get_row_ub);
    GLPK_SYM_LOAD(glp_get_row_lb);
    GLPK_SYM_LOAD(glp_get_row_name);
    GLPK_SYM_LOAD(glp_get_mat_row);
    GLPK_SYM_LOAD(glp_read_lp);
    GLPK_SYM_LOAD(glp_read_mps);
    GLPK_SYM_LOAD(glp_get_obj_val);
    GLPK_SYM_LOAD(glp_mip_status);
    GLPK_SYM_LOAD(glp_mip_obj_val);
    GLPK_SYM_LOAD(glp_get_row_type);
    GLPK_SYM_LOAD(glp_get_obj_dir);
    GLPK_SYM_LOAD(glp_write_lp);
    GLPK_SYM_LOAD(glp_version);

}

idol::Optimizers::GLPK::DynamicLib::~DynamicLib() {
    if (m_handle) {
        dlclose(m_handle);
    }
}

idol::Optimizers::GLPK::DynamicLib& idol::Optimizers::GLPK::get_dynamic_lib(bool t_throw_on_fail) {
    if (!m_dynamic_lib) {
        m_dynamic_lib = std::make_unique<DynamicLib>();
    }
    if (t_throw_on_fail && !m_dynamic_lib->is_available()) {
        throw Exception("GLPK library is not available");
    }
    return *m_dynamic_lib;
}

void idol::Optimizers::GLPK::hook_build() {

    get_dynamic_lib().glp_set_obj_dir(m_model, GLP_MIN);
    set_objective_as_updated();
    set_rhs_as_updated();

}

void idol::Optimizers::GLPK::hook_write(const std::string &t_name) {
    auto& lib = get_dynamic_lib();
    lib.glp_write_lp(m_model, nullptr, t_name.c_str());
}

void idol::Optimizers::GLPK::set_var_attr(int t_index, int t_type, double t_lb, double t_ub, double t_obj) {

    auto& lib = get_dynamic_lib();

    const bool has_lb = !is_neg_inf(t_lb);
    const bool has_ub = !is_pos_inf(t_ub);

    // Set obj
    lib.glp_set_obj_coef(m_model, t_index, t_obj);

    // Set type
    if (m_continuous_relaxation || t_type == Continuous) {
        lib.glp_set_col_kind(m_model, t_index, GLP_CV);
    } else if (t_type == Binary) {
        lib.glp_set_col_kind(m_model, t_index, GLP_BV);
    } else if (t_type == Integer) {
        lib.glp_set_col_kind(m_model, t_index, GLP_IV);
    } else {
        throw std::runtime_error("Unknown variable type.");
    }

    // Set bounds
    if (has_lb && has_ub) {
        if (equals(t_lb, t_ub, get_tol_integer())) {
            lib.glp_set_col_bnds(m_model, t_index, GLP_FX, t_lb, t_ub);
        } else {
            lib.glp_set_col_bnds(m_model, t_index, GLP_DB, t_lb, t_ub);
        }
    } else if (has_lb) {
        lib.glp_set_col_bnds(m_model, t_index, GLP_LO, t_lb, 0.);
    } else if (has_ub) {
        lib.glp_set_col_bnds(m_model, t_index, GLP_UP, 0., t_ub);
    } else {
        lib.glp_set_col_bnds(m_model, t_index, GLP_FR, 0., 0.);
    }

}

int idol::Optimizers::GLPK::hook_add(const Var &t_var, bool t_add_column) {

    auto& lib = get_dynamic_lib();

    int index;
    if (m_deleted_variables.empty()) {
        index = (int) lib.glp_get_num_cols(m_model) + 1;
        lib.glp_add_cols(m_model, 1);
    } else {
        index = m_deleted_variables.top();
        m_deleted_variables.pop();
    }

    const double lb = parent().get_var_lb(t_var);
    const double ub = parent().get_var_ub(t_var);
    const auto& column = parent().get_var_column(t_var);
    const double obj = parent().get_var_obj(t_var);
    const auto type = parent().get_var_type(t_var);

    set_var_attr(index, type, lb, ub, obj);

    lib.glp_set_col_name(m_model, index, t_var.name().c_str());

    if (t_add_column) {

        auto n = (int) column.size();
        auto* coefficients = new double[n+1];
        auto* indices = new int[n+1];

        int i = 1;
        for (const auto& [ctr, constant] : column) {
            if (!has_lazy(ctr)) { // if the constraint has no lazy, it will be created right after
                --n;
                continue;
            }
            indices[i] = lazy(ctr).impl();
            coefficients[i] = constant;
            ++i;
        }

        lib.glp_set_mat_col(m_model, index, n, indices, coefficients);

        delete[] indices;
        delete[] coefficients;

    }

    return index;
}

void idol::Optimizers::GLPK::set_ctr_attr(int t_index, int t_type, double t_rhs) {

    auto& lib = get_dynamic_lib();

    switch (t_type) {
        case LessOrEqual: lib.glp_set_row_bnds(m_model, t_index, GLP_UP, 0., t_rhs); break;
        case GreaterOrEqual: lib.glp_set_row_bnds(m_model, t_index, GLP_LO, t_rhs, 0.); break;
        case Equal: lib.glp_set_row_bnds(m_model, t_index, GLP_FX, t_rhs, 0.); break;
        default: throw std::runtime_error("Unknown constraint type.");
    }

}

int idol::Optimizers::GLPK::hook_add(const Ctr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    int index;
    if (m_deleted_constraints.empty()) {
        index = (int) lib.glp_get_num_rows(m_model) + 1;
        lib.glp_add_rows(m_model, 1);
    } else {
        index = m_deleted_constraints.top();
        m_deleted_constraints.pop();
    }

    const auto& row = parent().get_ctr_row(t_ctr);
    const double rhs = parent().get_ctr_rhs(t_ctr);
    const auto type = parent().get_ctr_type(t_ctr);

    set_ctr_attr(index, type, rhs);

    lib.glp_set_row_name(m_model, index, t_ctr.name().c_str());

    auto n = (int) row.size();
    auto* coefficients = new double[n+1];
    auto* indices = new int[n+1];

    int i = 1;
    for (const auto& [var, constant] : row) {
        if (!has_lazy(var)) { // if the variable has no lazy, it will be created right after, with its column
            --n;
            continue;
        }
        indices[i] = lazy(var).impl();
        coefficients[i] = constant;
        ++i;
    }

    lib.glp_set_mat_row(m_model, index, n, indices, coefficients);

    delete[] indices;
    delete[] coefficients;

    return index;
}

void idol::Optimizers::GLPK::hook_update_matrix(const Ctr &t_ctr, const Var &t_var, double t_constant) {

    auto& lib = get_dynamic_lib();
    const auto& row = parent().get_ctr_row(t_ctr);

    std::vector<int> indices;
    std::vector<double> coefficients;
    indices.reserve(row.size() + 2);
    coefficients.reserve(row.size() + 2);

    indices.push_back(0);
    coefficients.push_back(0);

    if (row.empty()) {
        indices.push_back(lazy(t_var).impl());
        coefficients.push_back(t_constant);
    } else {
        bool inserted = false;
        for (const auto& [var, constant] : row) {

            /*
            if (var.id() == t_var.id()) {
                indices.push_back(lazy(var).impl());
                coefficients.push_back(constant);
                inserted = true;
                continue;
            }

            if (!inserted && lazy(var).impl() > lazy(t_var).impl()) {
                indices.push_back(lazy(var).impl());
                coefficients.push_back(constant);
                inserted = true;
            }
            */

            indices.push_back(lazy(var).impl());
            coefficients.push_back(constant);
        }
    }

    lib.glp_set_mat_row(m_model, lazy(t_ctr).impl(), (int) indices.size() - 1, indices.data(), coefficients.data());

}

void idol::Optimizers::GLPK::hook_update() {

}

void idol::Optimizers::GLPK::hook_update(const Var &t_var) {

    const auto& model = parent();
    auto& impl = lazy(t_var).impl();
    const double lb = model.get_var_lb(t_var);
    const double ub = model.get_var_ub(t_var);
    const int type = model.get_var_type(t_var);
    const double obj = model.get_var_obj(t_var);

    set_var_attr(impl, type, lb, ub, obj);

}

void idol::Optimizers::GLPK::hook_update(const Ctr &t_ctr) {

    const auto& model = parent();
    auto& impl = lazy(t_ctr).impl();
    const auto& rhs = model.get_ctr_rhs(t_ctr);
    const auto type = model.get_ctr_type(t_ctr);

    set_ctr_attr(impl, type, rhs);

}

void idol::Optimizers::GLPK::hook_update_objective() {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    for (const auto& var : model.vars()) {
        const double obj = model.get_var_obj(var);
        lib.glp_set_obj_coef(m_model, lazy(var).impl(), obj);
    }

}

void idol::Optimizers::GLPK::hook_update_rhs() {
    throw Exception("Not implemented.");
}

void idol::Optimizers::GLPK::hook_remove(const Var &t_var) {

    auto& lib = get_dynamic_lib();
    const int index = lazy(t_var).impl();

    if (lib.glp_get_col_stat(m_model, index) != GLP_NF) {
        m_rebuild_basis = true;
    }

    lib.glp_set_obj_coef(m_model, index, 0.);
    lib.glp_set_mat_col(m_model, index, 0, NULL, NULL);
    lib.glp_set_col_name(m_model, index, ("_removed_" + t_var.name()).c_str());
    lib.glp_set_col_bnds(m_model, index, GLP_FX, 0., 0.);
    m_deleted_variables.push(index);

}

void idol::Optimizers::GLPK::hook_remove(const Ctr &t_ctr) {

    auto& lib = get_dynamic_lib();
    const int index = lazy(t_ctr).impl();

    if (lib.glp_get_row_stat(m_model, index) != GLP_NF) {
        m_rebuild_basis = true;
    }

    lib.glp_set_row_bnds(m_model, index, GLP_FX, 0., 0.);
    lib.glp_set_mat_row(m_model, index, 0, NULL, NULL);
    lib.glp_set_row_name(m_model, index, ("_removed_" + t_ctr.name()).c_str());
    m_deleted_constraints.push(index);

}

void idol::Optimizers::GLPK::hook_optimize() {

    auto& lib = get_dynamic_lib();
    m_callback_error = nullptr;
    if (m_callback) { m_callback->reset(); }
    m_solved_as_mip = false;
    m_unbounded_ray.reset();
    m_farkas_certificate.reset();

    if (m_solution_status == Unbounded) {
        m_rebuild_basis = true;
    }

    if (m_rebuild_basis) {
        lib.glp_std_basis(m_model);
        m_rebuild_basis = false;
    }

    int result = lib.glp_simplex(m_model, &m_simplex_parameters);

    if (result == GLP_ESING || result == GLP_EBADB || result == GLP_ECOND) {
        lib.glp_std_basis(m_model);
        result = lib.glp_simplex(m_model, &m_simplex_parameters);
    }

    save_simplex_solution_status(result);

    if (get_param_infeasible_or_unbounded_info()) {

        if (m_solution_status == Infeasible) {
            compute_farkas_certificate();
            return;
        }

        if (m_solution_status == Unbounded) {
            compute_unbounded_ray();
            return;
        }

    }

    if (lib.glp_get_num_int(m_model) > 0 && m_solution_status == Optimal) {

        if (m_callback && get_param_presolve() && has_explicit_presolve()) {
            throw Exception("GLPK callbacks require MIP presolve disabled; it may finish before callbacks run.");
        }

        if (is_terminated()) {
            m_solution_status = Unknown;
            m_solution_reason = Interrupted;
            return;
        }

        // Cuts and heuristics keep GLPK's defaults (glp_init_iocp): the cover cuts of GLPK 5.0 abort on some models.
        m_mip_parameters.presolve = !m_callback && get_param_presolve() ? GLP_ON : GLP_OFF;

        result = lib.glp_intopt(m_model, &m_mip_parameters);
        if (m_callback_error) { std::rethrow_exception(m_callback_error); }
        if (m_callback && result != GLP_ESTOP) { m_callback->verify_pending_cuts(); }
        m_solved_as_mip = true;

        save_milp_solution_status(result);

    }

}

void idol::Optimizers::GLPK::save_simplex_solution_status(int t_result) {

    auto& lib = get_dynamic_lib();
    int status = lib.glp_get_status(m_model);

    const auto limited_status = [&](SolutionReason t_reason) {
        m_solution_status = status == GLP_FEAS ? Feasible : Unknown;
        m_solution_reason = t_reason;
    };

    if (t_result == GLP_ETMLIM) { limited_status(TimeLimit); return; }
    if (t_result == GLP_EITLIM) { limited_status(IterLimit); return; }
    if (t_result == GLP_EOBJLL || t_result == GLP_EOBJUL) { limited_status(ObjLimit); return; }
    if (t_result == GLP_ESTOP) { limited_status(Interrupted); return; }
    if (t_result != 0 && t_result != GLP_ENOPFS && t_result != GLP_ENODFS) {
        limited_status(Numerical);
        return;
    }

    if (status == GLP_UNDEF) { m_solution_status = Unknown; m_solution_reason = NotSpecified; return; }

    if (status == GLP_OPT) {
        m_solution_status = Optimal;
        m_solution_reason = Proved;
        return;
    }

    if (status == GLP_FEAS) {
        m_solution_status = Feasible;
        m_solution_reason = NotSpecified;
        return;
    }

    if (status == GLP_INFEAS) {
        m_solution_status = Unknown;
        m_solution_reason = NotSpecified;
        return;
    }

    if (status == GLP_NOFEAS) {
        m_solution_status = Infeasible;
        m_solution_reason = Proved;
        return;
    }

    if (status == GLP_UNBND) {
        m_solution_status = Unbounded;
        m_solution_reason = Proved;
        return;
    }

    throw Exception("GLPK: Unhandled solution status: " + std::to_string(status));

}

void idol::Optimizers::GLPK::compute_farkas_certificate() {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    std::list<std::pair<int, int>> basis_rows;
    std::list<std::pair<int, int>> basis_cols;
    for (const auto& ctr : model.ctrs()) {
        int index = lazy(ctr).impl();
        int status = lib.glp_get_row_stat(m_model, index);
        basis_rows.emplace_back(index, status);
    }
    for (const auto& var : model.vars()) {
        int index = lazy(var).impl();
        int status = lib.glp_get_col_stat(m_model, index);
        basis_cols.emplace_back(index, status);
    }

    std::vector<int> artificial_variables;
    artificial_variables.reserve(2 * model.ctrs().size() + 1);
    artificial_variables.emplace_back(0);

    auto* minus_one = new double[2]; minus_one[1] = -1.;
    auto* plus_one = new double[2]; plus_one[1] = 1.;

    // Add artificial variables
    for (const auto& ctr : model.ctrs()) {

        auto* index = new int[2];
        index[1] = lazy(ctr).impl();
        const auto type = model.get_ctr_type(ctr);

        if (type == LessOrEqual) {
            int art_var_index = lib.glp_add_cols(m_model, 1);
            lib.glp_set_mat_col(m_model, art_var_index, 1, index, minus_one);
            lib.glp_set_obj_coef(m_model, art_var_index, 1);
            lib.glp_set_col_bnds(m_model, art_var_index, GLP_LO, 0., 0.);
            artificial_variables.emplace_back(art_var_index);
        } else if (type == GreaterOrEqual) {
            int art_var_index = lib.glp_add_cols(m_model, 1);
            lib.glp_set_mat_col(m_model, art_var_index, 1, index, plus_one);
            lib.glp_set_obj_coef(m_model, art_var_index, 1);
            lib.glp_set_col_bnds(m_model, art_var_index, GLP_LO, 0., 0.);
            artificial_variables.emplace_back(art_var_index);
        } else {
            int art_var_index = lib.glp_add_cols(m_model, 2);
            lib.glp_set_mat_col(m_model, art_var_index, 1, index, minus_one);
            lib.glp_set_obj_coef(m_model, art_var_index, 1);
            lib.glp_set_col_bnds(m_model, art_var_index, GLP_LO, 0., 0.);
            lib.glp_set_mat_col(m_model, art_var_index + 1, 1, index, plus_one);
            lib.glp_set_obj_coef(m_model, art_var_index + 1, 1);
            lib.glp_set_col_bnds(m_model, art_var_index + 1, GLP_LO, 0., 0.);
            artificial_variables.emplace_back(art_var_index);
            artificial_variables.emplace_back(art_var_index + 1);
        }

        delete[] index;

    }

    delete[] minus_one;
    delete[] plus_one;

    // Set original variables' objective coefficient to zero
    for (const auto& var : model.vars()) {
        lib.glp_set_obj_coef(m_model, lazy(var).impl(), 0.);
    }

    // Solve feasible model
    lib.glp_simplex(m_model, &m_simplex_parameters);

    // Save dual values as Farkas certificate
    m_farkas_certificate = DualPoint();
    double objective_value = model.get_obj_expr().affine().constant();
    for (const auto& ctr : model.ctrs()) {
        const double dual = lib.glp_get_row_dual(m_model, lazy(ctr).impl());
        m_farkas_certificate->set(ctr, dual);
        objective_value += dual * model.get_ctr_rhs(ctr);
    }
    m_farkas_certificate->set_objective_value(objective_value);

    // Remove added variables
    lib.glp_del_cols(m_model, (int) artificial_variables.size() - 1, artificial_variables.data());

    // Restore objective function
    for (const auto& var : model.vars()) {
        lib.glp_set_obj_coef(m_model, lazy(var).impl(), model.get_var_obj(var));
    }

    // Restore basis
    for (const auto& [index, status] : basis_rows) {
        lib.glp_set_row_stat(m_model, index, status);
    }
    for (const auto& [index, status] : basis_cols) {
        lib.glp_set_col_stat(m_model, index, status);
    }

}

void idol::Optimizers::GLPK::compute_unbounded_ray() {

    auto& lib = get_dynamic_lib();
    const auto& model = parent();

    // Set model RHS to zero
    for (const auto& var : model.vars()) {

        const int index = lazy(var).impl();
        const double lb = model.get_var_lb(var);
        const double ub = model.get_var_ub(var);
        const bool has_lb = !is_neg_inf(lb);
        const bool has_ub = !is_pos_inf(ub);

        if (has_lb && has_ub) {
            lib.glp_set_col_bnds(m_model, index, GLP_DB, lb, ub);
        } else if (has_lb) {
            lib.glp_set_col_bnds(m_model, index, GLP_LO, lb, 0.);
        } else if (has_ub) {
            lib.glp_set_col_bnds(m_model, index, GLP_UP, 0., ub);
        } else {
            lib.glp_set_col_bnds(m_model, index, GLP_FR, 0., 0.);
        }

    }

    for (const auto& ctr : model.ctrs()) {
        const int index = lazy(ctr).impl();
        const auto type = model.get_ctr_type(ctr);
        set_ctr_attr(index, type, 0.);
    }

    // Create absolute value variables
    const auto n_variables = lib.glp_get_num_cols(m_model);
    const auto n_constraints = lib.glp_get_num_rows(m_model);
    lib.glp_add_cols(m_model, n_variables);
    lib.glp_add_rows(m_model, 2 * n_variables + 1);

    for (int j = 1 ; j <= n_variables ; ++j) {

        std::vector<int> indices { 0, j, n_variables + j };

        std::vector<double> coefficients { 0, 1, -1 };
        lib.glp_set_row_bnds(m_model, n_constraints + j, GLP_UP, 0., 0.);
        lib.glp_set_mat_row(m_model, n_constraints + j, 2, indices.data(), coefficients.data());

        coefficients = { 0, -1, -1 };
        lib.glp_set_row_bnds(m_model, n_constraints + n_variables + j, GLP_UP, 0., 0.);
        lib.glp_set_mat_row(m_model, n_constraints + n_variables + j, 2, indices.data(), coefficients.data());

        set_var_attr(n_variables + j, Continuous, 0., 1., 0.);

    }

    // Create l1-norm
    std::vector<int> indices;
    indices.reserve(n_variables + 1);
    indices.emplace_back(0);

    std::vector<double> coefficients;
    coefficients.reserve(n_variables + 1);
    coefficients.emplace_back(0);

    for (int j = 1 ; j <= n_variables ; ++j) {
        indices.emplace_back(n_variables + j);
        coefficients.emplace_back(1);
    }
    lib.glp_set_row_bnds(m_model, n_constraints + 2 * n_variables + 1, GLP_UP, 0., 1.);
    lib.glp_set_mat_row(m_model, n_constraints + 2 * n_variables + 1, n_variables, indices.data(), coefficients.data());

    lib.glp_std_basis(m_model);
    lib.glp_simplex(m_model, &m_simplex_parameters);

    // Save ray
    m_unbounded_ray = PrimalPoint();
    const double objective_value = model.get_obj_expr().affine().constant() + lib.glp_get_obj_val(m_model);
    m_unbounded_ray->set_objective_value(objective_value);
    for (const auto& var : model.vars()) {
        const double value = lib.glp_get_col_prim(m_model, lazy(var).impl());
        m_unbounded_ray->set(var, value);
    }

    // Restore model

    // Remove created variables
    lib.glp_del_cols(m_model, n_variables, indices.data());

    // Remove created rows
    std::vector<int> created_rows;
    created_rows.reserve(2 * n_variables + 2);
    created_rows.emplace_back(0);
    for (int j = 1 ; j <= n_variables ; ++j) {
        created_rows.emplace_back(n_constraints + j);
        created_rows.emplace_back(n_constraints + n_variables + j);
    }
    created_rows.emplace_back(n_constraints + 2 * n_variables + 1);
    lib.glp_del_rows(m_model, (int) created_rows.size() - 1, created_rows.data());

    // Restore variables bounds
    for (const auto& var : model.vars()) {
        const int index = lazy(var).impl();
        const int type = model.get_var_type(var);
        const double lb = model.get_var_lb(var);
        const double ub = model.get_var_ub(var);
        const double obj = model.get_var_obj(var);
        set_var_attr(index, type, lb, ub, obj);
    }

    // Restore RHS
    for (const auto& ctr : model.ctrs()) {
        const int index = lazy(ctr).impl();
        const int type = model.get_ctr_type(ctr);
        const double rhs = model.get_ctr_rhs(ctr);
        set_ctr_attr(index, type, rhs);
    }

}

void idol::Optimizers::GLPK::save_milp_solution_status(int t_result) {

    auto& lib = get_dynamic_lib();
    int status = lib.glp_mip_status(m_model);

    const auto limited_status = [&](SolutionReason t_reason) {
        m_solution_status = status == GLP_FEAS ? Feasible : Unknown;
        m_solution_reason = t_reason;
    };

    if (t_result == GLP_ETMLIM) { limited_status(TimeLimit); return; }
    if (t_result == GLP_ESTOP) { limited_status(Interrupted); return; }
    if (t_result == GLP_EMIPGAP) { limited_status(ObjLimit); return; }
    if (t_result != 0 && t_result != GLP_ENOPFS) {
        limited_status(Numerical);
        return;
    }

    if (status == GLP_UNDEF) { m_solution_status = Unknown; m_solution_reason = NotSpecified; return; }

    if (status == GLP_OPT) {
        m_solution_status = Optimal;
        m_solution_reason = Proved;
        return;
    }

    if (status == GLP_FEAS) {
        m_solution_status = Feasible;
        m_solution_reason = NotSpecified;
        return;
    }

    if (status == GLP_NOFEAS) {
        m_solution_status = Infeasible;
        m_solution_reason = Proved;
        return;
    }

    throw Exception("GLPK: Unhandled solution status: " + std::to_string(status));

}

void idol::Optimizers::GLPK::set_param_time_limit(double t_time_limit) {

    const int value = (int) std::min<double>(std::numeric_limits<int>::max(), std::ceil(t_time_limit) * 1000);
    m_simplex_parameters.tm_lim = value;
    m_mip_parameters.tm_lim = value;

    Optimizer::set_param_time_limit(t_time_limit);
}

void idol::Optimizers::GLPK::set_param_best_obj_stop(double t_best_obj_stop) {
    m_simplex_parameters.obj_ul = t_best_obj_stop;
    Optimizer::set_param_best_obj_stop(t_best_obj_stop);
}

void idol::Optimizers::GLPK::set_param_best_bound_stop(double t_best_bound_stop) {
    m_simplex_parameters.obj_ll = t_best_bound_stop;
    Optimizer::set_param_best_bound_stop(t_best_bound_stop);
}

void idol::Optimizers::GLPK::set_param_presolve(bool t_value) {
    m_mip_parameters.presolve = t_value ? GLP_ON : GLP_OFF;
    Optimizer::set_param_presolve(t_value);
}

idol::SolutionStatus idol::Optimizers::GLPK::get_status() const {
    return m_solution_status;
}

idol::SolutionReason idol::Optimizers::GLPK::get_reason() const {
    return m_solution_reason;
}

double idol::Optimizers::GLPK::get_best_obj() const {
    if (m_solution_status == Unbounded) { return -Inf; }
    if (m_solution_status == Infeasible || m_solution_status == InfOrUnbnd ||
        m_solution_status == Unknown || m_solution_status == Loaded) { return +Inf; }
    const double constant_term = parent().get_obj_expr().affine().constant();
    auto& lib = get_dynamic_lib();
    return constant_term + (m_solved_as_mip ? lib.glp_mip_obj_val(m_model) : lib.glp_get_obj_val(m_model));
}

double idol::Optimizers::GLPK::get_best_bound() const {
    if (m_solution_status == Optimal || m_solution_status == Infeasible || m_solution_status == Unbounded) {
        return get_best_obj();
    }
    return -Inf;
}

double idol::Optimizers::GLPK::get_var_primal(const Var &t_var) const {
    if (m_solution_status != Feasible && m_solution_status != Optimal) {
        throw Exception("Primal solution not available.");
    }
    auto& lib = get_dynamic_lib();
    const int impl = lazy(t_var).impl();
    return m_solved_as_mip ? lib.glp_mip_col_val(m_model, impl) : lib.glp_get_col_prim(m_model, impl);
}

double idol::Optimizers::GLPK::get_var_ray(const Var &t_var) const {

    if (!m_unbounded_ray.has_value()) {
        throw Exception("Ray not available.");
    }

    return m_unbounded_ray->get(t_var);
}

double idol::Optimizers::GLPK::get_ctr_dual(const Ctr &t_ctr) const {
    if (m_solution_status != Feasible && m_solution_status != Optimal) {
        throw Exception("Primal solution not available.");
    }
    auto& lib = get_dynamic_lib();
    const auto &impl = lazy(t_ctr).impl();
    return lib.glp_get_row_dual(m_model, impl);
}

double idol::Optimizers::GLPK::get_ctr_farkas(const Ctr &t_ctr) const {
    if (!m_farkas_certificate.has_value()) {
        throw Exception("Farkas certificate not available.");
    }

    return m_farkas_certificate->get(t_ctr);
}

double idol::Optimizers::GLPK::get_relative_gap() const {
    return relative_gap(get_best_bound(), get_best_obj());
}

double idol::Optimizers::GLPK::get_absolute_gap() const {
    return absolute_gap(get_best_bound(), get_best_obj());
}

unsigned int idol::Optimizers::GLPK::get_n_solutions() const {
    const auto status = get_status();
    return status == Optimal || status == Feasible;
}

unsigned int idol::Optimizers::GLPK::get_solution_index() const {
    return 0;
}

void idol::Optimizers::GLPK::set_solution_index(unsigned int t_index) {
    if (t_index != 0) {
        throw Exception("Solution index out of bounds");
    }
}

idol::Model idol::Optimizers::GLPK::read_from_file(idol::Env &t_env, const std::string &t_filename) {

    const unsigned int size = t_filename.size();
    SilentMode silent_mode(true);

    if (size >= 3 && (t_filename.substr(size - 3) == ".lp") || t_filename.substr(size - 6) == ".lp.gz") {
        return read_from_lp_file(t_env, t_filename);
    }

    if (size >= 3 && (t_filename.substr(size - 4) == ".mps") || t_filename.substr(size - 7) == ".mps.gz") {
        return read_from_mps_file(t_env, t_filename);
    }

    throw Exception("Could not infer file type from file extension.");
}

bool idol::Optimizers::GLPK::is_available() {
    auto& lib = get_dynamic_lib(false);
    return lib.is_available();
}

std::string idol::Optimizers::GLPK::get_version() {
    auto& lib = get_dynamic_lib();
    return lib.glp_version();
}

idol::Model idol::Optimizers::GLPK::read_from_glpk(idol::Env &t_env, glp_prob *t_model) {

    auto &lib = get_dynamic_lib();
    const int n_variables = lib.glp_get_num_cols(t_model);
    const int n_constraints = lib.glp_get_num_rows(t_model);

    std::cout << "HERE: " << n_variables << std::endl;

    Model result(t_env);

    Finally on_terminate([&]() { lib.glp_delete_prob(t_model); });

    for (int j = 1 ; j <= n_variables ; ++j) {

        const double lb = lib.glp_get_col_lb(t_model, j);
        const double ub = lib.glp_get_col_ub(t_model, j);
        const double obj = lib.glp_get_obj_coef(t_model, j);
        VarType type;
        switch (lib.glp_get_col_kind(t_model, j)) {
            case GLP_CV: type = Continuous; break;
            case GLP_IV: type = Integer; break;
            case GLP_BV: type = Binary; break;
            default: throw Exception("Unexpected variable type while parsing.");
        }

        const std::string name = lib.glp_get_col_name(t_model, j);
        result.add_var(lb, ub, type, obj, LinExpr<Ctr>(),name);
    }

    result.set_obj_const(lib.glp_get_obj_coef(t_model, 0));

    for (int i = 1 ; i <= n_constraints ; ++i) {

        const std::string name = lib.glp_get_row_name(t_model, i);
        const int nz = lib.glp_get_mat_row(t_model, i, NULL, NULL);

        auto* indices = new int[nz+1];
        auto* coefficients = new double[nz+1];
        lib.glp_get_mat_row(t_model, i, indices, coefficients);

        LinExpr<Var> lhs;
        for (int k = 1 ; k <= nz ; ++k) {
            const unsigned int var_index = indices[k] - 1;
            const double coefficient = coefficients[k];
            lhs += coefficient * result.get_var_by_index(var_index);
        }

        const auto add_ctr_with_type = [&](CtrType t_type, double t_rhs) {
            result.add_ctr(std::move(lhs), t_type, t_rhs, name);
        };

        const auto glpk_type = lib.glp_get_row_type(t_model, i);
        switch (glpk_type) {
            case GLP_UP: {
                const double rhs = lib.glp_get_row_ub(t_model, i);
                add_ctr_with_type(LessOrEqual, rhs);
                break;
            }
            case GLP_LO: {
                const double rhs = lib.glp_get_row_lb(t_model, i);
                add_ctr_with_type(GreaterOrEqual, rhs);
                break;
            }
            case GLP_FX: {
                const double rhs = lib.glp_get_row_ub(t_model, i);
                add_ctr_with_type(Equal, rhs);
                break;
            }
            case GLP_DB: {
                const double ub = lib.glp_get_row_ub(t_model, i);
                add_ctr_with_type(LessOrEqual, ub);
                const double lb = lib.glp_get_row_lb(t_model, i);
                add_ctr_with_type(GreaterOrEqual, lb);
                break;
            }
            default: throw Exception("Unexpected constraint type while parsing.");
        }

        delete[] indices;
        delete[] coefficients;
    }

    if (lib.glp_get_obj_dir(t_model) == GLP_MAX) {
        result.set_obj_expr(-result.get_obj_expr());
    }

    return std::move(result);
}

idol::Model idol::Optimizers::GLPK::read_from_lp_file(idol::Env &t_env, const std::string &t_filename) {

    auto &lib = get_dynamic_lib();
    glp_prob* model = lib.glp_create_prob();
    auto result = lib.glp_read_lp(model,  NULL, t_filename.c_str());
    if (result != 0) {
        throw Exception("Could not parse LP file.");
    }
    return read_from_glpk(t_env, model);

}

idol::Model idol::Optimizers::GLPK::read_from_mps_file(idol::Env &t_env, const std::string &t_filename) {

    constexpr bool use_fixed_format = false;

    auto& lib = get_dynamic_lib();
    glp_prob *model = lib.glp_create_prob();
    auto result = lib.glp_read_mps(model, use_fixed_format ? GLP_MPS_DECK : GLP_MPS_FILE, NULL, t_filename.c_str());
    if (result != 0) {
        throw Exception("Could not parse MPS file.");
    }
    return read_from_glpk(t_env, model);
}

double idol::Optimizers::GLPK::get_var_reduced_cost(const idol::Var &t_var) const {
    if (m_solution_status != Feasible && m_solution_status != Optimal) {
        throw Exception("Primal solution not available.");
    }
    auto& lib = get_dynamic_lib();
    return lib.glp_get_col_dual(m_model, lazy(t_var).impl());
}

void idol::Optimizers::GLPK::set_param_logs(bool t_value) {
    Optimizer::set_param_logs(t_value);

    if (t_value) {
        m_simplex_parameters.msg_lev = GLP_MSG_ALL;
        m_mip_parameters.msg_lev = GLP_MSG_ALL;
    } else {
        m_simplex_parameters.msg_lev = GLP_MSG_OFF;
        m_mip_parameters.msg_lev = GLP_MSG_OFF;
    }

}

int idol::Optimizers::GLPK::hook_add(const idol::QCtr &t_ctr) {
    throw Exception("Adding quadratic constraints is not implemeted.");
}

void idol::Optimizers::GLPK::hook_remove(const idol::QCtr &t_ctr) {
    throw Exception("Removing quadratic constraints is not implemeted.");
}

int idol::Optimizers::GLPK::hook_add(const idol::SOSCtr &t_ctr) {
    throw Exception("SOS constraints are not supported by GLPK.");
}

void idol::Optimizers::GLPK::hook_remove(const idol::SOSCtr &t_ctr) {
    throw Exception("SOS constraints are not supported by GLPK.");
}

bool idol::Optimizers::GLPK::has_basis() const {
    return !m_solved_as_mip && m_solution_status != Loaded && m_solution_status != Unknown;
}

idol::Basis idol::Optimizers::GLPK::get_basis() const {

    if (!has_basis()) {
        throw Exception("No basis is available.");
    }

    auto& lib = get_dynamic_lib();

    Basis result;
    for (const auto& var : parent().vars()) {
        switch (lib.glp_get_col_stat(m_model, lazy(var).impl())) {
            case GLP_BS: result.variables.emplace(var, BasisStatus::Basic); break;
            case GLP_NU: result.variables.emplace(var, BasisStatus::AtUpper); break;
            case GLP_NF: result.variables.emplace(var, BasisStatus::Free); break;
            default: result.variables.emplace(var, BasisStatus::AtLower);
        }
    }
    for (const auto& ctr : parent().ctrs()) {
        const bool is_basic = lib.glp_get_row_stat(m_model, lazy(ctr).impl()) == GLP_BS;
        result.constraints.emplace(ctr, is_basic ? BasisStatus::Basic : Basis::tight_status(parent().get_ctr_type(ctr)));
    }
    return result;
}

void idol::Optimizers::GLPK::set_basis(const Basis& t_basis) {

    auto& lib = get_dynamic_lib();

    // Removed rows and columns stay in the problem, empty and fixed to zero: their rows are basic and their columns
    // non-basic, so that the basis remains square.
    for (int i = 1, n = lib.glp_get_num_rows(m_model) ; i <= n ; ++i) { lib.glp_set_row_stat(m_model, i, GLP_BS); }
    for (int j = 1, n = lib.glp_get_num_cols(m_model) ; j <= n ; ++j) { lib.glp_set_col_stat(m_model, j, GLP_NS); }

    for (const auto& var : parent().vars()) {
        const double lb = parent().get_var_lb(var);
        const double ub = parent().get_var_ub(var);
        int status = GLP_BS;
        switch (t_basis.status(var, lb, ub)) {
            case BasisStatus::Basic: status = GLP_BS; break;
            case BasisStatus::AtLower: status = lb == ub ? GLP_NS : GLP_NL; break;
            case BasisStatus::AtUpper: status = lb == ub ? GLP_NS : GLP_NU; break;
            case BasisStatus::Free: status = GLP_NF; break;
        }
        lib.glp_set_col_stat(m_model, lazy(var).impl(), status);
    }

    for (const auto& ctr : parent().ctrs()) {
        int status = GLP_BS;
        if (!t_basis.is_basic(ctr)) {
            switch (parent().get_ctr_type(ctr)) {
                case LessOrEqual: status = GLP_NU; break;
                case GreaterOrEqual: status = GLP_NL; break;
                default: status = GLP_NS;
            }
        }
        lib.glp_set_row_stat(m_model, lazy(ctr).impl(), status);
    }

    // An invalid basis is replaced by the standard basis when glp_simplex rejects it (see hook_optimize).
    m_rebuild_basis = false;
}
