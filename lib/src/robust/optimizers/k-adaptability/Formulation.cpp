//
// Created by henri on 22.12.26.
//

#include "idol/robust/optimizers/k-adaptability/Formulation.h"
#include <algorithm>
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"

idol::Robust::KAdaptability::Formulation::Formulation(const Model& t_parent,
                                                      const Description& t_robust_description,
                                                      const Bilevel::Description& t_bilevel_description,
                                                      unsigned int t_n_policies)
    : m_parent(t_parent),
      m_robust_description(t_robust_description),
      m_bilevel_description(t_bilevel_description),
      m_n_policies(t_n_policies),
      m_model(t_parent.env()) {

    if (m_n_policies == 0) {
        throw Exception("K-adaptability requires at least one policy.");
    }
    if (m_parent.qctrs().size() > 0 || m_parent.sosctrs().size() > 0 || m_parent.get_obj_expr().has_quadratic()) {
        throw Exception("K-adaptability only supports linear models.");
    }

    add_first_stage_variables();
    add_policies();
    add_deterministic_constraints();

}

void idol::Robust::KAdaptability::Formulation::add_first_stage_variables() {

    for (const auto& var : m_parent.vars()) {
        if (is_first_stage(var)) {
            m_model.add(var, TempVar(m_parent.get_var_lb(var), m_parent.get_var_ub(var), m_parent.get_var_type(var),
                                     m_parent.get_var_obj(var), LinExpr<Ctr>()));
        }
    }

    m_epigraph = m_model.add_var(-Inf, Inf, Continuous, 1., "k_adaptability_epigraph");
    m_model.set_obj_const(m_parent.get_obj_expr().affine().constant());

}

void idol::Robust::KAdaptability::Formulation::add_policies() {

    m_policy_variables.resize(m_n_policies);

    for (unsigned int k = 0 ; k < m_n_policies ; ++k) {
        m_policy_variables[k].resize(m_parent.vars().size());
        for (const auto& var : m_parent.vars()) {
            if (is_first_stage(var)) {
                continue;
            }
            m_policy_variables[k][m_parent.get_var_index(var)] = m_model.add_var(m_parent.get_var_lb(var),
                                                                                 m_parent.get_var_ub(var),
                                                                                 m_parent.get_var_type(var),
                                                                                 0.,
                                                                                 var.name() + "_policy_" + std::to_string(k));
        }
    }

}

void idol::Robust::KAdaptability::Formulation::add_deterministic_constraints() {

    for (const auto& ctr : m_parent.ctrs()) {

        if (!m_robust_description.uncertain_mat_coeffs(ctr).empty() || !m_robust_description.uncertain_rhs(ctr).empty()) {
            m_scenario_constraints.emplace_back(ctr);
            continue;
        }

        const auto& row = m_parent.get_ctr_row(ctr);
        const auto type = m_parent.get_ctr_type(ctr);
        const double rhs = m_parent.get_ctr_rhs(ctr);
        const bool has_second_stage = std::any_of(row.begin(), row.end(), [this](const auto& t_term) { return !is_first_stage(t_term.first); });

        if (!has_second_stage) {
            m_model.add(ctr, TempCtr(LinExpr<Var>(row), type, rhs));
            continue;
        }

        for (unsigned int k = 0 ; k < m_n_policies ; ++k) {
            LinExpr<Var> lhs;
            for (const auto& [var, coefficient] : row) {
                lhs += coefficient * variable_of_policy(k, var);
            }
            m_model.add_ctr(TempCtr(std::move(lhs), type, rhs), ctr.name() + "_policy_" + std::to_string(k));
        }

    }

}

const idol::Var& idol::Robust::KAdaptability::Formulation::variable_of_policy(unsigned int t_policy, const Var& t_var) const {
    if (is_first_stage(t_var)) {
        return t_var;
    }
    return *m_policy_variables[t_policy][m_parent.get_var_index(t_var)];
}

idol::LinExpr<idol::Var> idol::Robust::KAdaptability::Formulation::second_stage_cost(unsigned int t_policy, const Point<Var>& t_scenario) const {

    LinExpr<Var> result;

    for (const auto& var : m_parent.vars()) {
        if (!is_first_stage(var)) {
            result += m_parent.get_var_obj(var) * variable_of_policy(t_policy, var);
        }
    }

    for (const auto& [var, coefficient] : m_robust_description.uncertain_obj()) {
        result += evaluate(coefficient, t_scenario) * variable_of_policy(t_policy, var);
    }

    return result;
}

idol::TempCtr idol::Robust::KAdaptability::Formulation::scenario_constraint(unsigned int t_policy, const Ctr& t_ctr, const Point<Var>& t_scenario) const {

    LinExpr<Var> lhs;
    for (const auto& [var, coefficient] : m_parent.get_ctr_row(t_ctr)) {
        lhs += coefficient * variable_of_policy(t_policy, var);
    }
    for (const auto& [var, coefficient] : m_robust_description.uncertain_mat_coeffs(t_ctr)) {
        lhs += evaluate(coefficient, t_scenario) * variable_of_policy(t_policy, var);
    }

    const double rhs = m_parent.get_ctr_rhs(t_ctr) + evaluate(m_robust_description.uncertain_rhs(t_ctr), t_scenario);

    return { std::move(lhs), m_parent.get_ctr_type(t_ctr), rhs };
}

std::list<idol::TempCtr> idol::Robust::KAdaptability::Formulation::scenario_constraints(unsigned int t_policy, const Point<Var>& t_scenario) const {

    std::list<TempCtr> result;

    result.emplace_back(*m_epigraph - second_stage_cost(t_policy, t_scenario), GreaterOrEqual, 0.);

    for (const auto& ctr : m_scenario_constraints) {
        result.emplace_back(scenario_constraint(t_policy, ctr, t_scenario));
    }

    return result;
}

void idol::Robust::KAdaptability::Formulation::add_scenario(unsigned int t_policy, const Point<Var>& t_scenario) {
    for (auto&& ctr : scenario_constraints(t_policy, t_scenario)) {
        m_model.add_ctr(std::move(ctr));
    }
}

idol::PrimalPoint idol::Robust::KAdaptability::Formulation::point_with_identical_policies(const Formulation& t_other,
                                                                                         const Point<Var>& t_point,
                                                                                         double t_epigraph) const {

    PrimalPoint result;
    result.set(*m_epigraph, t_epigraph);
    for (const auto& var : m_parent.vars()) {
        const double value = t_point.get(t_other.variable_of_policy(0, var));
        if (is_first_stage(var)) {
            result.set(var, value);
            continue;
        }
        for (unsigned int k = 0 ; k < m_n_policies ; ++k) {
            result.set(variable_of_policy(k, var), value);
        }
    }

    return result;
}

std::list<idol::AffExpr<idol::Var>> idol::Robust::KAdaptability::Formulation::violations(unsigned int t_policy, const Point<Var>& t_point) const {

    std::list<AffExpr<Var>> result;

    // The epigraph: d(u)^T y^k + (c(u) - c)^T x - eta
    AffExpr<Var> cost_violation = -t_point.get(*m_epigraph);
    for (const auto& var : m_parent.vars()) {
        if (!is_first_stage(var)) {
            cost_violation.constant() += m_parent.get_var_obj(var) * t_point.get(variable_of_policy(t_policy, var));
        }
    }
    for (const auto& [var, coefficient] : m_robust_description.uncertain_obj()) {
        cost_violation.linear() += t_point.get(variable_of_policy(t_policy, var)) * coefficient;
    }
    result.emplace_back(std::move(cost_violation));

    // The other scenario constraints: lhs(u) - rhs(u) for a "<=" row, its opposite for a ">=" row.
    for (const auto& ctr : m_scenario_constraints) {

        AffExpr<Var> lhs_minus_rhs = -m_parent.get_ctr_rhs(ctr);
        lhs_minus_rhs.linear() -= m_robust_description.uncertain_rhs(ctr);
        for (const auto& [var, coefficient] : m_parent.get_ctr_row(ctr)) {
            lhs_minus_rhs.constant() += coefficient * t_point.get(variable_of_policy(t_policy, var));
        }
        for (const auto& [var, coefficient] : m_robust_description.uncertain_mat_coeffs(ctr)) {
            lhs_minus_rhs.linear() += t_point.get(variable_of_policy(t_policy, var)) * coefficient;
        }

        const auto type = m_parent.get_ctr_type(ctr);
        if (type == LessOrEqual || type == Equal) {
            result.emplace_back(lhs_minus_rhs);
        }
        if (type == GreaterOrEqual || type == Equal) {
            result.emplace_back(-lhs_minus_rhs);
        }

    }

    return result;
}

std::vector<unsigned int> idol::Robust::KAdaptability::Formulation::candidate_policies(unsigned int t_n_active_policies) const {
    const unsigned int n_candidates = std::min(t_n_active_policies + 1, m_n_policies);
    std::vector<unsigned int> result(n_candidates);
    for (unsigned int k = 0 ; k < n_candidates ; ++k) {
        result[k] = k;
    }
    return result;
}
