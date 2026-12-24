//
// Created by henri on 21.11.24.
//

#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/modeling/constraints/TempQCtr.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/bilevel/modeling/Description.h"
#include <cassert>
#include <cmath>
#include <fstream>

idol::Reformulators::KKT::KKT(const idol::Model &t_parent,
                              const QuadExpr<Var, double> &t_primal_objective,
                              const std::function<bool(const Var &)> &t_primal_variable_indicator,
                              const std::function<bool(const Ctr &)> &t_primal_constraint_indicator,
                              const std::function<bool(const QCtr &)> &t_primal_qconstraint_indicator)
                         : m_primal(t_parent),
                           m_primal_objective(t_primal_objective),
                           m_primal_variable_indicator(t_primal_variable_indicator),
                           m_primal_constraint_indicator(t_primal_constraint_indicator),
                           m_primal_qconstraint_indicator(t_primal_qconstraint_indicator) {

    if (!primal_is_a_linear_problem()) {
        throw Exception("KKT only supports linear problems.");
    }

    create_dual_variables();
    create_dual_constraints();

}

idol::Reformulators::KKT::KKT(const idol::Model &t_parent,
                         const std::function<bool(const Var &)> &t_primal_variable_indicator,
                         const std::function<bool(const Ctr &)> &t_primal_constraint_indicator,
                         const std::function<bool(const QCtr &)> &t_primal_qconstraint_indicator)
                         : KKT(t_parent,
                                    t_parent.get_obj_expr(),
                                    t_primal_variable_indicator,
                                    t_primal_constraint_indicator,
                                    t_primal_qconstraint_indicator) {

}

idol::Reformulators::KKT::KKT(const Model& t_high_point_relaxation,
                         const Bilevel::Description &t_bilevel_description)
                         : KKT(t_high_point_relaxation,
                               t_bilevel_description.lower_level_obj(),
                                    [&](const Var& t_var) { return t_bilevel_description.is_lower(t_var); },
                                    [&](const Ctr& t_ctr) { return t_bilevel_description.is_lower(t_ctr); },
                                    [&](const QCtr& t_qctr) { return t_bilevel_description.is_lower(t_qctr); }) {

}

void idol::Reformulators::KKT::use_inequality_dual_constraints() {
    if (m_use_inequality_dual_constraints) {
        return;
    }
    m_use_inequality_dual_constraints = true;
    create_dual_variables();
    create_dual_constraints();
}

void idol::Reformulators::KKT::throw_if_inequality_dual_constraints() const {
    if (m_use_inequality_dual_constraints) {
        throw Exception("Bound duals are eliminated from the dual of variables with a single finite bound; "
                        "they exist only once a KKT reformulation has been added.");
    }
}

void idol::Reformulators::KKT::use_bound_duals() {
    if (!m_use_inequality_dual_constraints) {
        return;
    }
    if (m_dual_exported) {
        throw Exception("The dual has already been added without bound duals; the KKT reformulation needs them.");
    }
    m_use_inequality_dual_constraints = false;
    create_dual_variables();
    create_dual_constraints();
}

std::pair<double, double> idol::Reformulators::KKT::bounds_for_dual_variable(idol::CtrType t_type) const {
    switch (t_type) {
        case LessOrEqual: return { -Inf, 0 };
        case Equal: return { -Inf, Inf };
        case GreaterOrEqual: return { 0, Inf };
        default: throw Exception("Invalid constraint type.");
    }
}

void idol::Reformulators::KKT::create_dual_variables() {

    auto& env = m_primal.env();

    // Create dual variables for primal constraints
    m_dual_variables_for_constraints.resize(m_primal.ctrs().size());

    for (const auto& ctr : m_primal.ctrs()) {

        if (!m_primal_constraint_indicator(ctr)) {
            continue;
        }

        const unsigned int index = m_primal.get_ctr_index(ctr);
        const auto type = m_primal.get_ctr_type(ctr);

        const auto [lb, ub] = bounds_for_dual_variable(type);

        m_dual_variables_for_constraints[index] = Var(env,  lb, ub, Continuous, 0, m_prefix + "__dual_" + ctr.name());

    }

    // Create dual variables for primal quadratic constraints
    m_dual_variables_for_qconstraints.resize(m_primal.qctrs().size());

    for (const auto& qctr : m_primal.qctrs()) {

        if (!m_primal_qconstraint_indicator(qctr)) {
            continue;
        }

        const unsigned int index = m_primal.get_qctr_index(qctr);
        const auto type = m_primal.get_qctr_type(qctr);

        const auto [lb, ub] = bounds_for_dual_variable(type);

        m_dual_variables_for_qconstraints[index] = Var(env, lb, ub, Continuous, 0, m_prefix + "__dual_" + qctr.name());

    }

    // Create dual variables for primal variable lower bounds
    m_dual_variables_for_lower_bounds.resize(m_primal.vars().size());

    for (const auto& var : m_primal.vars()) {

        if (!m_primal_variable_indicator(var)) {
            continue;
        }

        const auto lb = m_primal.get_var_lb(var);
        const unsigned int index = m_primal.get_var_index(var);

        if (is_neg_inf(lb)) {
            continue;
        }

        m_dual_variables_for_lower_bounds[index] = Var(env, 0, Inf, Continuous, 0, m_prefix + "__dual_lb_" + var.name());

    }

    // Create dual variables for primal variable upper bounds
    m_dual_variables_for_upper_bounds.resize(m_primal.vars().size());

    for (const auto& var : m_primal.vars()) {

        if (!m_primal_variable_indicator(var)) {
            continue;
        }

        const auto ub = m_primal.get_var_ub(var);
        const unsigned int index = m_primal.get_var_index(var);

        if (is_pos_inf(ub)) {
            continue;
        }

        m_dual_variables_for_upper_bounds[index] = Var(env, -Inf, 0, Continuous, 0, "__dual_ub_" + var.name());

    }

}

bool idol::Reformulators::KKT::primal_is_a_linear_problem() const {

    if (!is_linear(m_primal_objective)) {
        return false;
    }

    for (const auto& qctr : m_primal.qctrs()) {

        if (!m_primal_qconstraint_indicator(qctr)) {
            continue;
        }

        if (is_linear(m_primal.get_qctr_expr(qctr))) {
            continue;
        }

        return false;
    }

    for (const auto& var : m_primal.vars()) {

        if (!m_primal_variable_indicator(var)) {
            continue;
        }

        const auto type = m_primal.get_var_type(var);

        if (type == Continuous) {
            continue;
        }

        return false;
    }

    return true;
}

bool idol::Reformulators::KKT::is_linear(const QuadExpr<Var, double>& t_expr) const {

    for (const auto& [pair, constant] : t_expr) {

        if (m_primal_variable_indicator(pair.first) && m_primal_variable_indicator(pair.second)) {
            return false;
        }

    }

    return true;
}

void idol::Reformulators::KKT::create_dual_constraints() {

    auto& env = m_primal.env();

    m_dual_objective = m_primal_objective.affine().constant();

    std::vector<QuadExpr<Var, double>> dual_constraint_expressions;
    dual_constraint_expressions.resize(m_primal.vars().size());

    const auto add_participation_of_row = [&](const Var& t_dual_variable, const LinExpr<Var>& t_row) {

        for (const auto& [var, coefficient] : t_row) {

            if (!m_primal_variable_indicator(var)) {
                m_dual_objective += -coefficient * (var * t_dual_variable);
                continue;
            }

            const unsigned int var_index = m_primal.get_var_index(var);
            dual_constraint_expressions[var_index] += coefficient * t_dual_variable;

        }

    };

    // Add participation of primal constraints
    for (const auto& ctr : m_primal.ctrs()) {

        if (!m_primal_constraint_indicator(ctr)) {
            continue;
        }

        const unsigned int index = m_primal.get_ctr_index(ctr);
        const auto& row = m_primal.get_ctr_row(ctr);
        const double rhs = m_primal.get_ctr_rhs(ctr);
        const auto& dual_variable = *m_dual_variables_for_constraints[index];

        m_dual_objective += rhs * dual_variable;
        add_participation_of_row(dual_variable, row);
    }

    // Add participation of primal quadratic constraints
    for (const auto& qctr : m_primal.qctrs()) {

        if (!m_primal_qconstraint_indicator(qctr)) {
            continue;
        }

        const unsigned int index = m_primal.get_qctr_index(qctr);
        const auto& expr = m_primal.get_qctr_expr(qctr);
        const auto& dual_variable = *m_dual_variables_for_qconstraints[index];

        m_dual_objective += -expr.affine().constant() * dual_variable;
        add_participation_of_row(dual_variable, expr.affine().linear());

        for (const auto& [pair, coefficient] : expr) {

            if (m_primal_variable_indicator(pair.first)) {
                const unsigned int var_index = m_primal.get_var_index(pair.first);
                dual_constraint_expressions[var_index] += coefficient * (pair.second * dual_variable);
                continue;
            }

            if (m_primal_variable_indicator(pair.second)) {
                const unsigned int var_index = m_primal.get_var_index(pair.second);
                dual_constraint_expressions[var_index] += coefficient * (pair.first * dual_variable);
                continue;
            }

            assert(false);

        }

    }

    // Add participation of primal objective
    for (const auto& [var, coefficient] : m_primal_objective.affine().linear()) {

        if (!m_primal_variable_indicator(var)) {
            m_dual_objective += coefficient * var;
            continue;
        }

        const unsigned int var_index = m_primal.get_var_index(var);
        dual_constraint_expressions[var_index] += -coefficient;

    }
    for (const auto& [pair, coefficient] : m_primal_objective) {

        if (m_primal_variable_indicator(pair.first)) {
            const unsigned int var_index = m_primal.get_var_index(pair.first);
            dual_constraint_expressions[var_index] += -coefficient * pair.second;
            continue;
        }

        if (m_primal_variable_indicator(pair.second)) {
            const unsigned int var_index = m_primal.get_var_index(pair.second);
            dual_constraint_expressions[var_index] += -coefficient * pair.first;
            continue;
        }

        m_dual_objective += coefficient * (pair.first * pair.second);

    }

    m_dual_constraints.resize(m_primal.vars().size());
    for (const auto& var : m_primal.vars()) {

        if (!m_primal_variable_indicator(var)) {
            continue;
        }

        const auto index = m_primal.get_var_index(var);
        auto& dual_constraint_expression = dual_constraint_expressions[index];

        const auto lb = m_primal.get_var_lb(var);
        const auto ub = m_primal.get_var_ub(var);
        const bool has_lb = !is_neg_inf(lb);
        const bool has_ub = !is_pos_inf(ub);

        if (m_use_inequality_dual_constraints && has_lb != has_ub && !dual_constraint_expression.has_quadratic()) {
            // The bound dual mu = -expr is eliminated: mu >= 0 (lower bound) or mu <= 0 (upper bound)
            // becomes the sense of the dual constraint, and bound * mu moves to the dual objective.
            const double bound = has_lb ? lb : ub;
            m_dual_objective += -bound * dual_constraint_expression.affine();
            m_dual_variables_for_lower_bounds[index].reset();
            m_dual_variables_for_upper_bounds[index].reset();
            m_dual_constraints[index] = Ctr(env,
                                            TempCtr(
                                                    std::move(dual_constraint_expression.affine().linear()),
                                                    has_lb ? LessOrEqual : GreaterOrEqual,
                                                    -dual_constraint_expression.affine().constant()),
                                            "__dual_" + var.name());
            continue;
        }

        if (has_lb) {
            dual_constraint_expression += *m_dual_variables_for_lower_bounds[index];
            m_dual_objective += lb * *m_dual_variables_for_lower_bounds[index];
        }

        if (has_ub) {
            dual_constraint_expression += *m_dual_variables_for_upper_bounds[index];
            m_dual_objective += ub * *m_dual_variables_for_upper_bounds[index];
        }

        if (!dual_constraint_expression.has_quadratic()) {
            m_dual_constraints[index] = Ctr(env,
                                            TempCtr(
                                                    std::move(dual_constraint_expression.affine().linear()),
                                                    Equal,
                                                    -dual_constraint_expression.affine().constant()),
                                            "__dual_" + var.name());
        } else {
            m_dual_constraints[index] = QCtr(env,
                                             TempQCtr(
                                                     std::move(dual_constraint_expression),
                                                     Equal),
                                             "__dual_" + var.name());
        }

    }

}

void idol::Reformulators::KKT::add_dual(idol::Model &t_destination, bool t_add_objective) {

    add_dual_variables(t_destination);
    add_dual_constraints(t_destination);

    if (t_add_objective) {
        add_dual_objective(t_destination);
    }

}

void idol::Reformulators::KKT::add_dual_variables(idol::Model &t_destination) {
    m_dual_exported = true;

    for (const auto& opt_dual_var : m_dual_variables_for_constraints) {
        if (opt_dual_var.has_value()) {
            t_destination.add(*opt_dual_var);
        }
    }

    for (const auto& opt_dual_var : m_dual_variables_for_qconstraints) {
        if (opt_dual_var.has_value()) {
            t_destination.add(*opt_dual_var);
        }
    }

    for (const auto& opt_dual_var : m_dual_variables_for_lower_bounds) {
        if (opt_dual_var.has_value()) {
            t_destination.add(*opt_dual_var);
        }
    }

    for (const auto& opt_dual_var : m_dual_variables_for_upper_bounds) {
        if (opt_dual_var.has_value()) {
            t_destination.add(*opt_dual_var);
        }
    }

}

void idol::Reformulators::KKT::add_dual_constraints(idol::Model &t_destination) {
    m_dual_exported = true;

    for (const auto& opt_dual_ctr : m_dual_constraints) {
        if (opt_dual_ctr.has_value()) {
            if (std::holds_alternative<Ctr>(*opt_dual_ctr)) {
                t_destination.add(std::get<Ctr>(*opt_dual_ctr));
            } else {
                t_destination.add(std::get<QCtr>(*opt_dual_ctr));
            }
        }
    }

}

void idol::Reformulators::KKT::add_dual_objective(idol::Model &t_destination) {
    m_dual_exported = true;
    t_destination.set_obj_expr(t_destination.get_obj_expr() - m_dual_objective);
}

void idol::Reformulators::KKT::add_coupling(idol::Model &t_destination) {
    add_coupling_variables(t_destination);
    add_coupling_constraints(t_destination);
}

void idol::Reformulators::KKT::add_coupling_variables(idol::Model &t_destination) {

    for (const auto& var : m_primal.vars()) {

        if (m_primal_variable_indicator(var)) {
            continue;
        }

        const double lb = m_primal.get_var_lb(var);
        const double ub = m_primal.get_var_ub(var);
        const auto type = m_primal.get_var_type(var);

        t_destination.add(var, TempVar(lb, ub, type, 0, LinExpr<Ctr>()));

    }

}

void idol::Reformulators::KKT::add_coupling_constraints(idol::Model &t_destination) {

    for (const auto& ctr : m_primal.ctrs()) {

        if (m_primal_constraint_indicator(ctr)) {
            continue;
        }

        const auto& row = m_primal.get_ctr_row(ctr);
        const double rhs = m_primal.get_ctr_rhs(ctr);
        const auto type = m_primal.get_ctr_type(ctr);

        t_destination.add(ctr, TempCtr(LinExpr(row), type, rhs));

    }

    for (const auto& qctr : m_primal.qctrs()) {

        if (m_primal_qconstraint_indicator(qctr)) {
            continue;
        }

        const auto& expr = m_primal.get_qctr_expr(qctr);
        const auto type = m_primal.get_qctr_type(qctr);

        t_destination.add(qctr, TempQCtr(QuadExpr(expr), type));

    }

}

void idol::Reformulators::KKT::add_primal(idol::Model &t_destination, bool t_add_objective) {

    add_primal_variables(t_destination);
    add_primal_constraints(t_destination);

    if (t_add_objective) {
        add_primal_objective(t_destination);
    }

}

void idol::Reformulators::KKT::add_primal_variables(idol::Model &t_destination) {
    for (const auto& var : m_primal.vars()) {

        if (!m_primal_variable_indicator(var)) {
            continue;
        }

        const double lb = m_primal.get_var_lb(var);
        const double ub = m_primal.get_var_ub(var);
        const auto type = m_primal.get_var_type(var);

        t_destination.add(var, TempVar(lb, ub, type, 0, LinExpr<Ctr>()));
    }
}

void idol::Reformulators::KKT::add_primal_constraints(idol::Model &t_destination) {

    for (const auto& ctr : m_primal.ctrs()) {

        if (!m_primal_constraint_indicator(ctr)) {
            continue;
        }

        const auto& row = m_primal.get_ctr_row(ctr);
        const double rhs = m_primal.get_ctr_rhs(ctr);
        const auto type = m_primal.get_ctr_type(ctr);

        t_destination.add(ctr, TempCtr(LinExpr(row), type, rhs));
    }

    for (const auto& qctr : m_primal.qctrs()) {

        if (!m_primal_qconstraint_indicator(qctr)) {
            continue;
        }

        const auto& expr = m_primal.get_qctr_expr(qctr);
        const auto type = m_primal.get_qctr_type(qctr);

        t_destination.add(qctr, TempQCtr(QuadExpr(expr), type));
    }
}

void idol::Reformulators::KKT::add_primal_objective(idol::Model &t_destination) {
    t_destination.set_obj_expr(m_primal_objective);
}

void idol::Reformulators::KKT::add_strong_duality_reformulation(idol::Model &t_destination) {

    add_primal_variables(t_destination);
    add_dual_variables(t_destination);

    add_primal_constraints(t_destination);
    add_dual_constraints(t_destination);

    auto duality_gap = m_primal_objective - m_dual_objective;

    if (duality_gap.has_quadratic()) {
        t_destination.add_qctr(std::move(duality_gap), LessOrEqual, "__strong_duality");
    } else {
        t_destination.add_ctr(std::move(duality_gap.affine()) <= 0, "__strong_duality");
    }
}

void idol::Reformulators::KKT::add_kkt_reformulation(idol::Model &t_destination,
                                                     bool t_use_sos1) {

    use_bound_duals();

    add_primal_variables(t_destination);
    add_dual_variables(t_destination);

    add_primal_constraints(t_destination);
    add_dual_constraints(t_destination);

    const auto add_qctr =
            [&](const AffExpr<Var>& t_ctr_expr, const Var& t_dual_var, std::string t_name) {
                t_destination.add_qctr(t_ctr_expr * t_dual_var, Equal, std::move(t_name));
            };

    const auto add_sos1 =
            [&](const AffExpr<Var>& t_ctr_expr, const Var& t_dual_var, std::string t_name) {
                const auto slack = t_destination.add_var(-Inf, Inf, Continuous, 0, "__slack_" + t_name);
                t_destination.add_ctr(t_ctr_expr == slack, t_name);
                t_destination.add_sosctr(true, { slack, t_dual_var }, {1, 2}, "__complementarity_" + std::move(t_name));
            };

    for (const auto& ctr : m_primal.ctrs())  {

        if (!m_primal_constraint_indicator(ctr)) {
            continue;
        }

        const auto type = m_primal.get_ctr_type(ctr);

        if (type == Equal) {
            continue;
        }

        const auto index = m_primal.get_ctr_index(ctr);
        const auto& row = m_primal.get_ctr_row(ctr);
        const auto rhs = m_primal.get_ctr_rhs(ctr);

        const auto& dual_var = *m_dual_variables_for_constraints[index];
        const auto ctr_expr = row - rhs;

        if (t_use_sos1) {
            add_sos1(ctr_expr, dual_var, ctr.name());
        } else {
            add_qctr(ctr_expr, dual_var, ctr.name());
        }

    }

    for (const auto& var : m_primal.vars()) {
        if (!m_primal_variable_indicator(var)) {
            continue;
        }
        const auto index = m_primal.get_var_index(var);
        const double lb = m_primal.get_var_lb(var);
        const double ub = m_primal.get_var_ub(var);

        if (!is_neg_inf(lb)) {

            const auto& dual_var = *m_dual_variables_for_lower_bounds[index];
            const auto ctr_expr = var - lb;
            auto name = "lb_" + var.name();

            if (t_use_sos1) {
                add_sos1(ctr_expr, dual_var, std::move(name));
            } else {
                add_qctr(ctr_expr, dual_var, std::move(name));
            }
        }

        if (!is_pos_inf(ub)) {

            const auto& dual_var = *m_dual_variables_for_upper_bounds[index];
            const auto ctr_expr = var - ub;
            auto name = "ub_" + var.name();

            if (t_use_sos1) {
                add_sos1(ctr_expr, dual_var, std::move(name));
            } else {
                add_qctr(ctr_expr, dual_var, std::move(name));
            }

        }

    }

}

void idol::Reformulators::KKT::add_kkt_reformulation(idol::Model &t_destination,
                                                     idol::Reformulators::KKT::BoundProvider &t_bound_provider) {

    // A variable with a single finite bound keeps an inequality dual constraint, without a dual variable for its
    // bound: the bound dual is the reduced cost of the variable, written as an expression of the other duals.

    add_primal_variables(t_destination);
    add_dual_variables(t_destination);

    add_primal_constraints(t_destination);
    add_dual_constraints(t_destination);

    t_bound_provider.m_model = &m_primal;

    for (const auto& ctr : m_primal.ctrs())  {

        if (!m_primal_constraint_indicator(ctr)) {
            continue;
        }

        const auto type = m_primal.get_ctr_type(ctr);

        if (type == Equal) {
            continue;
        }

        const auto index = m_primal.get_ctr_index(ctr);
        const auto& dual_var = *m_dual_variables_for_constraints[index];
        const auto& row = m_primal.get_ctr_row(ctr);
        const auto rhs = m_primal.get_ctr_rhs(ctr);

        const auto z = t_destination.add_var(0, 1, Binary, 0, "__complementarity_aux_" + ctr.name());

        if (type == LessOrEqual) {

            t_destination.add_ctr(dual_var >= t_bound_provider.get_ctr_dual_lb(ctr) * z, "__complementarity_" + dual_var.name());
            t_destination.add_ctr(row - rhs >= t_bound_provider.get_ctr_slack_lb(ctr) * (1 - z), "__complementarity_" + ctr.name());
        } else {

            t_destination.add_ctr(dual_var <= t_bound_provider.get_ctr_dual_ub(ctr) * z, "__complementarity_" + dual_var.name());
            t_destination.add_ctr(row - rhs <= t_bound_provider.get_ctr_slack_ub(ctr) * (1 - z), "__complementarity_" + ctr.name());
        }

    }

    for (const auto& var : m_primal.vars()) {
        if (!m_primal_variable_indicator(var)) {
            continue;
        }
        const auto index = m_primal.get_var_index(var);
        const double lb = m_primal.get_var_lb(var);
        const double ub = m_primal.get_var_ub(var);
        const double user_lb = t_bound_provider.get_var_lb(var);
        const double user_ub = t_bound_provider.get_var_ub(var);
        const double slack_bound = user_ub - user_lb;

        if (is_neg_inf(lb) && is_pos_inf(ub)) {
            continue;
        }

        if (is_neg_inf(user_lb) || is_pos_inf(user_ub)) {
            throw Exception("KKT reformulation requires finite bounds on variable " + var.name() + "; provide them with the @LB_PRIMAL and @UB_PRIMAL sections of a bound-provider file.");
        }

        if (!is_neg_inf(lb)) {
            const auto dual = bound_dual_expression(t_destination, m_dual_variables_for_lower_bounds[index], index);
            const auto z = t_destination.add_var(0, 1, Binary, 0, "__complementarity_aux_lb_" + var.name());

            t_destination.add_ctr(dual <= t_bound_provider.get_var_lb_dual_ub(var) * z);
            t_destination.add_ctr(var - lb <= slack_bound * (1 - z));
        }

        if (!is_pos_inf(ub)) {
            const auto dual = bound_dual_expression(t_destination, m_dual_variables_for_upper_bounds[index], index);
            const auto z = t_destination.add_var(0, 1, Binary, 0, "__complementarity_aux_ub_" + var.name());

            t_destination.add_ctr(dual >= t_bound_provider.get_var_ub_dual_lb(var) * z);
            t_destination.add_ctr(var - ub >= -slack_bound * (1 - z));
        }

    }

    t_bound_provider.m_model = nullptr;

}

idol::AffExpr<idol::Var> idol::Reformulators::KKT::bound_dual_expression(const Model& t_destination,
                                                                        const std::optional<Var>& t_bound_dual,
                                                                        unsigned int t_var_index) const {

    if (t_bound_dual) {
        return *t_bound_dual;
    }

    // The dual constraint row <= rhs (lower bound) or row >= rhs (upper bound) is mu = rhs - row with mu >= 0 or
    // mu <= 0, respectively.
    const auto& dual_ctr = std::get<Ctr>(*m_dual_constraints[t_var_index]);
    AffExpr<Var> result = t_destination.get_ctr_rhs(dual_ctr);
    result -= t_destination.get_ctr_row(dual_ctr);
    return result;
}

void idol::Reformulators::KKT::add_bounds_on_dual_variables(idol::Model &t_destination, idol::Reformulators::KKT::BoundProvider &t_bound_provider) {

    for (const auto& ctr : m_primal.ctrs())  {

        if (!m_primal_constraint_indicator(ctr)) {
            continue;
        }

        const auto index = m_primal.get_ctr_index(ctr);
        const auto& dual_var = *m_dual_variables_for_constraints[index];

        if (is_neg_inf(t_destination.get_var_lb(dual_var))) {
            t_destination.set_var_lb(dual_var, t_bound_provider.get_ctr_dual_lb(ctr));
        }

        if (is_pos_inf(t_destination.get_var_ub(dual_var))) {
            t_destination.set_var_ub(dual_var, t_bound_provider.get_ctr_dual_ub(ctr));
        }

    }

}

const idol::Var &idol::Reformulators::KKT::get_dual_var(const idol::Ctr &t_ctr) const {

    const auto index = m_primal.get_ctr_index(t_ctr);

    if (!m_dual_variables_for_constraints[index]) {
        throw Exception("The constraint is not part of the primal problem.");
    }

    return *m_dual_variables_for_constraints[index];
}

const idol::Var &idol::Reformulators::KKT::get_dual_var_lb(const idol::Var &t_var) const {

    throw_if_inequality_dual_constraints();

    const auto index = m_primal.get_var_index(t_var);

    if (!m_primal_variable_indicator(t_var)) {
        throw Exception("The variable is not part of the primal problem.");
    }

    return *m_dual_variables_for_lower_bounds[index];

}

const idol::Var &idol::Reformulators::KKT::get_dual_var_ub(const idol::Var &t_var) const {

    throw_if_inequality_dual_constraints();

    const auto index = m_primal.get_var_index(t_var);

    if (!m_primal_variable_indicator(t_var)) {
        throw Exception("The variable is not part of the primal problem.");
    }

    return *m_dual_variables_for_upper_bounds[index];

}

const std::variant<idol::Ctr, idol::QCtr> &idol::Reformulators::KKT::get_dual_ctr(const idol::Var &t_var) const {

    const auto index = m_primal.get_var_index(t_var);

    if (!m_dual_constraints[index]) {
        throw Exception("The variable is not part of the primal problem.");
    }

    return *m_dual_constraints[index];

}

void idol::Reformulators::KKT::BoundProviderMap::set(Map<std::string, double>& t_map, std::string const& t_name, double t_value) {
    auto [it, success] = t_map.emplace(t_name, t_value);
    if (!success) {
        throw Exception("Duplicated bounds for " + t_name + ".");
    }
}

double idol::Reformulators::KKT::BoundProviderMap::get_ctr_dual_lb(const Ctr& t_ctr) {
    if (auto it = m_ctr_dual_lb.find(t_ctr.name()); it != m_ctr_dual_lb.end()) {
        return it->second;
    }
    auto it = m_ctr_dual.find(t_ctr.name());
    if (it == m_ctr_dual.end()) {
        throw Exception("No bound for dual variable associated to " + t_ctr.name() + " was found.");
    }
    return it->second;
}

double idol::Reformulators::KKT::BoundProviderMap::get_ctr_dual_ub(const Ctr& t_ctr) {
    if (auto it = m_ctr_dual_ub.find(t_ctr.name()); it != m_ctr_dual_ub.end()) {
        return it->second;
    }
    auto it = m_ctr_dual.find(t_ctr.name());
    if (it == m_ctr_dual.end()) {
        throw Exception("No bound for dual variable associated to " + t_ctr.name() + " was found.");
    }
    return it->second;
}

double idol::Reformulators::KKT::BoundProviderMap::get_ctr_slack_lb(const Ctr& t_ctr) {
    auto it = m_ctr_slack.find(t_ctr.name());
    if (it == m_ctr_slack.end()) {
        throw Exception("No bound for slack associated to " + t_ctr.name() + " was found.");
    }
    return it->second;
}

double idol::Reformulators::KKT::BoundProviderMap::get_ctr_slack_ub(const Ctr& t_ctr) {
    auto it = m_ctr_slack.find(t_ctr.name());
    if (it == m_ctr_slack.end()) {
        throw Exception("No bound for slack associated to " + t_ctr.name() + " was found.");
    }
    return it->second;
}

double idol::Reformulators::KKT::BoundProviderMap::get_var_lb_dual_ub(const Var& t_var) {
    auto it = m_var_lb_dual.find(t_var.name());
    if (it == m_var_lb_dual.end()) {
        throw Exception("No bound for dual associated to the lower bound of " + t_var.name() + " was found.");
    }
    return it->second;
}

double idol::Reformulators::KKT::BoundProviderMap::get_var_ub_dual_lb(const Var& t_var) {
    auto it = m_var_ub_dual.find(t_var.name());
    if (it == m_var_ub_dual.end()) {
        throw Exception("No bound for dual associated to the upper bound of " + t_var.name() + " was found.");
    }
    return it->second;
}

double idol::Reformulators::KKT::BoundProviderMap::get_var_lb(const Var& t_var) {
    auto it = m_var_lb.find(t_var.name());
    if (it != m_var_lb.end()) {
        return it->second;
    }
    return BoundProvider::get_var_lb(t_var);
}

double idol::Reformulators::KKT::BoundProviderMap::get_var_ub(const Var& t_var) {
    auto it = m_var_ub.find(t_var.name());
    if (it != m_var_ub.end()) {
        return it->second;
    }
    return BoundProvider::get_var_ub(t_var);
}

idol::Reformulators::KKT::BoundProvider* idol::Reformulators::KKT::BoundProviderMap::clone() const {
    return new BoundProviderMap(*this);
}

idol::Reformulators::KKT::BoundProviderConstant::BoundProviderConstant(double t_bound) : m_bound(t_bound) {
    if (!std::isfinite(t_bound) || t_bound <= 0.) {
        throw Exception("A uniform KKT bound must be finite and strictly positive.");
    }
}

idol::Reformulators::KKT::BoundProviderMap idol::Reformulators::KKT::BoundProviderMap::from_file(const std::string& t_filename) {

    BoundProviderMap result;

    std::ifstream file(t_filename);

    if (!file.is_open()) {
        throw Exception("Could not open file " + t_filename + ".");
    }

    enum Section { Unknown, CtrDual, CtrDualLb, CtrDualUb, CtrPrimal, LbDual, LbPrimal, UbDual, UbPrimal };

    std::string line;
    Section current = Unknown;
    while (std::getline(file, line)) {

        if (line.empty()) {
            continue;
        }

        if (line[0] == '@') {
            if (line == "@CTR_DUAL") current = CtrDual;
            else if (line == "@CTR_DUAL_LB") current = CtrDualLb;
            else if (line == "@CTR_DUAL_UB") current = CtrDualUb;
            else if (line == "@CTR_PRIMAL") current = CtrPrimal;
            else if (line == "@LB_DUAL") current = LbDual;
            else if (line == "@LB_PRIMAL") current = LbPrimal;
            else if (line == "@UB_DUAL") current = UbDual;
            else if (line == "@UB_PRIMAL") current = UbPrimal;
            else throw Exception("Unknown section: " + line);
            continue;
        }

        std::istringstream iss(line);
        std::string name;
        double value;

        if (!(iss >> name >> value))
            throw Exception("Invalid line: " + line);

        switch (current) {
            case CtrDual:   result.m_ctr_dual[name] = value; break;
            case CtrDualLb: result.m_ctr_dual_lb[name] = value; break;
            case CtrDualUb: result.m_ctr_dual_ub[name] = value; break;
            case CtrPrimal: result.m_ctr_slack[name] = value; break;
            case LbDual:    result.m_var_lb_dual[name]    = value; break;
            case LbPrimal:  result.m_var_lb[name]  = value; break;
            case UbDual:    result.m_var_ub_dual[name]    = value; break;
            case UbPrimal:  result.m_var_ub[name]  = value; break;
            default: throw Exception("Entry outside of a section: " + line);
        }
    }

    file.close();

    return result;
}
