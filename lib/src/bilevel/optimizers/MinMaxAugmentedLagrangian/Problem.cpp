#include "Problem.h"

#include <cmath>
#include <unordered_map>

#include "idol/bilevel/modeling/Description.h"
#include "idol/general/utils/exceptions/Exception.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"

AL::Problem::Problem(const Model& t_model, const idol::Bilevel::Description& t_description) : model(t_model) {

    if (t_model.qctrs().size() > 0 || t_model.sosctrs().size() > 0) {
        throw Exception("The augmented Lagrangian min-max optimizer supports only linear constraints.");
    }

    for (const auto& var : t_model.vars()) {
        const double lb = t_model.get_var_lb(var);
        const double ub = t_model.get_var_ub(var);
        const auto type = t_model.get_var_type(var);
        if (t_description.is_upper(var)) {
            if (type == Continuous || lb < 0. || ub > 1.) {
                throw Exception("Leader variable " + var.name() + " is not binary; the augmented Lagrangian "
                                "min-max optimizer requires binary leader variables.");
            }
            leaders.emplace_back(var);
            leader_ids.emplace(var.id());
            continue;
        }
        followers.emplace_back(var);
        if (type != Continuous) {
            if (is_neg_inf(lb) || is_pos_inf(ub)) {
                throw Exception("Discrete follower variable " + var.name() + " must have finite bounds.");
            }
            discrete_followers.emplace_back(var);
        }
    }

    std::vector<double> column_norms(leaders.size(), 0.);
    std::unordered_map<unsigned int, unsigned int> leader_index;
    for (unsigned int j = 0, n = leaders.size() ; j < n ; ++j) {
        leader_index.emplace(leaders[j].id(), j);
    }

    for (const auto& ctr : t_model.ctrs()) {
        const auto& row = t_model.get_ctr_row(ctr);
        if (t_description.is_upper(ctr)) {
            for (const auto& [var, coefficient] : row) {
                if (!is_leader(var)) {
                    throw Exception("Leader constraint " + ctr.name() + " contains a follower variable; "
                                    "coupling constraints are not supported.");
                }
            }
            leader_ctrs.emplace_back(ctr);
            continue;
        }
        for (const auto& [var, coefficient] : row) {
            if (is_leader(var)) {
                column_norms[leader_index.at(var.id())] += std::abs(coefficient);
            }
        }
        follower_ctrs.emplace_back(ctr);
    }

    for (const double norm : column_norms) {
        max_column_norm = std::max(max_column_norm, norm);
    }

    const auto& follower_objective_expr = t_description.lower_level_obj();
    const auto& leader_objective_expr = t_model.get_obj_expr();
    if (follower_objective_expr.has_quadratic() || leader_objective_expr.has_quadratic()) {
        throw Exception("The augmented Lagrangian min-max optimizer supports only linear objectives.");
    }

    follower_objective = follower_objective_expr.affine();

    // g = F + f must not depend on the follower: the problem is zero-sum up to leader-only terms.
    AffExpr<Var> remainder = leader_objective_expr.affine();
    remainder += follower_objective;
    for (const auto& [var, coefficient] : remainder.linear()) {
        if (!is_leader(var) && std::abs(coefficient) > 1e-9 * std::max(1., std::abs(follower_objective.linear().get(var)))) {
            throw Exception("The leader objective must equal the negative follower objective up to leader-only "
                            "terms; follower variable " + var.name() + " breaks this.");
        }
    }
    leader_remainder = remainder.constant();
    for (const auto& [var, coefficient] : remainder.linear()) {
        if (is_leader(var)) {
            leader_remainder += coefficient * var;
        }
    }

    structural_exact_penalty = compute_structural_exact_penalty();

}

// Exact penalty from slack variables. Suppose every follower row r containing a leader variable has a
// continuous follower variable s_r that appears in no other row, with coefficient a_r in the relaxing direction,
// cost c_r, and room to absorb the row's maximal violation. For any (y, z) feasible in the penalized problem,
// raising s_r repairs row r at z = xi for a cost of at most (max(c_r, 0) / |a_r|) |B_r (z - xi)|. Hence
// rho* = max_j sum_r (max(c_r, 0) / |a_r|) |B_rj| gives L(xi, rho) >= Q(xi) for rho >= rho*, i.e., L = Q.
std::optional<double> AL::Problem::compute_structural_exact_penalty() const {

    std::unordered_map<unsigned int, unsigned int> n_rows_of;
    for (const auto& ctr : follower_ctrs) {
        for (const auto& [var, coefficient] : model.get_ctr_row(ctr)) {
            ++n_rows_of[var.id()];
        }
    }

    std::unordered_map<unsigned int, double> weighted_column_norm;
    for (const auto& ctr : follower_ctrs) {

        const auto& row = model.get_ctr_row(ctr);
        const auto type = model.get_ctr_type(ctr);
        const double rhs = model.get_ctr_rhs(ctr);

        bool has_leader = false;
        for (const auto& [var, coefficient] : row) {
            has_leader |= is_leader(var);
        }
        if (!has_leader) {
            continue;
        }

        // Range of the row's left-hand side without a given variable
        double min_lhs = 0., max_lhs = 0.;
        for (const auto& [var, coefficient] : row) {
            const double lb = model.get_var_lb(var), ub = model.get_var_ub(var);
            min_lhs += std::min(coefficient * lb, coefficient * ub);
            max_lhs += std::max(coefficient * lb, coefficient * ub);
        }

        double best_increasing = Inf, best_decreasing = Inf; // cost per unit of repair
        for (const auto& [var, coefficient] : row) {
            if (is_leader(var) || model.get_var_type(var) != Continuous || n_rows_of[var.id()] != 1 || coefficient == 0.) {
                continue;
            }
            const double lb = model.get_var_lb(var), ub = model.get_var_ub(var);
            if (is_neg_inf(lb)) {
                continue;
            }
            const double own_min = std::min(coefficient * lb, coefficient * ub);
            const double own_max = std::max(coefficient * lb, coefficient * ub);
            // Maximal violation with this variable at its lower bound
            const double violation = coefficient > 0.
                    ? rhs - (min_lhs - own_min) - coefficient * lb
                    : (max_lhs - own_max) + coefficient * lb - rhs;
            const bool has_room = is_pos_inf(ub) || (!is_pos_inf(violation) && !is_neg_inf(violation)
                    && ub >= lb + std::max(0., violation) / std::abs(coefficient) - 1e-9);
            if (!has_room) {
                continue;
            }
            const double ratio = std::max(0., follower_objective.linear().get(var)) / std::abs(coefficient);
            if (coefficient > 0.) {
                best_increasing = std::min(best_increasing, ratio);
            } else {
                best_decreasing = std::min(best_decreasing, ratio);
            }
        }

        const double ratio = type == GreaterOrEqual ? best_increasing
                           : type == LessOrEqual ? best_decreasing
                           : std::max(best_increasing, best_decreasing);
        if (is_pos_inf(ratio)) {
            return std::nullopt;
        }

        for (const auto& [var, coefficient] : row) {
            if (is_leader(var)) {
                weighted_column_norm[var.id()] += ratio * std::abs(coefficient);
            }
        }
    }

    double result = 0.;
    for (const auto& [id, norm] : weighted_column_norm) {
        result = std::max(result, norm);
    }

    // A zero value means that repairs are free: every positive penalty is then exact.
    return result > 0. ? result : 1.;
}
