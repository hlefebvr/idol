#ifndef IDOL_MINMAX_ALD_PROBLEM_H
#define IDOL_MINMAX_ALD_PROBLEM_H

#include <optional>
#include <unordered_set>
#include <vector>

#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/Optimizers_MinMax_AugmentedLagrangian.h"
#include "idol/mixed-integer/modeling/models/Model.h"

using AL = idol::Optimizers::Bilevel::MinMax::AugmentedLagrangian;

// Model data and structural exact-penalty certificate shared by the ALD solve steps.
struct AL::Problem {
    const Model& model;
    std::vector<Var> leaders;
    std::vector<Ctr> leader_ctrs;
    std::vector<Var> followers;
    std::vector<Var> discrete_followers;
    std::vector<Ctr> follower_ctrs;
    AffExpr<Var> follower_objective; // f(xi, y)
    AffExpr<Var> leader_remainder;   // g(xi) = F + f, which only depends on xi
    double max_column_norm = 0.;     // max_j sum_r |B_rj|
    std::unordered_set<unsigned int> leader_ids;
    std::optional<double> structural_exact_penalty;

    Problem(const Model& t_model, const idol::Bilevel::Description& t_description);

    [[nodiscard]] std::optional<double> compute_structural_exact_penalty() const;

    [[nodiscard]] bool is_leader(const Var& t_var) const { return leader_ids.contains(t_var.id()); }

    [[nodiscard]] double evaluate(const AffExpr<Var>& t_expr, const PrimalPoint& t_leader) const {
        double result = t_expr.constant();
        for (const auto& [var, coefficient] : t_expr.linear()) {
            result += coefficient * t_leader.get(var);
        }
        return result;
    }
};

#endif // IDOL_MINMAX_ALD_PROBLEM_H
