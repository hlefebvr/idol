//
// Created by henri on 14.12.26.
//
// Notation. The bilevel problem is  min_{xi in Xi} g(xi) - Q(xi)  with binary leader variables xi and
//   Q(xi) = min_y { f(xi, y) : W y + B xi (type) h },   y = (y_c, y_d) continuous / discrete.
// For a penalty rho, the augmented Lagrangian of the copy constraint z = xi is
//   L(xi, rho) = min_{y, z in [0,1]} { f(xi, y) + rho ||z - xi||_1 : W y + B z (type) h }  <=  Q(xi),
// with equality for rho large enough (Subramanyam, 2022). Fixing y_d = u and dualizing the LP in (y_c, z)
// gives the two-stage robust problem
//   min_{xi in Xi} g(xi) + max_{u in Y_d} min_{duals} -G(xi, u, duals),
// which is solved by idol's column-and-constraint generation (CCG). Its master over a scenario set D is
// problem (14) of Lefebvre and Subramanyam (2025). Freeing rho in that master, with rho_j = rho * xi_j
// modeled by SOS1 constraints, gives their problem T, whose value is a valid lower bound on the bilevel
// value and whose optimal rho is exact for D (their Theorem 5).
//
#include <cmath>
#include <iostream>
#include <unordered_map>
#include <unordered_set>
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/Optimizers_MinMax_AugmentedLagrangian.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/general/utils/exceptions/Exception.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/mixed-integer/modeling/constraints/TempCtr.h"
#include "idol/mixed-integer/modeling/constraints/SOSCtr.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Formulation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/Separation.h"

using AL = idol::Optimizers::Bilevel::MinMax::AugmentedLagrangian;

// ---------------------------------------------------------------------------------------------------------------------
// Problem structure
// ---------------------------------------------------------------------------------------------------------------------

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

// ---------------------------------------------------------------------------------------------------------------------
// Follower problems at a fixed leader decision
// ---------------------------------------------------------------------------------------------------------------------

namespace {

enum class FollowerMode { Exact, Penalized, Slack };

struct FollowerSolution {
    idol::SolutionStatus status;
    idol::SolutionReason reason;
    double value;            // objective value of the returned point
    double bound;            // certified lower bound on the optimal value
    idol::PrimalPoint point; // follower variables and copies z
    double copy_violation;   // max_j |z_j - xi_j|, which detects deviations; the penalty itself uses the L1 norm
};

// The follower rows with the leader variables replaced by copies z in [0,1]; slack variables are added
// in slack mode. The model is built once and its objective and copy bounds change with the leader decision.
class FollowerModel {
    const AL::Problem& m_problem;
    const bool m_with_slacks;
    idol::Model m_model;
    std::vector<idol::Var> m_copies;
    std::vector<idol::Var> m_slacks;
public:
    FollowerModel(const AL::Problem& t_problem, bool t_with_slacks, const idol::OptimizerFactory& t_optimizer)
        : m_problem(t_problem), m_with_slacks(t_with_slacks), m_model(t_problem.model.env()) {

        using namespace idol;
        const auto& source = t_problem.model;

        for (const auto& var : t_problem.followers) {
            m_model.add(var, TempVar(source.get_var_lb(var), source.get_var_ub(var), source.get_var_type(var), 0., LinExpr<Ctr>()));
        }

        std::unordered_map<unsigned int, Var> copy_of;
        for (const auto& leader : t_problem.leaders) {
            const auto copy = m_model.add_var(0., 1., Continuous, 0., "__al_copy_" + leader.name());
            m_copies.emplace_back(copy);
            copy_of.emplace(leader.id(), copy);
        }

        for (const auto& ctr : t_problem.follower_ctrs) {
            LinExpr<Var> row;
            for (const auto& [var, coefficient] : source.get_ctr_row(ctr)) {
                row += coefficient * (t_problem.is_leader(var) ? copy_of.at(var.id()) : var);
            }
            const auto type = source.get_ctr_type(ctr);
            if (m_with_slacks) {
                if (type == GreaterOrEqual || type == Equal) {
                    m_slacks.emplace_back(m_model.add_var(0., Inf, Continuous, 0., "__al_slack_ge_" + ctr.name()));
                    row += m_slacks.back();
                }
                if (type == LessOrEqual || type == Equal) {
                    m_slacks.emplace_back(m_model.add_var(0., Inf, Continuous, 0., "__al_slack_le_" + ctr.name()));
                    row -= m_slacks.back();
                }
            }
            m_model.add_ctr(TempCtr(std::move(row), type, source.get_ctr_rhs(ctr)));
        }

        m_model.use(t_optimizer);
    }

    FollowerSolution solve(const idol::Optimizer& t_parent, const idol::PrimalPoint& t_leader, FollowerMode t_mode, double t_penalty) {

        using namespace idol;

        AffExpr<Var> objective;
        if (t_mode == FollowerMode::Slack) {
            for (const auto& slack : m_slacks) {
                objective += slack;
            }
        } else {
            objective += m_problem.follower_objective.constant();
            for (const auto& [var, coefficient] : m_problem.follower_objective.linear()) {
                if (m_problem.is_leader(var)) {
                    objective += coefficient * t_leader.get(var);
                } else {
                    objective += coefficient * var;
                }
            }
        }

        for (unsigned int j = 0, n = m_copies.size() ; j < n ; ++j) {
            const auto& copy = m_copies[j];
            const double xi = t_leader.get(m_problem.leaders[j]);
            if (t_mode == FollowerMode::Exact) {
                m_model.set_var_lb(copy, xi);
                m_model.set_var_ub(copy, xi);
                continue;
            }
            m_model.set_var_lb(copy, 0.);
            m_model.set_var_ub(copy, 1.);
            // ||z_j - xi_j|| for binary xi_j
            if (xi > .5) {
                objective += t_penalty;
                objective += -t_penalty * copy;
            } else {
                objective += t_penalty * copy;
            }
        }

        m_model.set_obj_expr(std::move(objective));

        with_nested_resource_limits(t_parent, m_model.optimizer(), [&] { m_model.optimize(); });

        FollowerSolution result { m_model.get_status(), m_model.get_reason(), Inf, m_model.get_best_bound(), PrimalPoint(), 0. };

        // The penalized and exact follower problems are bounded below under the assumptions of the optimizer.
        if (t_mode != FollowerMode::Slack && result.status == Unbounded) {
            throw Exception("The follower problem is unbounded for a leader decision; the augmented Lagrangian min-max "
                            "optimizer requires a follower problem that is bounded below.");
        }
        // With the copy z free in [0,1], an infeasible penalized problem means that no leader decision has a
        // follower response, which the follower feasibility check would have established.
        if (t_mode == FollowerMode::Penalized && result.status == Infeasible) {
            throw Exception("The follower problem is infeasible for every leader decision; enable the follower "
                            "feasibility check or make sure that every leader decision admits a follower response.");
        }
        if (t_mode != FollowerMode::Slack && result.status == InfOrUnbnd) {
            throw Exception("The follower problem is infeasible or unbounded for a leader decision; the augmented "
                            "Lagrangian min-max optimizer requires a follower problem that is bounded below.");
        }

        if (result.status != Optimal && result.status != Feasible) {
            return result;
        }

        result.value = m_model.get_best_obj();
        for (const auto& var : m_problem.followers) {
            double value = m_model.get_var_primal(var);
            if (m_model.get_var_type(var) != Continuous) {
                value = std::round(value);
            }
            result.point.set(var, value);
        }
        for (unsigned int j = 0, n = m_copies.size() ; j < n ; ++j) {
            const double z = m_model.get_var_primal(m_copies[j]);
            result.point.set(m_copies[j], z);
            result.copy_violation = std::max(result.copy_violation, std::abs(z - t_leader.get(m_problem.leaders[j])));
        }

        return result;
    }
};

idol::PrimalPoint round_leader(const AL::Problem& t_problem, const idol::PrimalPoint& t_point) {
    idol::PrimalPoint result;
    for (const auto& leader : t_problem.leaders) {
        result.set(leader, t_point.get(leader) > .5 ? 1. : 0.);
    }
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
// Two-stage robust reformulation for a fixed penalty
// ---------------------------------------------------------------------------------------------------------------------

struct Reformulation {
    idol::Model model;
    std::unique_ptr<idol::Robust::Description> robust;
    idol::Bilevel::Description stages;
    std::optional<idol::Var> penalty;            // lambda, fixed to rho in optimality mode
    std::vector<idol::Var> penalized_leaders;    // rho_j = lambda * xi_j
    std::vector<idol::Ctr> penalty_links;        // rho_j - rho xi_j = 0

    explicit Reformulation(idol::Env& t_env) : model(t_env), stages(t_env, "augmented_lagrangian_stages") {}
};

std::unique_ptr<Reformulation> build_reformulation(const AL::Problem& t_problem,
                                                   bool t_slack_mode,
                                                   double t_penalty,
                                                   const std::vector<std::pair<idol::LinExpr<idol::Var>, double>>& t_cuts) {

    using namespace idol;

    const auto& source = t_problem.model;
    auto& env = source.env();
    auto result = std::make_unique<Reformulation>(env);
    auto& model = result->model;

    // First stage: leader variables and constraints, no-good cuts, penalty variables
    std::unordered_set<unsigned int> first_stage_ids;
    for (const auto& leader : t_problem.leaders) {
        model.add(leader, TempVar(source.get_var_lb(leader), source.get_var_ub(leader), source.get_var_type(leader), 0., LinExpr<Ctr>()));
        first_stage_ids.emplace(leader.id());
    }
    for (const auto& ctr : t_problem.leader_ctrs) {
        model.add(ctr, TempCtr(LinExpr<Var>(source.get_ctr_row(ctr)), source.get_ctr_type(ctr), source.get_ctr_rhs(ctr)));
    }
    for (const auto& [lhs, rhs] : t_cuts) {
        model.add_ctr(TempCtr(LinExpr<Var>(lhs), GreaterOrEqual, rhs), "__al_no_good");
    }

    const auto one = model.add_var(1., 1., Continuous, 0., "__al_one");
    first_stage_ids.emplace(one.id());

    if (!t_slack_mode) {
        result->penalty = model.add_var(t_penalty, t_penalty, Continuous, 0., "__al_penalty");
        first_stage_ids.emplace(result->penalty->id());
        for (const auto& leader : t_problem.leaders) {
            const auto penalized = model.add_var(0., Inf, Continuous, 0., "__al_penalized_" + leader.name());
            first_stage_ids.emplace(penalized.id());
            result->penalized_leaders.emplace_back(penalized);
            result->penalty_links.emplace_back(model.add_ctr(penalized - t_penalty * leader == 0., "__al_penalty_link_" + leader.name()));
        }
    }

    // Uncertainty: the discrete follower variables
    Model uncertainty_set(env);
    std::unordered_set<unsigned int> uncertain_ids;
    for (const auto& var : t_problem.discrete_followers) {
        uncertainty_set.add(var, TempVar(source.get_var_lb(var), source.get_var_ub(var), source.get_var_type(var), 0., LinExpr<Ctr>()));
        uncertain_ids.emplace(var.id());
    }

    // Primal LP in (y_c, z, slacks) whose dual is the recourse problem
    Model primal(env);
    std::unordered_set<unsigned int> primal_ids;
    for (const auto& var : t_problem.followers) {
        primal.add(var, TempVar(source.get_var_lb(var), source.get_var_ub(var), source.get_var_type(var), 0., LinExpr<Ctr>()));
        if (!uncertain_ids.contains(var.id())) {
            primal_ids.emplace(var.id());
        }
    }

    QuadExpr<Var> primal_objective;
    if (!t_slack_mode) {
        primal_objective += t_problem.follower_objective;
    }

    std::unordered_map<unsigned int, Var> copy_of;
    for (unsigned int j = 0, n = t_problem.leaders.size() ; j < n ; ++j) {
        const auto& leader = t_problem.leaders[j];
        const auto copy = primal.add_var(0., 1., Continuous, 0., "__al_copy_" + leader.name());
        primal_ids.emplace(copy.id());
        copy_of.emplace(leader.id(), copy);
        // rho ||z - xi||_1 = rho (z + xi - 2 xi z) for binary xi
        if (t_slack_mode) {
            primal_objective += t_penalty * copy + t_penalty * leader - 2. * t_penalty * (leader * copy);
        } else {
            const auto& penalized = result->penalized_leaders[j];
            primal_objective += (*result->penalty) * copy + penalized - 2. * (penalized * copy);
        }
    }

    for (const auto& ctr : t_problem.follower_ctrs) {
        LinExpr<Var> row;
        for (const auto& [var, coefficient] : source.get_ctr_row(ctr)) {
            row += coefficient * (t_problem.is_leader(var) ? copy_of.at(var.id()) : var);
        }
        const auto type = source.get_ctr_type(ctr);
        if (t_slack_mode) {
            if (type == GreaterOrEqual || type == Equal) {
                const auto slack = primal.add_var(0., Inf, Continuous, 0., "__al_slack_ge_" + ctr.name());
                primal_ids.emplace(slack.id());
                primal_objective += slack;
                row += slack;
            }
            if (type == LessOrEqual || type == Equal) {
                const auto slack = primal.add_var(0., Inf, Continuous, 0., "__al_slack_le_" + ctr.name());
                primal_ids.emplace(slack.id());
                primal_objective += slack;
                row -= slack;
            }
        }
        primal.add_ctr(TempCtr(std::move(row), type, source.get_ctr_rhs(ctr)));
    }

    Reformulators::KKT kkt(primal, primal_objective, [&](const Var& t_var) { return primal_ids.contains(t_var.id()); });
    kkt.add_dual(model, false);

    // Recourse: everything the dual added
    for (const auto& var : model.vars()) {
        if (!first_stage_ids.contains(var.id())) {
            result->stages.make_lower_level(var);
        }
    }
    std::unordered_set<unsigned int> first_stage_ctr_ids;
    for (const auto& ctr : t_problem.leader_ctrs) { first_stage_ctr_ids.emplace(ctr.id()); }
    for (const auto& ctr : model.ctrs()) {
        if (ctr.name().rfind("__al_no_good", 0) == 0 || ctr.name().rfind("__al_penalty_link_", 0) == 0) {
            first_stage_ctr_ids.emplace(ctr.id());
        }
        if (!first_stage_ctr_ids.contains(ctr.id())) {
            result->stages.make_lower_level(ctr);
        }
    }

    // Objective: g(xi) - G, where -G is the recourse cost; terms in u become uncertain coefficients
    result->robust = std::make_unique<Robust::Description>(uncertainty_set);
    auto& robust = *result->robust;

    const auto& dual_objective = kkt.get_dual_obj_expr();
    AffExpr<Var> objective;
    if (!t_slack_mode) {
        objective += t_problem.leader_remainder;
    }
    objective += -dual_objective.affine().constant();

    LinExpr<Var> uncertain_constant;
    for (const auto& [var, coefficient] : dual_objective.affine().linear()) {
        if (uncertain_ids.contains(var.id())) {
            uncertain_constant += -coefficient * var;
        } else {
            objective += -coefficient * var;
        }
    }
    if (!uncertain_constant.is_zero(Tolerance::Sparsity)) {
        robust.set_uncertain_obj(one, uncertain_constant);
    }

    std::unordered_map<unsigned int, std::pair<Var, LinExpr<Var>>> uncertain_costs;
    for (const auto& [pair, coefficient] : dual_objective) {
        const bool first_is_uncertain = uncertain_ids.contains(pair.first.id());
        const bool second_is_uncertain = uncertain_ids.contains(pair.second.id());
        if (first_is_uncertain == second_is_uncertain) {
            throw Exception("Unexpected product in the dual of the penalized follower problem.");
        }
        const auto& uncertain = first_is_uncertain ? pair.first : pair.second;
        const auto& recourse = first_is_uncertain ? pair.second : pair.first;
        auto [it, inserted] = uncertain_costs.try_emplace(recourse.id(), recourse, LinExpr<Var>());
        it->second.second += -coefficient * uncertain;
    }
    for (const auto& [id, cost] : uncertain_costs) {
        robust.set_uncertain_obj(cost.first, cost.second);
    }

    model.set_obj_expr(std::move(objective));

    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
// Separation of the inner CCG: the penalized follower problem at the master's leader decision
// ---------------------------------------------------------------------------------------------------------------------

class PenalizedFollowerSeparation : public idol::Robust::CCG::Separation {
    const AL::Problem* m_problem;
    std::unique_ptr<idol::OptimizerFactory> m_optimizer;
    bool m_slack_mode;
    double m_penalty;
    std::vector<idol::PrimalPoint>* m_history;
    bool* m_deviation; // if set, the inner CCG stops as soon as the copy deviates (Algorithm 2 of the correction)
    std::unique_ptr<FollowerModel> m_follower;
public:
    PenalizedFollowerSeparation(const AL::Problem& t_problem,
                                const idol::OptimizerFactory& t_optimizer,
                                bool t_slack_mode,
                                double t_penalty,
                                std::vector<idol::PrimalPoint>& t_history,
                                bool* t_deviation)
        : m_problem(&t_problem), m_optimizer(t_optimizer.clone()), m_slack_mode(t_slack_mode),
          m_penalty(t_penalty), m_history(&t_history), m_deviation(t_deviation) {}

    PenalizedFollowerSeparation(const PenalizedFollowerSeparation& t_src)
        : Separation(t_src), m_problem(t_src.m_problem), m_optimizer(t_src.m_optimizer->clone()),
          m_slack_mode(t_src.m_slack_mode), m_penalty(t_src.m_penalty), m_history(t_src.m_history),
          m_deviation(t_src.m_deviation) {}

    [[nodiscard]] Separation* clone() const override { return new PenalizedFollowerSeparation(*this); }

    // The penalized problem is solved exactly over all discrete follower decisions, so an optimal solve
    // without a violated scenario certifies the fixed-penalty recourse value.
    [[nodiscard]] bool certifies_optimality() const override { return true; }
protected:
    void operator()() override {

        using namespace idol;

        if (!m_follower) {
            m_follower = std::make_unique<FollowerModel>(*m_problem, m_slack_mode, *m_optimizer);
        }

        const auto& master_solution = get_master_solution();
        const auto leader = round_leader(*m_problem, master_solution);

        const auto solution = m_follower->solve(get_parent(), leader,
                                                m_slack_mode ? FollowerMode::Slack : FollowerMode::Penalized,
                                                m_penalty);

        set_status(solution.status, solution.reason);
        if (solution.status != Optimal && solution.status != Feasible) {
            return;
        }

        const double leader_value = m_slack_mode ? 0. : m_problem->evaluate(m_problem->leader_remainder, leader);
        const double robust_value = leader_value - solution.value;

        // The certified upper bound uses the lower bound of the follower problem, not its incumbent value.
        if (!is_neg_inf(solution.bound) && !is_pos_inf(solution.bound)) {
            submit_upper_bound(leader_value - solution.bound);
        }

        // Algorithm 2 of the correction: the follower decision enters D, and the penalty is doubled as soon as the
        // copy deviates from the leader decision, before the master problem is solved again.
        if (m_deviation && solution.copy_violation > get_parent().get_tol_feasibility()) {
            PrimalPoint configuration;
            for (const auto& var : m_problem->discrete_followers) {
                configuration.set(var, solution.point.get(var));
            }
            m_history->emplace_back(std::move(configuration));
            *m_deviation = true;
            set_status(Feasible, NotSpecified);
            terminate();
            return;
        }

        const bool no_epigraph_yet = get_formulation().should_have_epigraph_and_epigraph_is_not_in_master();
        if (!no_epigraph_yet && robust_value <= master_solution.objective_value() + get_parent().get_tol_optimality()) {
            return;
        }

        PrimalPoint scenario;
        for (const auto& var : m_problem->discrete_followers) {
            scenario.set(var, solution.point.get(var));
        }
        m_history->emplace_back(scenario);
        add_scenario(std::move(scenario));
    }
};

} // namespace

struct AL::InnerResult {
    SolutionStatus status = Loaded;
    SolutionReason reason = NotSpecified;
    double best_obj = Inf;
    double best_bound = -Inf;
    std::optional<PrimalPoint> leader;
    SolutionStatus master_status = Loaded; // status of the last master problem of the inner CCG
};

// ---------------------------------------------------------------------------------------------------------------------
// Optimizer
// ---------------------------------------------------------------------------------------------------------------------

AL::AugmentedLagrangian(const Model& t_parent,
                        const idol::Bilevel::Description& t_description,
                        const OptimizerFactory& t_master_optimizer,
                        const OptimizerFactory& t_sub_problem_optimizer,
                        const OptimizerFactory* t_verification_optimizer,
                        std::optional<double> t_initial_penalty,
                        std::optional<double> t_exact_penalty,
                        bool t_follower_feasibility_check,
                        bool t_penalty_verification)
    : Algorithm(t_parent),
      m_description(t_description),
      m_master_optimizer(t_master_optimizer.clone()),
      m_sub_problem_optimizer(t_sub_problem_optimizer.clone()),
      m_verification_optimizer(t_verification_optimizer ? t_verification_optimizer->clone() : nullptr),
      m_initial_penalty(t_initial_penalty),
      m_exact_penalty(t_exact_penalty),
      m_follower_feasibility_check(t_follower_feasibility_check),
      m_penalty_verification(t_penalty_verification) {

}

AL::~AugmentedLagrangian() = default;

double AL::get_var_primal(const Var& t_var) const {
    if (!m_solution) {
        throw Exception("No primal solution is available.");
    }
    return m_solution->get(t_var);
}

double AL::get_var_reduced_cost(const Var&) const {
    throw Exception("Reduced costs are not available for the augmented Lagrangian min-max optimizer.");
}

double AL::get_var_ray(const Var&) const {
    throw Exception("Rays are not available for the augmented Lagrangian min-max optimizer.");
}

double AL::get_ctr_dual(const Ctr&) const {
    throw Exception("Duals are not available for the augmented Lagrangian min-max optimizer.");
}

double AL::get_ctr_farkas(const Ctr&) const {
    throw Exception("Farkas certificates are not available for the augmented Lagrangian min-max optimizer.");
}

unsigned int AL::get_n_solutions() const {
    return m_solution ? 1 : 0;
}

unsigned int AL::get_solution_index() const {
    return 0;
}

void AL::set_solution_index(unsigned int t_index) {
    if (t_index != 0) {
        throw Exception("Solution index out of bounds.");
    }
}

void AL::write(const std::string&) {
    throw Exception("Writing is not supported by the augmented Lagrangian min-max optimizer.");
}

void AL::hook_before_optimize() {
    Algorithm::hook_before_optimize();
    m_solution.reset();
    m_no_good_cuts.clear();
    m_last_penalty = 0.;
    m_uses_exact_penalty = false;
    m_n_penalty_increases = 0;
    m_n_verifications = 0;
    m_estimated_bound.reset();
    m_coverage_established = false;
    set_status(Loaded);
    set_reason(NotSpecified);
    set_best_obj(Inf);
    set_best_bound(-Inf);
}

void AL::hook_optimize() {

    const Problem problem(parent(), m_description);

    if (prove_empty_leader_set(problem)) {
        return;
    }

    if (m_follower_feasibility_check) {
        check_follower_feasibility(problem);
        if (is_terminated()) {
            return;
        }
    }

    solve_optimality_problem(problem);

}

namespace {

AL::InnerResult run_inner_ccg(const idol::Optimizer& t_parent,
                              const AL::Problem& t_problem,
                              Reformulation& t_reformulation,
                              const idol::OptimizerFactory& t_master_optimizer,
                              const idol::OptimizerFactory& t_sub_problem_optimizer,
                              bool t_slack_mode,
                              double t_penalty,
                              double t_cutoff,
                              std::vector<idol::PrimalPoint>& t_history,
                              bool* t_deviation = nullptr) {

    using namespace idol;

    // Without discrete follower variables, the single (empty) configuration is known in advance.
    if (t_problem.discrete_followers.empty() && t_history.empty()) {
        t_history.emplace_back();
    }

    auto ccg = Robust::ColumnAndConstraintGeneration(*t_reformulation.robust, t_reformulation.stages);
    ccg.with_master_optimizer(t_master_optimizer);
    for (const auto& scenario : t_history) {
        ccg.add_initial_scenario(scenario);
    }
    ccg.add_separation(PenalizedFollowerSeparation(t_problem, t_sub_problem_optimizer, t_slack_mode, t_penalty, t_history, t_deviation));
    ccg.with_logs(false);
    ccg.with_tol_mip_relative_gap(t_parent.get_tol_mip_relative_gap());
    ccg.with_tol_mip_absolute_gap(t_parent.get_tol_mip_absolute_gap());
    ccg.with_tol_feasibility(t_parent.get_tol_feasibility());
    ccg.with_tol_optimality(t_parent.get_tol_optimality());
    if (!is_neg_inf(t_cutoff)) {
        ccg.with_best_obj_stop(t_cutoff);
    }

    auto& model = t_reformulation.model;
    model.use(ccg);
    with_nested_resource_limits(t_parent, model.optimizer(), [&] { model.optimize(); });

    AL::InnerResult result;
    result.status = model.get_status();
    result.reason = model.get_reason();
    result.best_obj = model.get_best_obj();
    result.best_bound = model.get_best_bound();
    result.master_status = model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_formulation().master().get_status();
    if (model.get_n_solutions() > 0) {
        PrimalPoint leader;
        for (const auto& var : t_problem.leaders) {
            leader.set(var, model.get_var_primal(var));
        }
        result.leader = round_leader(t_problem, leader);
    }

    return result;
}

} // namespace

bool AL::prove_empty_leader_set(const Problem& t_problem) {

    // The leader variables are binary, so the leader set is finite and a status of InfOrUnbnd also proves emptiness.
    Model model(t_problem.model.env());
    for (const auto& var : t_problem.leaders) {
        model.add(var, TempVar(t_problem.model.get_var_lb(var), t_problem.model.get_var_ub(var), t_problem.model.get_var_type(var), 0., LinExpr<Ctr>()));
    }
    for (const auto& ctr : t_problem.leader_ctrs) {
        model.add(ctr, TempCtr(LinExpr<Var>(t_problem.model.get_ctr_row(ctr)), t_problem.model.get_ctr_type(ctr), t_problem.model.get_ctr_rhs(ctr)));
    }
    for (const auto& [lhs, rhs] : m_no_good_cuts) {
        model.add_ctr(TempCtr(LinExpr<Var>(lhs), GreaterOrEqual, rhs));
    }
    model.use(*m_sub_problem_optimizer);
    with_nested_resource_limits(*this, model.optimizer(), [&] { model.optimize(); });

    const auto status = model.get_status();
    if (status != Infeasible && status != InfOrUnbnd) {
        return false;
    }

    set_status(Infeasible);
    set_reason(Proved);
    set_best_bound(Inf);
    terminate();
    return true;
}

void AL::add_no_good_cut(const Problem& t_problem, const PrimalPoint& t_leader) {

    // sum_{j : xi_j = 1} (1 - xi_j) + sum_{j : xi_j = 0} xi_j >= 1
    LinExpr<Var> lhs;
    double rhs = 1.;
    for (const auto& leader : t_problem.leaders) {
        if (t_leader.get(leader) > .5) {
            lhs -= leader;
            rhs -= 1.;
        } else {
            lhs += leader;
        }
    }
    m_no_good_cuts.emplace_back(std::move(lhs), rhs);

}

void AL::clear_configurations() {
    m_configurations.clear();
    m_covering_scenarios.clear();
}

void AL::stop(SolutionReason t_reason) {
    // No proof is available: report the exact incumbent if one exists.
    set_status(m_solution ? Feasible : Unknown);
    set_reason(t_reason == Proved ? NotSpecified : t_reason);
    terminate();
}

bool AL::update_bound(double t_bound) {

    if (is_neg_inf(t_bound)) {
        return true;
    }

    // A certified bound above the exact incumbent value, beyond the tolerances, is a numerical inconsistency.
    const double slack = std::max(get_tol_mip_absolute_gap(), get_tol_mip_relative_gap() * std::abs(get_best_obj()));
    if (!is_pos_inf(get_best_obj()) && t_bound > get_best_obj() + slack) {
        set_status(m_solution ? Feasible : Unknown);
        set_reason(Numerical);
        terminate();
        return false;
    }

    if (t_bound > get_best_bound()) {
        set_best_bound(t_bound);
    }

    return true;
}

void AL::stop_with_inner_result(const Problem& t_problem, const InnerResult& t_result, bool t_slack_mode) {

    if (t_result.status == Infeasible && t_result.reason == Proved) {
        // The leader set is known to be nonempty. In slack mode, every dual block is feasible; otherwise, an
        // infeasible master means that the dual of the continuous follower problem is infeasible.
        if (!t_slack_mode) {
            throw Exception("The continuous part of the follower problem is unbounded; the augmented Lagrangian "
                            "min-max optimizer requires a follower problem that is bounded below.");
        }
        set_status(Infeasible);
        set_reason(Proved);
        set_best_bound(Inf);
        terminate();
        return;
    }

    // A stopped or inconclusive inner solve proves nothing about the bilevel problem; report an exact incumbent if
    // one can be computed.
    if (t_result.leader && get_remaining_time() > 0) {
        set_exact_solution(t_problem, *t_result.leader);
    }
    stop(t_result.reason);

}

void AL::check_follower_feasibility(const Problem& t_problem) {

    // rho >= max(1, max_j sum_r |B_rj|) makes the penalized slack problem equal to the minimal slack, so that
    // its bounds, not only its sign, decide follower feasibility (any rho > 0 decides the sign).
    const double penalty = std::max(1., t_problem.max_column_norm);
    const double tolerance = get_tol_feasibility();

    while (true) {

        auto reformulation = build_reformulation(t_problem, true, penalty, m_no_good_cuts);
        const auto result = run_inner_ccg(*this, t_problem, *reformulation, *m_master_optimizer, *m_sub_problem_optimizer,
                                          true, penalty, -tolerance, m_covering_scenarios);

        // The inner problem minimizes minus the minimal slack, with certified bounds L <= U.
        //  - U < -tol: the incumbent leader decision has no follower response.
        //  - L >= -tol: every remaining leader decision has a follower response.
        //  - Otherwise, the result is inconclusive.
        if (result.leader && result.best_obj < -tolerance) {
            add_no_good_cut(t_problem, *result.leader);
            if (prove_empty_leader_set(t_problem)) {
                return;
            }
            continue;
        }

        if (result.best_bound >= -tolerance) {
            m_coverage_established = true;
            return;
        }

        stop_with_inner_result(t_problem, result, true);
        return;

    }

}

idol::SolutionReason AL::set_exact_solution(const Problem& t_problem, const PrimalPoint& t_leader) {

    FollowerModel follower(t_problem, false, *m_sub_problem_optimizer);
    const auto solution = follower.solve(*this, t_leader, FollowerMode::Exact, 0.);

    if (solution.status == Infeasible) {
        throw Exception("The follower problem is infeasible for a leader decision; enable the follower feasibility check "
                        "or make sure that every leader decision admits a follower response.");
    }

    if (solution.status != Optimal) {
        return solution.reason == Proved ? NotSpecified : solution.reason;
    }

    // The value of the leader decision uses the certified bound of the follower problem, so that an inexact follower
    // solve never makes the leader decision look better than it is.
    const double value = t_problem.evaluate(t_problem.leader_remainder, t_leader) - solution.bound;
    if (value >= get_best_obj()) {
        return Proved;
    }

    PrimalPoint point = t_leader;
    for (const auto& var : t_problem.followers) {
        point.set(var, solution.point.get(var));
    }
    point.set_objective_value(value);
    m_solution = std::move(point);
    set_best_obj(value);

    return Proved;
}

double AL::compute_initial_penalty(const Problem& t_problem) {

    // rho_0 = u - l (Subramanyam, 2022): u >= max_{xi, y feasible} f(xi, y) >= sup_xi Q(xi) and
    // l <= min_{xi, y in bounds} f(xi, y). Falls back to 1 if either bound is not available.
    auto& env = t_problem.model.env();

    const auto make_model = [&](bool t_with_follower_rows) {
        Model model(env);
        for (const auto& var : t_problem.model.vars()) {
            model.add(var, TempVar(t_problem.model.get_var_lb(var), t_problem.model.get_var_ub(var), t_problem.model.get_var_type(var), 0., LinExpr<Ctr>()));
        }
        for (const auto& ctr : t_problem.leader_ctrs) {
            model.add(ctr, TempCtr(LinExpr<Var>(t_problem.model.get_ctr_row(ctr)), t_problem.model.get_ctr_type(ctr), t_problem.model.get_ctr_rhs(ctr)));
        }
        for (const auto& [lhs, rhs] : m_no_good_cuts) {
            model.add_ctr(TempCtr(LinExpr<Var>(lhs), GreaterOrEqual, rhs));
        }
        if (t_with_follower_rows) {
            for (const auto& ctr : t_problem.follower_ctrs) {
                model.add(ctr, TempCtr(LinExpr<Var>(t_problem.model.get_ctr_row(ctr)), t_problem.model.get_ctr_type(ctr), t_problem.model.get_ctr_rhs(ctr)));
            }
        }
        return model;
    };

    const auto solve = [&](Model& t_model, double t_sign) -> std::optional<double> {
        t_model.set_obj_expr(t_sign * t_problem.follower_objective);
        t_model.use(*m_sub_problem_optimizer);
        with_nested_resource_limits(*this, t_model.optimizer(), [&] { t_model.optimize(); });
        if (t_model.get_status() != Optimal) {
            return std::nullopt;
        }
        return t_sign * t_model.get_best_obj();
    };

    auto upper_model = make_model(true);
    const auto upper = solve(upper_model, -1.);

    auto lower_model = make_model(false);
    const auto lower = solve(lower_model, 1.);

    if (upper && lower && *upper - *lower > get_tol_optimality()) {
        return *upper - *lower;
    }

    return 1.;
}

namespace {

void add_unique(std::vector<idol::PrimalPoint>& t_points, const idol::PrimalPoint& t_point) {
    for (const auto& point : t_points) {
        if ((point - t_point).is_zero(1e-9)) {
            return;
        }
    }
    t_points.emplace_back(t_point);
}

// Beyond this value, the penalized problems are considered numerically unreliable and no proof is claimed.
constexpr double max_penalty = 1e9;

}

void AL::solve_optimality_problem(const Problem& t_problem) {

    const double cutoff = get_param_best_obj_stop();
    const double feasibility_tolerance = get_tol_feasibility();

    // A user penalty takes precedence; otherwise, an exact penalty deduced from the structure is used if any.
    std::optional<double> exact_penalty = m_exact_penalty;
    if (!exact_penalty && !m_initial_penalty) {
        exact_penalty = t_problem.structural_exact_penalty;
    }
    m_uses_exact_penalty = exact_penalty.has_value();

    if (!exact_penalty && !m_verification_optimizer) {
        throw Exception("No verification optimizer has been set; call with_verification_optimizer() "
                        "or declare an exact penalty with with_exact_penalty().");
    }

    // The penalty of a previous solve is only a starting value (the necessary condition and the verification are
    // still applied), as in the published algorithm, where the multiplier is non-decreasing across iterations.
    double penalty;
    if (exact_penalty) {
        penalty = *exact_penalty;
    } else if (m_penalty_warm_start) {
        penalty = *m_penalty_warm_start;
    } else if (m_initial_penalty) {
        penalty = *m_initial_penalty;
    } else {
        penalty = compute_initial_penalty(t_problem);
    }

    // The configurations of previous solves and of the follower check are valid for every leader decision.
    auto& history = m_configurations;
    for (const auto& configuration : m_covering_scenarios) {
        add_unique(history, configuration);
    }

    // Coverage of every leader decision by D is guaranteed if the follower check succeeded during this solve, or,
    // without discrete follower variables, if every leader decision admits a follower response.
    const bool coverage_guaranteed = m_coverage_established
            || (t_problem.discrete_followers.empty() && !m_follower_feasibility_check);

    bool retried_without_configurations = false;

    // Without global verification, the local adjustment follows Algorithm 2 of the correction: the penalty is doubled
    // during the inner CCG, as soon as the copy deviates. Otherwise, it is adjusted once the inner CCG has converged.
    const bool verify = m_penalty_verification || m_single_verification;

    while (true) {

        if (!(penalty <= max_penalty)) {
            if (get_param_logs()) {
                std::cout << "The penalty exceeds " << max_penalty << "; terminating without proof." << std::endl;
            }
            stop(Numerical);
            return;
        }

        m_last_penalty = penalty;
        if (!exact_penalty) {
            m_penalty_warm_start = penalty;
        }

        auto reformulation = build_reformulation(t_problem, false, penalty, m_no_good_cuts);
        bool deviation = false;
        const auto result = run_inner_ccg(*this, t_problem, *reformulation, *m_master_optimizer, *m_sub_problem_optimizer,
                                          false, penalty, cutoff, history,
                                          verify || exact_penalty ? nullptr : &deviation);

        if (deviation) {
            penalty *= 2.;
            ++m_n_penalty_increases;
            continue;
        }

        // Stopped at the cutoff: since L <= Q, the exact value of this leader decision is below the cutoff as well.
        // ObjLimit is reported only once an exact incumbent below the cutoff is available.
        if (result.reason == ObjLimit && result.leader) {
            const auto reason = set_exact_solution(t_problem, *result.leader);
            if (reason == Proved && get_best_obj() <= cutoff) {
                set_status(Feasible);
                set_reason(ObjLimit);
                terminate();
            } else {
                stop(reason);
            }
            return;
        }

        // An unbounded master means that no configuration in D has a feasible continuous completion for the current
        // data. Configurations kept from previous solves may have become infeasible: retry once without them. The
        // only remaining configuration is then the empty one of a continuous follower, which proves that no leader
        // decision admits a follower response.
        if (result.master_status == Unbounded || result.master_status == InfOrUnbnd) {
            if (!retried_without_configurations) {
                retried_without_configurations = true;
                history.clear();
                continue;
            }
            throw Exception("The follower problem is infeasible for every leader decision, or unbounded; enable the "
                            "follower feasibility check, and make sure that every leader decision admits a follower "
                            "response and that the follower problem is bounded below.");
        }

        if (result.status != Optimal || !result.leader) {
            stop_with_inner_result(t_problem, result, false);
            return;
        }

        const auto& leader = *result.leader;

        if (exact_penalty) {
            if (const auto reason = set_exact_solution(t_problem, leader) ; reason != Proved) {
                stop(reason);
                return;
            }
            // With an exact penalty, the inner lower bound is a lower bound on the bilevel value.
            if (!update_bound(result.best_bound)) {
                return;
            }
            const bool closed = Algorithm::get_absolute_gap() <= get_tol_mip_absolute_gap() || Algorithm::get_relative_gap() <= get_tol_mip_relative_gap();
            set_status(closed ? Optimal : Feasible);
            set_reason(closed ? Proved : NotSpecified);
            terminate();
            return;
        }

        // Without global verification: the value of the leader decision is exact, but the inner lower bound is only an
        // estimate of the optimal value (the penalized optimum over D), which is not a valid bound.
        if (!verify) {
            if (const auto reason = set_exact_solution(t_problem, leader) ; reason != Proved) {
                stop(reason);
                return;
            }
            m_estimated_bound = result.best_bound;
            set_status(Feasible);
            set_reason(NotSpecified);
            terminate();
            return;
        }

        // Necessary optimality condition for the penalty (Subramanyam, 2022, Theorem 3): z = xi.
        FollowerModel penalized(t_problem, false, *m_sub_problem_optimizer);
        const auto penalized_solution = penalized.solve(*this, leader, FollowerMode::Penalized, penalty);
        if (penalized_solution.status != Optimal) {
            stop(penalized_solution.reason);
            return;
        }
        if (penalized_solution.copy_violation > feasibility_tolerance) {
            penalty *= 2.;
            ++m_n_penalty_increases;
            continue;
        }

        if (const auto reason = set_exact_solution(t_problem, leader) ; reason != Proved) {
            stop(reason);
            return;
        }

        if (get_best_obj() <= cutoff) {
            set_status(Feasible);
            set_reason(ObjLimit);
            terminate();
            return;
        }

        // Problem T below is finite only if, for every leader decision, D contains a discrete follower response
        // that admits a feasible continuous completion. If this is not guaranteed, the slack CCG seeded with D adds
        // such responses where they are missing, and the fixed-penalty CCG is solved again over the enlarged D.
        if (!coverage_guaranteed) {
            const auto n_scenarios = history.size();
            const double covering_penalty = std::max(1., t_problem.max_column_norm);
            auto covering = build_reformulation(t_problem, true, covering_penalty, m_no_good_cuts);
            const auto covering_result = run_inner_ccg(*this, t_problem, *covering, *m_master_optimizer, *m_sub_problem_optimizer,
                                                       true, covering_penalty, -Inf, history);
            if (covering_result.leader && covering_result.best_obj < -feasibility_tolerance) {
                throw Exception("The follower problem is infeasible for a leader decision; enable the follower feasibility check "
                                "or make sure that every leader decision admits a follower response.");
            }
            if (covering_result.best_bound < -feasibility_tolerance) {
                stop_with_inner_result(t_problem, covering_result, true);
                return;
            }
            if (history.size() > n_scenarios) {
                continue;
            }
        }

        // Verification: the converged master over the scenario set D with a free penalty (problem T).
        const auto& ccg = reformulation->model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
        auto verification = ccg.get_formulation().master().copy();

        for (const auto& link : reformulation->penalty_links) {
            verification.remove(link);
        }
        const auto& lambda = *reformulation->penalty;
        verification.set_var_lb(lambda, 0.);
        verification.set_var_ub(lambda, Inf);

        auto& env = verification.env();
        for (unsigned int j = 0, n = t_problem.leaders.size() ; j < n ; ++j) {
            const auto& xi = t_problem.leaders[j];
            const auto& rho = reformulation->penalized_leaders[j];
            // rho_j = lambda * xi_j:  rho_j <= lambda;  xi_j = 1 => rho_j >= lambda;  xi_j = 0 => rho_j <= 0
            const auto complement = verification.add_var(0., 1., Continuous, 0., "__al_complement_" + xi.name());
            const auto s = verification.add_var(0., Inf, Continuous, 0., "__al_sos_s_" + xi.name());
            const auto t = verification.add_var(0., Inf, Continuous, 0., "__al_sos_t_" + xi.name());
            verification.add_ctr(complement + xi == 1.);
            verification.add_ctr(rho - lambda <= 0.);
            verification.add_ctr(lambda - rho - s <= 0.);
            verification.add_ctr(rho - t <= 0.);
            verification.add(SOSCtr::SOS1(env, { s, xi }, { 1., 2. }));
            verification.add(SOSCtr::SOS1(env, { t, complement }, { 1., 2. }));
        }

        verification.use(*m_verification_optimizer);
        with_nested_resource_limits(*this, verification.optimizer(), [&] { verification.optimize(); });
        ++m_n_verifications;

        if (!update_bound(verification.get_best_bound())) {
            return;
        }

        if (Algorithm::get_absolute_gap() <= get_tol_mip_absolute_gap() || Algorithm::get_relative_gap() <= get_tol_mip_relative_gap()) {
            set_status(Optimal);
            set_reason(Proved);
            terminate();
            return;
        }

        const auto verification_status = verification.get_status();
        if ((verification_status != Optimal && verification_status != Feasible) || verification.get_n_solutions() == 0) {
            stop(verification.get_reason());
            return;
        }

        // Theorem 5 of the correction: the optimal free penalty is exact for D. It exceeds the current one when the
        // necessary condition holds but certification fails; it is doubled otherwise (numerical safeguard).
        const double optimal_penalty = verification.get_var_primal(lambda);
        penalty = optimal_penalty > penalty * (1. + 1e-9) ? optimal_penalty : 2. * penalty;
        ++m_n_penalty_increases;

        // A deferred certification checks the penalty once (Lefebvre and Subramanyam, 2025): the bound of T remains
        // valid, and the recovered penalty is reported for the next solves.
        if (m_single_verification) {
            m_last_penalty = penalty;
            m_penalty_warm_start = penalty;
            stop(NotSpecified);
            return;
        }

        if (get_remaining_time() <= 0) {
            stop(TimeLimit);
            return;
        }

    }

}

// ---------------------------------------------------------------------------------------------------------------------
// Deferred certification
// ---------------------------------------------------------------------------------------------------------------------

// A frozen copy of the bilevel problem of an uncertified solve, with its penalty and follower configurations.
// Certifying it verifies the penalty once with problem T, as prescribed by the correction.
class AL::CertificationContext : public idol::Bilevel::DeferredCertificationContext {
public:
    std::unique_ptr<Model> model;
    std::unique_ptr<idol::Bilevel::Description> description;
    std::unique_ptr<OptimizerFactory> master_optimizer;
    std::unique_ptr<OptimizerFactory> sub_problem_optimizer;
    std::unique_ptr<OptimizerFactory> verification_optimizer;
    bool follower_feasibility_check = true;
    double penalty = 1.;
    std::vector<PrimalPoint> configurations;

    // What the certification learned
    std::optional<double> recovered_penalty;
    unsigned int n_verifications = 0;

    idol::Bilevel::DeferredCertificate certify(const Optimizer& t_parent) override {

        if (!verification_optimizer) {
            throw Exception("Deferred certification requires a verification optimizer; call with_verification_optimizer().");
        }

        auto factory = idol::Bilevel::MinMax::AugmentedLagrangian(*description);
        factory.with_master_optimizer(*master_optimizer);
        factory.with_sub_problem_optimizer(*sub_problem_optimizer);
        factory.with_verification_optimizer(*verification_optimizer);
        factory.with_follower_feasibility_check(follower_feasibility_check);
        model->use(factory);

        auto& optimizer = model->optimizer().as<AL>();
        optimizer.m_single_verification = true;
        optimizer.m_penalty_warm_start = penalty;
        optimizer.m_configurations = configurations;

        with_nested_resource_limits(t_parent, optimizer, [&] { model->optimize(); });

        recovered_penalty = optimizer.m_penalty_warm_start;
        configurations = optimizer.m_configurations;
        n_verifications = optimizer.m_n_verifications;

        return { model->get_status(), model->get_reason(), model->get_best_bound() };
    }
};

double AL::get_estimated_bound() const {
    if (!m_estimated_bound) {
        throw Exception("No estimated bound is available.");
    }
    return *m_estimated_bound;
}

std::unique_ptr<idol::Bilevel::DeferredCertificationContext> AL::save_certification_context() const {

    if (!m_estimated_bound) {
        throw Exception("The last solve has no uncertified estimate to certify.");
    }

    auto result = std::make_unique<CertificationContext>();
    result->model = std::make_unique<Model>(parent().copy());
    result->description = std::make_unique<idol::Bilevel::Description>(m_description.lower_level(),
                                                                       m_description.lower_level_obj().affine());
    result->master_optimizer.reset(m_master_optimizer->clone());
    result->sub_problem_optimizer.reset(m_sub_problem_optimizer->clone());
    if (m_verification_optimizer) {
        result->verification_optimizer.reset(m_verification_optimizer->clone());
    }
    result->follower_feasibility_check = m_follower_feasibility_check;
    result->penalty = m_last_penalty;
    result->configurations = m_configurations;

    return result;
}

void AL::update_from_certification(const idol::Bilevel::DeferredCertificationContext& t_context) {

    const auto* context = dynamic_cast<const CertificationContext*>(&t_context);
    if (!context) {
        throw Exception("The certification context was not produced by an augmented Lagrangian optimizer.");
    }

    // The recovered penalty is a starting value only; the multiplier remains non-decreasing.
    if (context->recovered_penalty && (!m_penalty_warm_start || *context->recovered_penalty > *m_penalty_warm_start)) {
        m_penalty_warm_start = *context->recovered_penalty;
    }
    for (const auto& configuration : context->configurations) {
        add_unique(m_configurations, configuration);
    }

}
