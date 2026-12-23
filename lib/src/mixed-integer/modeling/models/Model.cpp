//
// Created by henri on 27/01/23.
//
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <utility>

#include "idol/mixed-integer/modeling/models/Model.h"

#include "idol/general/utils/SilentMode.h"
#include "idol/mixed-integer/modeling/objects/Env.h"
#include "idol/mixed-integer/modeling/constraints/TempCtr.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/Optimizers_GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Optimizers_Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/Optimizers_HiGHS.h"

idol::Model::Model(Env &t_env, Storage t_storage) : m_env(t_env), m_id(t_env.create_model_id()), m_storage(t_storage) {}

idol::Model::Model(idol::Model && t_src) noexcept
    : m_env(t_src.m_env),
      m_id(t_src.m_id),
      m_variables(std::move(t_src.m_variables)),
      m_constraints(std::move(t_src.m_constraints)),
      m_qconstraints(std::move(t_src.m_qconstraints)),
      m_sosconstraints(std::move(t_src.m_sosconstraints)),
      m_optimizer_factory(std::move(t_src.m_optimizer_factory)),
      m_results_stale(t_src.m_results_stale),
      m_presolve_info(std::move(t_src.m_presolve_info)),
      m_objective(std::move(t_src.m_objective)),
      m_rhs(std::move(t_src.m_rhs)),
      m_storage(t_src.m_storage),
      m_has_minor_representation(t_src.m_has_minor_representation)
{

    t_src.m_has_been_moved = true;

}


idol::Model::~Model() {

    if (m_has_been_moved) {
        return;
    }

    for (const auto& var : m_variables) {
        m_env.remove_version(*this, var);
    }
    m_variables.clear();

    for (const auto& ctr : m_constraints) {
        m_env.remove_version(*this, ctr);
    }
    m_constraints.clear();

    for (const auto& qctr : m_qconstraints) {
        m_env.remove_version(*this, qctr);
    }
    m_qconstraints.clear();

    m_env.free_model_id(*this);

}


void idol::Model::add(const Var &t_var, TempVar t_temp_var) {

    throw_if_unknown_object(t_temp_var.column());
    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::AddVar, &t_var); }

    const unsigned int index = m_variables.size();
    const double lb = t_temp_var.lb();
    const double ub = t_temp_var.ub();
    const auto type = t_temp_var.type();
    const double obj = t_temp_var.obj();

    // Create variable version
    m_env.create_version(*this,t_var,index, lb, ub, type, obj, std::move(t_temp_var.column()));
    m_variables.emplace_back(t_var);

    // Add to objective
    m_objective.affine().linear().set(t_var, obj);

    // Update rows if necessary
    if (m_storage != ColumnOriented || m_has_minor_representation) {
        add_column_to_rows(t_var);
    }

    // If there is an optimizer, we notify it
    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().add(t_var);
    }

    // Do not track the column if not necessary
    if (m_storage == RowOriented && !m_has_minor_representation) {
        m_env.version(*this, t_var).reset_column();
    }

}

void idol::Model::add_column_to_rows(const idol::Var &t_var) {

    const auto& column = get_var_column(t_var);

    for (const auto& [ctr, constant] : column) {
        auto& version = m_env.version(*this, ctr);
        if (version.has_row()) {
            version.row().set(t_var, constant);
        }
    }

}

void idol::Model::add(const Var &t_var) {
    const auto& default_version = m_env[t_var];

    double lb = default_version.lb();
    double ub = default_version.ub();
    auto type = default_version.type();

    if (type != Continuous) {
        const double tol_integer = m_env.get_tol_integer();
        lb = std::ceil(lb - tol_integer);
        ub = std::floor(ub + tol_integer);
        if (lb >= -1 + tol_integer && ub <= 2 - tol_integer) {
            type = Binary;
        }
        if (type == Binary) {
            lb = std::max(0., lb);
            ub = std::min(1., ub);
        }
    }

    add(t_var, TempVar(
             lb,
             ub,
             type,
             default_version.obj(),
             LinExpr<Ctr>(default_version.column())
    ));
}

void idol::Model::remove(const Var &t_var) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::RemoveVar, &t_var); }

    for (const auto& sos : m_sosconstraints) {
        for (const auto& var : get_sosctr_vars(sos)) {
            if (var.id() == t_var.id()) {
                throw Exception("Cannot remove a variable that is part of an SOS constraint.");
            }
        }
    }

    auto& version = m_env.version(*this, t_var);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().remove(t_var);
    }

    m_objective.affine().linear().remove(t_var);

    if (!version.has_column()) {

        for (const auto& ctr : m_constraints) {
            auto& ctr_version = m_env.version(*this, ctr);
            if (ctr_version.has_row()) {
                auto& row = ctr_version.row();
                row.remove(t_var);
            }
        }

    } else {

        for (const auto& [ctr, constant] : version.column()) {
            auto& ctr_version = m_env.version(*this, ctr);
            if (ctr_version.has_row()) {
                auto& row = ctr_version.row();
                row.remove(t_var);
            }
        }

    }

    for (const auto& qctr : m_qconstraints) {
        auto& qctr_version = m_env.version(*this, qctr);
        auto& qexpr = qctr_version.expr();
        qexpr.affine().linear().remove(t_var);
        std::cerr << "Warning: Removing a variable from a model with quadratic constraints is not removing variable in quadratic expression." << std::endl;
    }

    if (m_objective.has_quadratic()) {
        std::cerr << "Warning: Removing a variable from a model with a quadratic objective is not removing variable in quadratic expression." << std::endl;
    }

    const auto index = m_env.version(*this, t_var).index();
    m_env.version(*this, m_variables.back()).set_index(index);
    m_variables[index] = m_variables.back();
    m_variables.pop_back();
    m_env.remove_version(*this, t_var);
}

void idol::Model::remove(const Ctr &t_ctr) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::RemoveCtr, nullptr, &t_ctr); }

    auto& version = m_env.version(*this, t_ctr);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().remove(t_ctr);
    }

    m_rhs.remove(t_ctr);

    if (!version.has_row()) {

        for (const auto& var : m_variables) {
            auto& var_version = m_env.version(*this, var);
            if (var_version.has_column()) {
                auto& column = var_version.column();
                column.remove(t_ctr);
            }
        }

    } else {

        for (const auto& [var, constant] : version.row()) {
            auto& var_version = m_env.version(*this, var);
            if (var_version.has_column()) {
                auto& column = var_version.column();
                column.remove(t_ctr);
            }
        }

    }

    /*
    unsigned int index = version.index();
    m_constraints.erase(m_constraints.begin() + index);

    // Shifting all indices left after the deleted constraint
    for (const unsigned int n_ctrs = m_constraints.size(); index < n_ctrs ; ++index) {
        env.version(*this, m_constraints.at(index)).set_index(index);
    }
    env.remove_version(*this, t_ctr);
     */

    const auto index = m_env.version(*this, t_ctr).index();
    m_env.version(*this, m_constraints.back()).set_index(index);
    m_constraints[index] = m_constraints.back();
    m_constraints.pop_back();
    m_env.remove_version(*this, t_ctr);
}

void idol::Model::add(const Ctr &t_ctr, TempCtr t_temp_ctr) {

    throw_if_unknown_object(t_temp_ctr.lhs());
    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::AddCtr, nullptr, &t_ctr); }

    const unsigned int index = m_constraints.size();
    const auto type = t_temp_ctr.type();
    const double rhs = t_temp_ctr.rhs();

    // Create constraint version
    m_env.create_version(*this, t_ctr, index, std::move(t_temp_ctr.lhs()), type, rhs);
    m_constraints.emplace_back(t_ctr);

    // Update rhs
    m_rhs.set(t_ctr, rhs);

    // Update columns if necessary
    if (m_storage != RowOriented || m_has_minor_representation) {
        add_row_to_columns(t_ctr);
    }

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().add(t_ctr);
    }

    // Do not track the row if not necessary
    if (m_storage == ColumnOriented && !m_has_minor_representation) {
        m_env.version(*this, t_ctr).reset_row();
    }

}

void idol::Model::add_row_to_columns(const idol::Ctr &t_ctr) {

    const auto& lhs = get_ctr_row(t_ctr);

    for (const auto& [var, constant] : lhs) {
        auto& version = m_env.version(*this, var);
        if (version.has_column()) {
            version.column().set(t_ctr, constant);
        }
    }

}

void idol::Model::add(const Ctr &t_ctr) {
    const auto& default_version = m_env[t_ctr];
    add(t_ctr,
            TempCtr(
                LinExpr<Var>(default_version.lhs()),
                default_version.type(),
                default_version.rhs()
            )
        );
}

const idol::QuadExpr<idol::Var>& idol::Model::get_obj_expr() const {
    return m_objective;
}

const idol::LinExpr<idol::Ctr>& idol::Model::get_rhs_expr() const {
    return m_rhs;
}

double idol::Model::get_mat_coeff(const Ctr &t_ctr, const Var &t_var) const {
    if (m_storage == Storage::ColumnOriented) {
        return m_env.version(*this, t_var).column().get(t_ctr);
    }
    return m_env.version(*this, t_ctr).row().get(t_var);
}

const idol::LinExpr<idol::Var>& idol::Model::get_ctr_row(const Ctr &t_ctr) const {
    auto& version = m_env.version(*this, t_ctr);

    if (!version.has_row()) {
        const_cast<Model*>(this)->build_row(t_ctr);
        m_has_minor_representation = true;
    }

    return version.row();
}

idol::CtrType idol::Model::get_ctr_type(const Ctr &t_ctr) const {
    return m_env.version(*this, t_ctr).type();
}

unsigned int idol::Model::get_ctr_index(const Ctr &t_ctr) const {
    return (int) m_env.version(*this, t_ctr).index();
}

double idol::Model::get_var_lb(const Var &t_var) const {
    return m_env.version(*this, t_var).lb();
}

double idol::Model::get_var_ub(const Var &t_var) const {
    return m_env.version(*this, t_var).ub();
}

const idol::LinExpr<idol::Ctr> &idol::Model::get_var_column(const Var &t_var) const {
    auto& version = m_env.version(*this, t_var);

    if (!version.has_column()) {
        const_cast<Model*>(this)->build_column(t_var);
        m_has_minor_representation = true;
    }

    return version.column();
}

unsigned int idol::Model::get_var_index(const Var &t_var) const {
    return m_env.version(*this, t_var).index();
}

idol::VarType idol::Model::get_var_type(const Var &t_var) const {
    return m_env.version(*this, t_var).type();
}

bool idol::Model::has(const Var &t_var) const {
    return m_env.has_version(*this, t_var);
}

bool idol::Model::has(const Ctr &t_ctr) const {
    return m_env.has_version(*this, t_ctr);
}

idol::Model* idol::Model::clone() const {
    return new Model(*this);
}

idol::Model::Model(const Model& t_src) : Model(t_src.m_env) {

    /**
     * TODO: here, it would be more efficient to directly copy the data from the source model
     * To do this, we need to add a method to the Env
     */

    reserve_vars(t_src.vars().size());
    reserve_ctrs(t_src.ctrs().size());
    reserve_qctrs(t_src.qctrs().size());
    reserve_sos_ctrs(t_src.sosctrs().size());

    m_storage = t_src.m_storage;
    m_presolve_info = t_src.m_presolve_info;
    m_has_minor_representation = t_src.m_has_minor_representation;
    m_objective = t_src.m_objective;
    m_rhs = t_src.m_rhs;

    if (t_src.m_storage == Both || t_src.m_storage == RowOriented) {

        for (const auto& var : t_src.vars()) {
            add(var, TempVar(
                    t_src.get_var_lb(var),
                    t_src.get_var_ub(var),
                    t_src.get_var_type(var),
                    t_src.get_var_obj(var),
                    LinExpr<Ctr>()
            ));
        }

        for (const auto& ctr : t_src.ctrs()) {
            add(ctr, TempCtr(
                    LinExpr(t_src.get_ctr_row(ctr)),
                    t_src.get_ctr_type(ctr),
                    t_src.get_ctr_rhs(ctr)
            ));
        }

        set_obj_expr(t_src.get_obj_expr());

    } else {

        for (const auto& ctr : t_src.ctrs()) {
            add(ctr, TempCtr(
                    LinExpr<Var>(),
                    t_src.get_ctr_type(ctr),
                    t_src.get_ctr_rhs(ctr)
            ));
        }

        for (const auto& var : t_src.vars()) {
            add(var, TempVar(
                    t_src.get_var_lb(var),
                    t_src.get_var_ub(var),
                    t_src.get_var_type(var),
                    t_src.get_var_obj(var),
                    LinExpr<Ctr>(t_src.get_var_column(var))
            ));
        }

        set_obj_expr(t_src.get_obj_expr());

    }

    for (const auto& qctr : t_src.qctrs()) {
        add(qctr, TempQCtr(
                QuadExpr(t_src.get_qctr_expr(qctr)),
                t_src.get_qctr_type(qctr)
        ));
    }

    for (const auto& sos : t_src.sosctrs()) {
        const bool is_sos1 = t_src.is_sos1(sos);
        const auto& vars = t_src.get_sosctr_vars(sos);
        const auto& weights = t_src.get_sosctr_weights(sos);
        add(sos, is_sos1, vars, weights);
    }

    if (t_src.m_optimizer_factory) {
        use(*t_src.m_optimizer_factory);
    }

}

void idol::Model::optimize() {
    m_results_stale = true;
    optimizer().optimize();
    m_results_stale = false;
}

void idol::Model::throw_if_results_stale() const {
    throw_if_no_optimizer();
    if (m_results_stale) {
        throw Exception("Results are unavailable until the current model is optimized.");
    }
}

void idol::Model::write(const std::string& t_name) {
    if (std::filesystem::path(t_name).extension() == ".sol") {
        const auto status = get_status();
        if (status != Optimal && status != Feasible) {
            throw Exception("Cannot write primal solution: no incumbent is available.");
        }

        const auto solution = save_primal(*this);
        std::ofstream file(t_name);
        if (!file) {
            throw Exception("Could not open primal solution file \"" + t_name + "\".");
        }

        file << std::setprecision(std::numeric_limits<double>::max_digits10);
        file << "# Objective value = " << solution.objective_value() << '\n';
        for (const auto& var : vars()) {
            file << var.name() << ' ' << solution.get(var) << '\n';
        }

        file.close();
        if (!file) {
            throw Exception("Could not write primal solution file \"" + t_name + "\".");
        }
        return;
    }
    optimizer().write(t_name);
}

void idol::Model::update() {
    optimizer().update();
}

void idol::Model::use(const OptimizerFactory &t_optimizer_factory) {
    std::unique_ptr<OptimizerFactory> new_factory(t_optimizer_factory.clone());
    std::unique_ptr<Optimizer> new_optimizer(t_optimizer_factory(*this));
    auto old_optimizer = std::move(m_optimizer);
    auto old_factory = std::move(m_optimizer_factory);
    const bool old_results_stale = m_results_stale;

    m_optimizer = std::move(new_optimizer);
    m_results_stale = true;
    try {
        m_optimizer->build();
    } catch (...) {
        m_optimizer = std::move(old_optimizer);
        m_optimizer_factory = std::move(old_factory);
        m_results_stale = old_results_stale;
        throw;
    }
    m_optimizer_factory = std::move(new_factory);
}

void idol::Model::unuse() {
    m_results_stale = true;
    m_optimizer.reset();
    m_optimizer_factory.reset();
}

bool idol::Model::has_optimizer() const {
    return bool(m_optimizer);
}

idol::SolutionStatus idol::Model::get_status() const {
    throw_if_no_optimizer();
    if (m_results_stale) { return Loaded; }
    return optimizer().get_status();
}

idol::SolutionReason idol::Model::get_reason() const {
    throw_if_no_optimizer();
    if (m_results_stale) { return NotSpecified; }
    return optimizer().get_reason();
}

double idol::Model::get_best_obj() const {
    throw_if_no_optimizer();
    if (m_results_stale) { return Inf; }
    return optimizer().get_best_obj();
}

double idol::Model::get_var_primal(const Var &t_var) const {
    throw_if_results_stale();
    return optimizer().get_var_primal(t_var);
}

double idol::Model::get_ctr_farkas(const Ctr &t_ctr) const {
    throw_if_results_stale();
    return optimizer().get_ctr_farkas(t_ctr);
}

double idol::Model::get_ctr_dual(const Ctr &t_ctr) const {
    throw_if_results_stale();
    return optimizer().get_ctr_dual(t_ctr);
}

double idol::Model::get_var_ray(const Var &t_var) const {
    throw_if_results_stale();
    return optimizer().get_var_ray(t_var);
}

idol::IIS idol::Model::get_iis() const {
    throw_if_results_stale();
    return optimizer().get_iis();
}

bool idol::Model::has_basis() const {
    return has_optimizer() && !m_results_stale && optimizer().has_basis();
}

idol::Basis idol::Model::get_basis() const {
    throw_if_results_stale();
    return optimizer().get_basis();
}

bool idol::Model::supports_basis() const {
    return has_optimizer() && optimizer().supports_basis();
}

void idol::Model::set_basis(const Basis& t_basis) {
    throw_if_no_optimizer();
    update();
    optimizer().set_basis(t_basis);
}

double idol::Model::get_best_bound() const {
    throw_if_no_optimizer();
    if (m_results_stale) { return -Inf; }
    return optimizer().get_best_bound();
}

void idol::Model::set_obj_expr(const QuadExpr<Var> &t_objective) {
    set_obj_expr(QuadExpr<Var>(t_objective));
}

void idol::Model::set_obj_expr(QuadExpr<Var> &&t_objective) {

    throw_if_unknown_object(t_objective);
    if (has_optimizer()) {
        optimizer().validate_edit(ModelEdit::Objective);
        optimizer().validate_objective(t_objective);
    }

    for (const auto& [var, val] : m_objective.affine().linear()) {
        auto& version = m_env.version(*this, var);
        version.set_obj(0.);
    }

    m_objective = std::move(t_objective);

    for (const auto& [var, val] : m_objective.affine().linear()) {
        auto& version = m_env.version(*this, var);
        version.set_obj(val);
    }

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_obj();
    }

}

void idol::Model::set_rhs_expr(const idol::LinExpr<idol::Ctr> &t_rhs) {
    set_rhs_expr(LinExpr<Ctr>(t_rhs));
}

void idol::Model::set_rhs_expr(LinExpr<Ctr> &&t_rhs) {

    throw_if_unknown_object(t_rhs);
    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::Rhs); }

    for (const auto& [ctr, val] : m_rhs) {
        auto& version = m_env.version(*this, ctr);
        version.set_rhs(0.);
    }

    m_rhs = std::move(t_rhs);

    for (const auto& [ctr, val] : m_rhs) {
        auto& version = m_env.version(*this, ctr);
        version.set_rhs(val);
    }

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_rhs();
    }

}

void idol::Model::set_obj_const(double t_constant) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::ObjectiveConstant); }

    m_objective.affine().constant() = t_constant;

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_obj_constant();
    }

}

void idol::Model::set_mat_coeff(const Ctr &t_ctr, const Var &t_var, double t_coeff) {

    if (!has(t_ctr) || !has(t_var)) {
        throw Exception("Cannot change a matrix coefficient for objects outside the model.");
    }
    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::Matrix, &t_var, &t_ctr); }

    if (column_storage_matters()) {
        auto& column = m_env.version(*this, t_var).column();
        column.set(t_ctr, t_coeff);
    }

    if (row_storage_matters()) {
        auto& row = m_env.version(*this, t_ctr).row();
        row.set(t_var, t_coeff);
    }

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update();
        optimizer().update_mat_coeff(t_ctr, t_var);
    }

}

void idol::Model::set_ctr_rhs(const Ctr &t_ctr, double t_rhs) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::CtrRhs, nullptr, &t_ctr); }

    m_env.version(*this, t_ctr).set_rhs(t_rhs);
    m_rhs.set(t_ctr, t_rhs);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_ctr_rhs(t_ctr);
    }

}

void idol::Model::set_ctr_type(const Ctr &t_ctr, CtrType t_type) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::CtrType, nullptr, &t_ctr); }

    m_env.version(*this, t_ctr).set_type(t_type);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_ctr_type(t_ctr);
    }

}

void idol::Model::set_ctr_row(const Ctr &t_ctr, const LinExpr<Var> &t_row) {
    set_ctr_row(t_ctr, LinExpr<Var>(t_row));
}

void idol::Model::set_ctr_row(const Ctr &t_ctr, LinExpr<Var> &&t_row) {

    throw_if_unknown_object(t_row);
    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::Matrix, nullptr, &t_ctr); }

    std::list<Var> variables_to_update;

    auto& version = m_env.version(*this, t_ctr);

    bool row_has_been_created = false;

    // First, we delete the existing row
    // 1. we create the current row if it does not exist
    if (!version.has_row()) {
        build_row(t_ctr);
        row_has_been_created = true;
    }

    // 2. we replace every entry from the old row by zero in the existing columns
    for (const auto& [var, constant] : version.row()) {
        auto& var_version = m_env.version(*this, var);
        if (var_version.has_column()) {
            auto& column = var_version.column();
            column.set(t_ctr, 0.);
        }
        variables_to_update.emplace_back(var);
    }

    // 3. if we created the row in this method call, we delete it immediately
    if (row_has_been_created) {
        version.reset_row();
    }

    // 4. we now update each column with the appropriate values
    for (const auto& [var, constant] : t_row) {
        auto& var_version = m_env.version(*this, var);
        if (var_version.has_column()) {
            auto& column = var_version.column();
            column.set(t_ctr, constant);
        }
        variables_to_update.emplace_back(var);
    }

    // 5. finally, we set the row to the new value
    if (row_storage_matters()) {
        version.set_row(std::move(t_row));
    }

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update();
        for (const auto& var : variables_to_update) {
            optimizer().update_mat_coeff(t_ctr, var);
        }
    }
}

void idol::Model::set_var_type(const Var &t_var, VarType t_type) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::VarType, &t_var); }

    m_env.version(*this, t_var).set_type(t_type);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_var_type(t_var);
    }

}

void idol::Model::set_var_lb(const Var &t_var, double t_lb) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::VarLb, &t_var); }

    m_env.version(*this, t_var).set_lb(t_lb);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_var_lb(t_var);
    }

}

void idol::Model::set_var_ub(const Var &t_var, double t_ub) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::VarUb, &t_var); }

    m_env.version(*this, t_var).set_ub(t_ub);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_var_ub(t_var);
    }

}

void idol::Model::set_var_obj(const Var &t_var, double t_obj) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::VarObj, &t_var); }

    m_env.version(*this, t_var).set_obj(t_obj);
    m_objective.affine().linear().set(t_var, t_obj);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update_var_obj(t_var);
    }

}

void idol::Model::set_var_column(const Var &t_var, const LinExpr<Ctr> &t_column) {
    set_var_column(t_var, LinExpr<Ctr>(t_column));
}

void idol::Model::set_var_column(const Var &t_var, LinExpr<Ctr> &&t_column) {

    throw_if_unknown_object(t_column);
    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::Matrix, &t_var); }

    std::list<Ctr> constraints_to_update;

    auto& version = m_env.version(*this, t_var);

    //t_column.sort_by_index();
    //t_column.reduce();

    bool column_has_been_created = false;

    // First, we delete the existing column
    // 1. we create the current column if it does not exist
    if (!version.has_column()) {
        build_column(t_var);
        column_has_been_created = true;
    }

    // 2. we replace every entry from the old column by zero in the existing rows
    for (const auto& [ctr, constant] : version.column()) {
        auto& ctr_version = m_env.version(*this, ctr);
        if (ctr_version.has_row()) {
            auto& row = ctr_version.row();
            row.set(t_var, 0.);
        }
        constraints_to_update.emplace_back(ctr);
    }

    // 3. if we created the row in this method call, we delete it immediately
    if (column_has_been_created) {
        version.reset_column();
    }

    // 4. we now update each row with the appropriate values
    for (const auto& [ctr, constant] : t_column) {
        auto& ctr_version = m_env.version(*this, ctr);
        if (ctr_version.has_row()) {
            auto& row = ctr_version.row();
            row.set(t_var, constant);
        }
        constraints_to_update.emplace_back(ctr);
    }

    // 5. finally, we set the column to the new value
    if (column_storage_matters()) {
        version.set_column(std::move(t_column));
    }

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().update();
        for (const auto& ctr : constraints_to_update) {
            optimizer().update_mat_coeff(ctr, t_var);
        }
    }

}

idol::Var idol::Model::add_var(double t_lb, double t_ub, VarType t_type, double t_obj, std::string t_name) {
    return add_var(t_lb, t_ub, t_type, t_obj, LinExpr<Ctr>(), std::move(t_name));
}

idol::Var idol::Model::add_var(double t_lb, double t_ub, VarType t_type, double t_obj, LinExpr<Ctr> t_column, std::string t_name) {
    Var result(m_env, t_lb, t_ub, t_type, t_obj, std::move(t_column), std::move(t_name));
    add(result);
    return result;
}

idol::Ctr idol::Model::add_ctr(LinExpr<Var> &&t_row, CtrType t_type, double t_rhs, std::string t_name) {
    return add_ctr(TempCtr(std::move(t_row), t_type, t_rhs), std::move(t_name));
}

idol::Ctr idol::Model::add_ctr(TempCtr t_temp_ctr, std::string t_name) {
    Ctr result(m_env, std::move(t_temp_ctr), std::move(t_name));
    add(result);
    return result;
}

unsigned int idol::Model::get_n_solutions() const {
    throw_if_no_optimizer();
    if (m_results_stale) { return 0; }
    return optimizer().get_n_solutions();
}

unsigned int idol::Model::get_solution_index() const {
    throw_if_results_stale();
    return optimizer().get_solution_index();
}

void idol::Model::set_solution_index(unsigned int t_index) {
    throw_if_results_stale();
    optimizer().set_solution_index(t_index);
}

idol::Ctr idol::Model::get_ctr_by_index(unsigned int t_index) const {
    return m_constraints.at(t_index);
}

idol::Var idol::Model::get_var_by_index(unsigned int t_index) const {
    return m_variables.at(t_index);
}

idol::Model idol::Model::copy() const {
    return Model(*this); // NOLINT(*-return-braced-init-list)
}

void idol::Model::reserve_vars(unsigned int t_size) {
    m_variables.reserve(t_size);
}

void idol::Model::reserve_ctrs(unsigned int t_size) {
    m_constraints.reserve(t_size);
}

double idol::Model::get_var_reduced_cost(const idol::Var &t_var) const {
    throw_if_results_stale();
    return optimizer().get_var_reduced_cost(t_var);
}

void idol::Model::build_row(const idol::Ctr &t_ctr) {

    LinExpr<Var> row;
    for (const auto& var : m_variables) {
        const auto& column = get_var_column(var);
        const double value = column.get(t_ctr);
        row.set(var, value);
    }

    m_env.version(*this, t_ctr).set_row(std::move(row));

}

void idol::Model::build_column(const idol::Var &t_var) {

    LinExpr<Ctr> column;
    for (const auto& ctr : m_constraints) {
        const auto& lhs = get_ctr_row(ctr);
        const double value = lhs.get(t_var);
        column.set(ctr, value);
    }

    m_env.version(*this, t_var).set_column(std::move(column));

}

template<class T>
void idol::Model::throw_if_unknown_object(const idol::LinExpr<T> &t_expr) {
    for (const auto& [obj, constant] : t_expr) {
        if (!has(obj)) {
            throw Exception("Object " + obj.name() + " is not part of the model.");
        }
    }
}

template<class T>
void idol::Model::throw_if_unknown_object(const idol::QuadExpr<T> &t_expr) {
    throw_if_unknown_object(t_expr.affine().linear());
    for (const auto& [pair, constant] : t_expr) {
        if (!has(pair.first)) {
            throw Exception("Object " + pair.first.name() + " is not part of the model.");
        }
        if (!has(pair.second)) {
            throw Exception("Object " + pair.second.name() + " is not part of the model.");
        }
    }
}

void idol::Model::dump(std::ostream &t_os) const {

    std::cout << "Storage: " << m_storage << '\n';

    t_os << "Objective Function:\n";
    t_os << "-------------------\n";

    t_os << get_obj_expr() << '\n';

    t_os << "RHS:\n";
    t_os << "----\n";

    t_os << get_rhs_expr() << '\n';
    const int cell_width = 6;  // Fixed cell width for consistent alignment

    // Column-Oriented Representation
    t_os << "Column Oriented Representation:\n";
    t_os << "-------------------------------\n";

    // Print variable names with fixed width for header alignment
    t_os << std::setw(cell_width) << " ";
    for (const auto& var : vars()) {
        t_os << std::setw(cell_width) << var;
    }
    t_os << '\n';

    // Print each row with fixed-width formatting
    for (const auto& ctr : ctrs()) {
        t_os << std::setw(cell_width) << ctr;
        for (const auto& var : vars()) {
            auto& version = m_env.version(*this, var);
            if (version.has_column()) {
                const auto& linear = version.column();
                if (linear.has_index(ctr)) {
                    t_os << std::setw(cell_width) << linear.get(ctr);
                } else {
                    t_os << std::setw(cell_width) << '_';
                }
            } else {
                t_os << std::setw(cell_width) << 'X';
            }
        }
        t_os << '\n';
    }

    // Row-Oriented Representation
    t_os << "\nRow Oriented Representation:\n";
    t_os << "----------------------------\n";

    t_os << std::setw(cell_width) << " ";
    for (const auto& var : vars()) {
        t_os << std::setw(cell_width) << var;
    }
    t_os << '\n';

    for (const auto& ctr : ctrs()) {
        t_os << std::setw(cell_width) << ctr;
        for (const auto& var : vars()) {
            auto& version = m_env.version(*this, ctr);
            if (version.has_row()) {
                const auto& linear = version.row();
                if (linear.has_index(var)) {
                    t_os << std::setw(cell_width) << linear.get(var);
                } else {
                    t_os << std::setw(cell_width) << '_';
                }
            } else {
                t_os << std::setw(cell_width) << 'X';
            }
        }
        t_os << '\n';
    }

}

void idol::Model::set_storage(idol::Model::Storage t_storage, bool t_reset_minor_representation) {

    if (t_storage == m_storage) {
        if (t_reset_minor_representation) {
            reset_minor_representation();
        }
        return;
    }

    if (m_storage == Both) {
        m_storage = t_storage;
        if (t_reset_minor_representation) {
            reset_minor_representation();
        }
        return;
    }

    if (t_storage == Both) {
        if (m_storage == ColumnOriented) {
            build_rows();
        } else {
            build_columns();
        }
    } else if (t_storage == ColumnOriented) {
        build_columns();
    } else if (t_storage == RowOriented) {
        build_rows();
    } else { [[unlikely]];
        throw Exception("Unsupported storage type.");
    }

    m_storage = t_storage;

    if (t_reset_minor_representation) {
        reset_minor_representation();
    }

}

void idol::Model::reset_minor_representation() {

    m_has_minor_representation = false;

    if (m_storage == ColumnOriented) {
        for (const auto& ctr : m_constraints) {
            m_env.version(*this, ctr).reset_row();
        }
        return;
    }

    if (m_storage == RowOriented) {
        for (const auto& var : m_variables) {
            m_env.version(*this, var).reset_column();
        }
        return;
    }

}

idol::Model idol::Model::read_from_file(Env& t_env, const std::string& t_filename) {
    SilentMode silent_mode;
    using Reader = Model (*)(Env&, const std::string&);
    const std::pair<bool (*)(), Reader> readers[] = {
        { Optimizers::Gurobi::is_available, Optimizers::Gurobi::read_from_file },
        { Optimizers::Cplex::is_available, Optimizers::Cplex::read_from_file },
        { Optimizers::GLPK::is_available, Optimizers::GLPK::read_from_file },
        { Optimizers::HiGHS::is_available, Optimizers::HiGHS::read_from_file },
    };
    // A solver may be installed but unusable (e.g., without a license): the next reader is then tried.
    std::string errors;
    for (const auto& [is_available, read] : readers) {
        if (!is_available()) {
            continue;
        }
        try {
            return read(t_env, t_filename);
        } catch (const Exception& t_error) {
            errors += "\n" + std::string(t_error.what());
        }
    }
    throw Exception("Reading .mps or .lp files is only possible if Gurobi, CPLEX, GLPK or HiGHS is available."
                    "\nPlease install one of these solvers." + errors);
}

void idol::Model::print_statistics(std::ostream& t_os) const {

    unsigned int n_integer_vars = 0;
    unsigned int n_binary_vars = 0;
    unsigned int n_non_zeroes = 0;
    double min_mat_val = Inf, min_bound_val = Inf;
    double max_mat_val = -Inf, max_bound_val = -Inf;
    double min_col_ratio = Inf, max_col_ratio = -Inf;
    double min_row_ratio = Inf, max_row_ratio = -Inf;
    double min_activity_range = Inf, max_activity_range = -Inf;
    double max_big_M = -Inf;
    const auto [min_obj_val, max_obj_val] = get_obj_expr().affine().linear().range();
    const auto [min_rhs_val, max_rhs_val] = get_rhs_expr().range();

    for (const auto& var : vars()) {
        const auto type = get_var_type(var);
        const auto& column = get_var_column(var);
        const double lb = get_var_lb(var);
        const double ub = get_var_ub(var);

        if (type != Continuous) {
            n_integer_vars++;
            if (type == Binary) {
                n_binary_vars++;
            }
        }

        if (!is_neg_inf(lb) && !is_zero(lb, Tolerance::Sparsity)) {
            const double abs_lb = std::abs(lb);
            max_bound_val = std::max(max_bound_val, abs_lb);
            min_bound_val = std::min(min_bound_val, abs_lb);
        }

        if (!is_pos_inf(ub) && !is_zero(ub, Tolerance::Sparsity)) {
            const double abs_ub = std::abs(ub);
            max_bound_val = std::max(max_bound_val, abs_ub);
            min_bound_val = std::min(min_bound_val, abs_ub);
        }

        n_non_zeroes += column.size();

        const auto [min_col_val, max_col_val] = column.range();
        min_mat_val = std::min(min_mat_val, min_col_val);
        max_mat_val = std::max(max_mat_val, min_col_val);

        const auto col_ratio = max_col_val / min_col_val;
        min_col_ratio = std::min(min_col_ratio, col_ratio);
        max_col_ratio = std::max(max_col_ratio, col_ratio);

        if (type == Binary && max_col_val > 1e8) {
            max_big_M = std::max(max_big_M, max_col_val);
        }

    }

    for (const auto& ctr : ctrs()) {

        const auto& row = get_ctr_row(ctr);
        const double rhs = get_ctr_rhs(ctr);

        const auto& [min_row_val, max_row_val] = row.range();
        const auto row_ratio = max_row_val / min_row_val;
        min_row_ratio = std::min(min_row_ratio, row_ratio);
        max_row_ratio = std::max(max_row_ratio, row_ratio);

        const auto activity_range = std::abs(rhs) / max_row_val;
        min_activity_range = std::min(min_activity_range, activity_range);
        max_activity_range = std::max(max_activity_range, activity_range);
    }

    t_os << "Model with " << m_constraints.size() << " row, " << m_variables.size() << " columns and " << n_non_zeroes << " nonzeroes" << std::endl;
    t_os << "Variable types: " << m_variables.size() - n_integer_vars << " continuous, " << n_integer_vars << " integer (" << n_binary_vars << " binary)" << std::endl;
    t_os << "Coefficient statistcs:\n"
            "\tMatrix range\t[" << min_mat_val << ", " << max_mat_val << "]\n"
            "\tObjective range\t[" << min_obj_val << ", " << max_obj_val << "]\n"
            "\tBounds range\t[" << min_bound_val << ", " << max_bound_val << "]\n"
            "\tRHS range\t\t[" << min_rhs_val << ", " << max_rhs_val << "]\n";

    unsigned int numerical_score = 0;
    const double matrix_ratio = max_mat_val / min_mat_val;

    if (matrix_ratio > 1e8) {
        numerical_score += 1;
    }

    if (max_row_ratio > 1e8) {
        numerical_score += 3;
    }

    if (max_col_ratio > 1e8) {
        numerical_score += 3;
    }

    if (max_big_M > 1e8) {
        numerical_score += 3;
    }

    if (min_activity_range < 1e-8 || max_activity_range > 1e8) {
        numerical_score += 2;
    }

    if (numerical_score > 10) {

        t_os << "WARNING: the model seems to be numerically challenging" << std::endl;

        t_os << "\tMatrix ratio: " << matrix_ratio << std::endl;
        t_os << "\tRow ratio range: [" << min_row_ratio << ", " << max_row_ratio << "]" << std::endl;
        t_os << "\tColumn ratio range: [" << min_col_ratio << ", " << max_col_ratio << "]" << std::endl;
        t_os << "\tActivity range: [" << min_activity_range << ", " << max_activity_range << "]" << std::endl;
        t_os << "\tMax. big-M: " << max_big_M << std::endl;

    }

}

void idol::Model::build_rows() {
    for (const auto& ctr : m_constraints) {
        if (!m_env.version(*this, ctr).has_row()) {
            build_row(ctr);
        }
    }
}

void idol::Model::build_columns() {
    for (const auto& var : m_variables) {
        if (!m_env.version(*this, var).has_column()) {
            build_column(var);
        }
    }
}

double idol::Model::get_var_obj(const idol::Var &t_var) const {
    return m_env.version(*this, t_var).obj();
}

double idol::Model::get_ctr_rhs(const idol::Ctr &t_ctr) const {
    return m_env.version(*this, t_ctr).rhs();
}

bool idol::Model::column_storage_matters() const {
    return m_has_minor_representation || m_storage != RowOriented;
}

bool idol::Model::row_storage_matters() const {
    return m_has_minor_representation || m_storage != ColumnOriented;
}

idol::QCtr idol::Model::add_qctr(idol::TempQCtr t_temp_ctr, std::string t_name) {
    QCtr result(m_env, std::move(t_temp_ctr), std::move(t_name));
    add(result);
    return result;
}

idol::QCtr idol::Model::add_qctr(idol::QuadExpr<idol::Var> &&t_expr, idol::CtrType t_type, std::string t_name) {
    return add_qctr(TempQCtr(std::move(t_expr), t_type), std::move(t_name));
}

void idol::Model::add(const idol::QCtr &t_ctr) {
    const auto& default_version = m_env[t_ctr];
    add(t_ctr,
        TempQCtr(
                QuadExpr<Var>(default_version.expr()),
                default_version.type()
        )
    );
}

void idol::Model::add(const idol::QCtr &t_ctr, idol::TempQCtr t_temp_ctr) {

    throw_if_unknown_object(t_temp_ctr.expr());
    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::AddQCtr); }

    const unsigned int index = m_qconstraints.size();
    const auto type = t_temp_ctr.type();

    // Create constraint version
    m_env.create_version(*this, t_ctr, index, std::move(t_temp_ctr.expr()), type);
    m_qconstraints.emplace_back(t_ctr);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().add(t_ctr);
    }

}

bool idol::Model::has(const idol::QCtr &t_ctr) const {
    return m_env.has_version(*this, t_ctr);
}

void idol::Model::remove(const idol::QCtr &t_ctr) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::RemoveQCtr); }

    const auto index = m_env.version(*this, t_ctr).index();

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().remove(t_ctr);
    }

    m_env.version(*this, m_qconstraints.back()).set_index(index);
    m_qconstraints[index] = m_qconstraints.back();
    m_qconstraints.pop_back();
    m_env.remove_version(*this, t_ctr);
}

unsigned int idol::Model::get_qctr_index(const idol::QCtr &tctr) const {
    return m_env.version(*this, tctr).index();
}

idol::QCtr idol::Model::get_qctr_by_index(unsigned int t_index) const {
    return m_qconstraints.at(t_index);
}

const idol::QuadExpr<idol::Var> &idol::Model::get_qctr_expr(const idol::QCtr &t_ctr) const {
    return m_env.version(*this, t_ctr).expr();
}

idol::CtrType idol::Model::get_qctr_type(const idol::QCtr &t_ctr) const {
    return m_env.version(*this, t_ctr).type();
}

idol::SOSCtr
idol::Model::add_sosctr(bool t_is_sos1, std::vector<Var> t_vars, std::vector<double> t_weights,
                        std::string t_name) {
    SOSCtr result(m_env, t_is_sos1, std::move(t_vars), std::move(t_weights), std::move(t_name));
    add(result);
    return result;
}

void idol::Model::reserve_qctrs(unsigned int t_size) {
    m_qconstraints.reserve(t_size);
}

void idol::Model::reserve_sos_ctrs(unsigned int t_size) {
    m_sosconstraints.reserve(t_size);
}

void idol::Model::add(const idol::SOSCtr &t_ctr,
                      bool t_is_sos1,
                      const std::vector<Var>& t_vars,
                      const std::vector<double>& t_weights) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::AddSOSCtr); }

    const unsigned int index = m_sosconstraints.size();

    if (t_vars.size() <= 1) {
        throw Exception("SOS constraints must have at least two variable.");
    }

    if (t_vars.size() != t_weights.size()) {
        throw Exception("SOS constraints must have the same number of variables and weights.");
    }

    for (const auto& var : t_vars) {
        if (!has(var)) {
            throw Exception("Variable " + var.name() + " is not part of the model.");
        }
    }

    // Create SOS version
    m_env.create_version(*this, t_ctr, index, t_is_sos1, t_vars, t_weights);
    m_sosconstraints.emplace_back(t_ctr);

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().add(t_ctr);
    }

}

bool idol::Model::has(const idol::SOSCtr &t_ctr) const {
    return m_env.has_version(*this, t_ctr);
}

void idol::Model::add(const idol::SOSCtr &t_ctr) {
    const auto& default_version = m_env[t_ctr];
    add(t_ctr,
        default_version.is_sos1(),
        default_version.vars(),
        default_version.weights()
    );
}

void idol::Model::remove(const idol::SOSCtr &t_ctr) {

    if (has_optimizer()) { optimizer().validate_edit(ModelEdit::RemoveSOSCtr); }

    m_results_stale = true;
    if (has_optimizer()) {
        optimizer().remove(t_ctr);
    }

    const auto index = m_env.version(*this, t_ctr).index();
    m_env.version(*this, m_sosconstraints.back()).set_index(index);
    m_sosconstraints[index] = m_sosconstraints.back();
    m_sosconstraints.pop_back();
    m_env.remove_version(*this, t_ctr);
}

const std::vector<idol::Var>& idol::Model::get_sosctr_vars(const SOSCtr& t_ctr) const {
    const auto& version = m_env.version(*this, t_ctr);
    return version.vars();
}

const std::vector<double>& idol::Model::get_sosctr_weights(const idol::SOSCtr &t_ctr) const {
    const auto& version = m_env.version(*this, t_ctr);
    return version.weights();
}

bool idol::Model::is_sos1(const idol::SOSCtr &t_ctr) const {
    const auto& version = m_env.version(*this, t_ctr);
    return version.is_sos1();
}

unsigned int idol::Model::get_sosctr_index(const idol::SOSCtr &t_ctr) const {
    const auto& version = m_env.version(*this, t_ctr);
    return version.index();
}

idol::SOSCtr idol::Model::get_sosctr_by_index(unsigned int t_index) const {
    return m_sosconstraints.at(t_index);
}
