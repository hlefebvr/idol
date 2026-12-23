//
// Created by Henri on 23/12/2026.
//
#include "idol/mixed-integer/optimizers/presolve/OptimalityBoundTightening.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/objects/Env.h"
#include <cmath>
#include <iostream>

namespace {

// Bounds deduced from optimality keep the primal space: points and cuts are unchanged, but the duals of the original
// model are not those of the reduced one.
class OptimalityBoundTighteningTransformation final : public idol::Presolvers::Transformation {
public:
    void recover_primal(idol::PrimalPoint&) const override {}
    void forward_primal(idol::PrimalPoint&) const override {}
    void forward_cut(idol::TempCtr&) const override {}
    double recover_primal_ray(const idol::Var&, double t_value) const override { return t_value; }
};

}

idol::Presolvers::OptimalityBoundTightening&
idol::Presolvers::OptimalityBoundTightening::with_cost_range(LinExpr<Var> t_lower, LinExpr<Var> t_upper) {
    m_cost_range = std::make_pair(std::move(t_lower), std::move(t_upper));
    return *this;
}

std::optional<double> idol::Presolvers::OptimalityBoundTightening::deduce_bound(const Model& t_model,
                                                                               const Var& t_var,
                                                                               double t_direction) const {

    // With v = t_direction * u, the rule is that of the upper bound of u.
    const double tol_integer = t_model.env().get_tol_integer();
    std::optional<double> result;
    for (const auto& [ctr, coefficient] : t_model.get_var_column(t_var)) {
        if (is_zero(coefficient, Tolerance::Sparsity)) continue;
        const auto type = t_model.get_ctr_type(ctr);
        if (type == Equal) return std::nullopt;
        const double sign = type == GreaterOrEqual ? 1. : -1.;
        const double a = t_direction * sign * coefficient;
        if (a <= 0.) return std::nullopt; // increasing u tightens this row

        LinExpr<Var> rest = t_model.get_ctr_row(ctr);
        if (sign < 0.) { rest = -rest; }
        rest.remove(t_var);
        const double least = get_min_activity(t_model, rest);
        if (is_neg_inf(least)) return std::nullopt;

        // a u + rest >= rhs holds for every value of the other variables once a u >= rhs - least.
        const double bound = (sign * t_model.get_ctr_rhs(ctr) - least) / a;
        result = result ? std::max(*result, bound) : bound;
    }

    // u is decreased until one of its rows binds, or until its lower bound (t_direction * the bound of v on the other
    // side). Without rows nor lower bound, it is unbounded below.
    const double other = t_direction > 0 ? t_model.get_var_lb(t_var) : -t_model.get_var_ub(t_var);
    if (!result && is_inf(other)) return std::nullopt;
    double bound = !result ? other : is_inf(other) ? *result : std::max(*result, other);
    if (t_model.get_var_type(t_var) != Continuous) {
        bound = std::ceil(bound - tol_integer);
    }
    return t_direction * bound;
}

idol::Presolvers::Status idol::Presolvers::OptimalityBoundTightening::execute(Model& t_model) {

    if (t_model.get_obj_expr().has_quadratic() || t_model.qctrs().size() != 0 || t_model.sosctrs().size() != 0) {
        throw Exception("Optimality bound tightening does not support quadratic or SOS structures.");
    }

    const double tol_feasibility = t_model.env().get_tol_feasibility();
    const auto& objective = t_model.get_obj_expr().affine().linear();
    const auto& lower = m_cost_range ? m_cost_range->first : objective;
    const auto& upper = m_cost_range ? m_cost_range->second : objective;

    unsigned int changes = 0;
    for (const auto& var : t_model.vars()) {

        if (is_interrupted()) return Status::Interrupted;
        if (m_is_protected && m_is_protected(var)) continue;

        // Decreasing v never increases the objective if its least cost is nonnegative.
        if (lower.get(var) >= 0.) {
            if (const auto bound = deduce_bound(t_model, var, 1.); bound && *bound < t_model.get_var_ub(var) - tol_feasibility) {
                t_model.set_var_ub(var, *bound);
                ++changes;
            }
        }

        if (upper.get(var) <= 0.) {
            if (const auto bound = deduce_bound(t_model, var, -1.); bound && *bound > t_model.get_var_lb(var) + tol_feasibility) {
                t_model.set_var_lb(var, *bound);
                ++changes;
            }
        }

    }

    m_n_total_changes += changes;

    return changes > 0 ? Status::Modified : Status::Unchanged;
}

std::unique_ptr<idol::Presolvers::Transformation> idol::Presolvers::OptimalityBoundTightening::take_transformation() {
    return m_n_total_changes > 0 ? std::make_unique<OptimalityBoundTighteningTransformation>() : nullptr;
}

void idol::Presolvers::OptimalityBoundTightening::log_after_termination() const {
    AbstractPresolver::log_after_termination();

    std::cout << "Optimality bound tightening: " << m_n_total_changes;

}

idol::Presolvers::AbstractPresolver* idol::Presolvers::OptimalityBoundTightening::clone() const {
    return new OptimalityBoundTightening(*this);
}
