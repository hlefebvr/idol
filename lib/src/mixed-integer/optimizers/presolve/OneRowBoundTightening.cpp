//
// Created by Henri on 02/04/2026.
//
#include "idol/mixed-integer/optimizers/presolve/OneRowBoundTightening.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/objects/Env.h"

std::pair<unsigned int, bool> idol::Presolvers::OneRowBoundTightening::process_less_or_equal(Model& t_model, const LinExpr<Var>& t_row, double t_rhs) {

    unsigned int result = 0;

    const auto& env = t_model.env();
    const double tol_feasibility = env.get_tol_feasibility();

    const double tol_integer = env.get_tol_integer();
    const double min_activity = get_min_activity(t_model, t_row);
    if (!is_neg_inf(min_activity) && min_activity > t_rhs + tol_feasibility)
        return { 0, true };

    for (const auto& [var, coefficient] : t_row) {

        if (is_zero(coefficient, Tolerance::Sparsity)) continue;
        if (m_protected_variables && var.get(*m_protected_variables)) continue;

        long double residual = 0.;
        bool residual_is_unbounded = false;
        for (const auto& [other, other_coefficient] : t_row) {
            if (other.id() == var.id()) continue;
            if (is_zero(other_coefficient, Tolerance::Sparsity)) continue;
            const double bound = other_coefficient > 0
                                 ? t_model.get_var_lb(other)
                                 : t_model.get_var_ub(other);
            if ((other_coefficient > 0 && is_neg_inf(bound)) ||
                (other_coefficient < 0 && is_pos_inf(bound))) {
                residual_is_unbounded = true;
                break;
            }
            residual += other_coefficient * bound;
        }
        if (residual_is_unbounded) continue;
        if (residual <= -Inf || residual >= Inf) continue;

        const double candidate = static_cast<double>((t_rhs - residual) / coefficient);
        if (!std::isfinite(candidate) || is_inf(candidate)) continue;
        if (coefficient > 0) {
            double new_ub = candidate;
            if (t_model.get_var_type(var) != Continuous)
                new_ub = std::floor(new_ub + tol_integer);
            if (new_ub < t_model.get_var_lb(var) - tol_feasibility) return { result, true };
            if (new_ub < t_model.get_var_ub(var) - tol_feasibility) {
                t_model.set_var_ub(var, new_ub);
                ++result;
            }
        } else {
            double new_lb = candidate;
            if (t_model.get_var_type(var) != Continuous)
                new_lb = std::ceil(new_lb - tol_integer);
            if (new_lb > t_model.get_var_ub(var) + tol_feasibility) return { result, true };
            if (new_lb > t_model.get_var_lb(var) + tol_feasibility) {
                t_model.set_var_lb(var, new_lb);
                ++result;
            }
        }

    }

    return { result, false };
}

idol::Presolvers::Status idol::Presolvers::OneRowBoundTightening::execute(Model& t_model) {

    unsigned int changes = 0;

    for (const auto& ctr : t_model.ctrs()) {

        if (is_interrupted()) return Status::Interrupted;

        if (m_protected_constraints && ctr.get(*m_protected_constraints)) continue;

        const auto type = t_model.get_ctr_type(ctr);
        const auto& row = t_model.get_ctr_row(ctr);
        const auto rhs = t_model.get_ctr_rhs(ctr);

        std::pair<unsigned int, bool> result;
        switch (type) {
            case LessOrEqual:
                result = process_less_or_equal(t_model, row, rhs);
                changes += result.first;
                if (result.second) return Status::Infeasible;
                break;
            case GreaterOrEqual:
                result = process_less_or_equal(t_model, -row, -rhs);
                changes += result.first;
                if (result.second) return Status::Infeasible;
                break;
            case Equal:
                result = process_less_or_equal(t_model, row, rhs);
                changes += result.first;
                if (result.second) return Status::Infeasible;
                result = process_less_or_equal(t_model, -row, -rhs);
                changes += result.first;
                if (result.second) return Status::Infeasible;
                break;
        }

    }

    m_n_total_changes += changes;

    return changes > 0 ? Status::Modified : Status::Unchanged;

}

void idol::Presolvers::OneRowBoundTightening::log_after_termination() const {
    AbstractPresolver::log_after_termination();

    std::cout << "One row bound tightening: " << m_n_total_changes;

}

idol::Presolvers::AbstractPresolver* idol::Presolvers::OneRowBoundTightening::clone() const {
    return new OneRowBoundTightening(*this);
}
