//
// Created by Henri on 23/12/2026.
//

#ifndef IDOL_OPTIMALITYBOUNDTIGHTENING_H
#define IDOL_OPTIMALITYBOUNDTIGHTENING_H

#include "AbstractPresolver.h"
#include "idol/mixed-integer/modeling/expressions/LinExpr.h"
#include <functional>
#include <optional>

namespace idol::Presolvers {
    class OptimalityBoundTightening;
}

/**
 * Bounds deduced from optimality (minimization): the reduced model keeps at least one optimal point of the original
 * model, for every objective whose linear coefficients lie in a given range (by default, the objective of the model).
 *
 * Upper bounds. A variable v that relaxes each of its rows when it increases (a positive coefficient in a >= row, a
 * negative one in a <= row, no equation), and whose cost is nonnegative for every objective of the range, can be
 * decreased until one of its rows binds without losing feasibility nor increasing the objective. Some optimal point
 * thus satisfies
 *
 *     v <= max(lb(v), max over the rows of v of (rhs - least activity of the other terms) / a_v),
 *
 * the rows being written as >= (rounded up for an integer v). Lower bounds are symmetric (v relaxes its rows when it
 * decreases and has a nonpositive cost). For instance, an unbounded unmet demand is bounded by the demand.
 *
 * Unlike OneRowBoundTightening, feasible points are removed: the reduction is valid for optimization over the given
 * range of objectives only. It is not valid if rows are added later (e.g., lazy cuts), and the reduced costs and dual
 * values of the original model are not recovered.
 */
class idol::Presolvers::OptimalityBoundTightening : public AbstractPresolver {
    std::optional<std::pair<LinExpr<Var>, LinExpr<Var>>> m_cost_range;
    std::function<bool(const Var&)> m_is_protected;
    unsigned int m_n_total_changes = 0;

    // The bound of t_var deduced from its rows, each written as sign * row >= sign * rhs; std::nullopt if t_var does
    // not relax all its rows in the direction t_direction (1: when it increases, -1: when it decreases).
    std::optional<double> deduce_bound(const Model& t_model, const Var& t_var, double t_direction) const;
public:
    /**
     * The objectives for which an optimal point is kept: those whose linear coefficients lie between t_lower and
     * t_upper (a variable absent from an expression has a zero coefficient in it).
     */
    OptimalityBoundTightening& with_cost_range(LinExpr<Var> t_lower, LinExpr<Var> t_upper);

    /** The variables whose bounds are left unchanged (e.g., those of another decision maker). */
    OptimalityBoundTightening& with_protected_variables(std::function<bool(const Var&)> t_is_protected) {
        m_is_protected = std::move(t_is_protected); return *this;
    }

    Status execute(Model& t_model) override;
    [[nodiscard]] std::unique_ptr<Transformation> take_transformation() override;
    void reset() override { m_n_total_changes = 0; }
    void log_after_termination() const override;
    [[nodiscard]] AbstractPresolver* clone() const override;
};

#endif //IDOL_OPTIMALITYBOUNDTIGHTENING_H
