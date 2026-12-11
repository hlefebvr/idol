//
// Created by Henri on 02/04/2026.
//
#include "idol/mixed-integer/optimizers/presolve/AbstractPresolver.h"

#include "idol/mixed-integer/modeling/models/Model.h"

idol::Presolvers::InfoAccess idol::Presolvers::AbstractPresolver::info_access() { return {}; }

double idol::Presolvers::AbstractPresolver::get_min_activity(const Model& t_model, const LinExpr<Var>& t_expr) {

    long double result = 0.;

    for (const auto& [var, coefficient] : t_expr) {

        if (is_zero(coefficient, Tolerance::Sparsity)) continue;
        if (coefficient > 0) {
            const double lb = t_model.get_var_lb(var);
            if (is_neg_inf(lb)) {
                return -Inf;
            }
            result += coefficient * lb;
        } else {
            const double ub = t_model.get_var_ub(var);
            if (is_pos_inf(ub)) {
                return -Inf;
            }
            result += coefficient * ub;
        }

    }

    return std::clamp<long double>(result, -Inf, Inf);
}

double idol::Presolvers::AbstractPresolver::get_max_activity(const Model& t_model, const LinExpr<Var>& t_expr) {

    long double result = 0.;

    for (const auto& [var, coefficient] : t_expr) {

        if (is_zero(coefficient, Tolerance::Sparsity)) continue;
        if (coefficient > 0) {
            const double ub = t_model.get_var_ub(var);
            if (is_pos_inf(ub)) {
                return Inf;
            }
            result += coefficient * ub;
        } else {
            const double lb = t_model.get_var_lb(var);
            if (is_neg_inf(lb)) {
                return Inf;
            }
            result += coefficient * lb;
        }

    }

    return std::clamp<long double>(result, -Inf, Inf);

}
