//
// Created by Henri on 23/12/2026.
//
#include "idol/robust/modeling/deduce_second_stage_bounds.h"
#include "idol/mixed-integer/optimizers/presolve/OptimalityBoundTightening.h"
#include "idol/mixed-integer/optimizers/presolve/OneRowBoundTightening.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include <algorithm>
#include <unordered_set>

namespace {

    // The range of t_coefficient * t_x * t_y with t_x in [t_x_lb, t_x_ub] and t_y in [t_y_lb, t_y_ub].
    std::pair<double, double> product_range(double t_coefficient, double t_x_lb, double t_x_ub, double t_y_lb, double t_y_ub) {
        if (idol::is_inf(t_x_lb) || idol::is_inf(t_x_ub) || idol::is_inf(t_y_lb) || idol::is_inf(t_y_ub)) {
            return { -idol::Inf, idol::Inf };
        }
        const double corners[] = { t_x_lb * t_y_lb, t_x_lb * t_y_ub, t_x_ub * t_y_lb, t_x_ub * t_y_ub };
        const double lo = t_coefficient * *std::min_element(corners, corners + 4);
        const double hi = t_coefficient * *std::max_element(corners, corners + 4);
        return { std::min(lo, hi), std::max(lo, hi) };
    }

}

std::vector<idol::Robust::SecondStageBound>
idol::Robust::deduce_second_stage_bounds(const Model& t_model,
                                         const Description& t_robust_description,
                                         const Bilevel::Description& t_bilevel_description,
                                         const PrimalPoint* t_first_stage) {

    const auto& uncertainty_set = t_robust_description.uncertainty_set();
    const auto is_second_stage = [&](const Var& t_var) { return t_model.has(t_var) && t_bilevel_description.is_lower(t_var); };

    std::vector<SecondStageBound> result;
    const auto original_bounds = [&]() {
        for (const auto& var : t_model.vars()) {
            if (is_second_stage(var)) { result.push_back({ var, t_model.get_var_lb(var), t_model.get_var_ub(var) }); }
        }
        return result;
    };

    if (t_model.get_obj_expr().has_quadratic() || t_model.qctrs().size() != 0 || t_model.sosctrs().size() != 0) {
        return original_bounds();
    }

    // The rows of the model, in which the uncertainty variables (and the products with them) are variables.
    Model rows(t_model.env());
    for (const auto& var : t_model.vars()) {
        double lb = t_model.get_var_lb(var), ub = t_model.get_var_ub(var);
        if (t_first_stage && !is_second_stage(var)) { lb = ub = t_first_stage->get(var); }
        rows.add(var, TempVar(lb, ub, t_model.get_var_type(var), 0., LinExpr<Ctr>()));
    }
    for (const auto& var : uncertainty_set.vars()) {
        if (rows.has(var)) { continue; }
        rows.add(var, TempVar(uncertainty_set.get_var_lb(var), uncertainty_set.get_var_ub(var), uncertainty_set.get_var_type(var), 0., LinExpr<Ctr>()));
    }

    std::unordered_set<unsigned int> with_uncertain_coefficient;
    for (const auto& ctr : t_model.ctrs()) {
        LinExpr<Var> row = t_model.get_ctr_row(ctr);
        for (const auto& [uncertainty, coefficient] : t_robust_description.uncertain_rhs(ctr)) {
            row -= coefficient * uncertainty;
        }
        for (const auto& [var, uncertain_coefficient] : t_robust_description.uncertain_mat_coeffs(ctr)) {
            if (is_second_stage(var)) { with_uncertain_coefficient.insert(var.id()); }
            for (const auto& [uncertainty, coefficient] : uncertain_coefficient) {
                const auto [lb, ub] = product_range(coefficient, rows.get_var_lb(var), rows.get_var_ub(var),
                                                    rows.get_var_lb(uncertainty), rows.get_var_ub(uncertainty));
                row += rows.add_var(lb, ub, Continuous, 0.);
            }
        }
        rows.add_ctr(TempCtr(std::move(row), t_model.get_ctr_type(ctr), t_model.get_ctr_rhs(ctr)));
    }

    // The costs of the second-stage variables over the box of the uncertainty set.
    LinExpr<Var> lower, upper;
    for (const auto& var : t_model.vars()) {
        if (!is_second_stage(var)) { continue; }
        double lo = t_model.get_var_obj(var), hi = lo;
        for (const auto& [uncertainty, coefficient] : t_robust_description.uncertain_obj(var)) {
            const auto [a, b] = product_range(coefficient, 1., 1., uncertainty_set.get_var_lb(uncertainty), uncertainty_set.get_var_ub(uncertainty));
            lo += a;
            hi += b;
        }
        if (lo != 0.) { lower += lo * var; }
        if (hi != 0.) { upper += hi * var; }
    }

    // Feasibility-based bounds hold at every feasible (first stage, scenario, recourse), so that they may tighten any
    // variable of the rows; optimality-based ones only those of the second stage.
    Presolvers::OneRowBoundTightening feasibility;
    auto optimality = Presolvers::OptimalityBoundTightening()
            .with_cost_range(std::move(lower), std::move(upper))
            .with_protected_variables([&](const Var& t_var) {
                return !is_second_stage(t_var) || with_uncertain_coefficient.count(t_var.id()) > 0;
            });
    for (unsigned int round = 0; round < 100; ++round) {
        const auto by_feasibility = feasibility.execute(rows);
        if (by_feasibility == Presolvers::Status::Infeasible) { return original_bounds(); }
        const auto by_optimality = optimality.execute(rows);
        if (by_feasibility != Presolvers::Status::Modified && by_optimality != Presolvers::Status::Modified) { break; }
    }

    for (const auto& var : t_model.vars()) {
        if (is_second_stage(var)) { result.push_back({ var, rows.get_var_lb(var), rows.get_var_ub(var) }); }
    }

    return result;
}
