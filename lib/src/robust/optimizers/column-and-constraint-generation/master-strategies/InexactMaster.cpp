//
// Created by henri on 14.12.26.
//
#include <cmath>
#include <iostream>
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/InexactMaster.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/general/optimizers/NestedOptimizer.h"

idol::Robust::CCG::InexactMaster &idol::Robust::CCG::InexactMaster::with_initial_relative_gap(double t_value) {
    if (m_initial_relative_gap) {
        throw Exception("The initial relative gap has already been configured.");
    }
    if (t_value <= 0. || t_value >= 1.) {
        throw Exception("The initial relative gap must be in (0, 1).");
    }
    m_initial_relative_gap = t_value;
    return *this;
}

idol::Robust::CCG::InexactMaster &idol::Robust::CCG::InexactMaster::with_gap_reduction(double t_value) {
    if (m_gap_reduction) {
        throw Exception("The gap reduction has already been configured.");
    }
    if (t_value <= 0. || t_value >= 1.) {
        throw Exception("The gap reduction must be in (0, 1).");
    }
    m_gap_reduction = t_value;
    return *this;
}

idol::Robust::CCG::InexactMaster &idol::Robust::CCG::InexactMaster::with_exploration_tolerance(double t_value) {
    if (m_exploration_tolerance) {
        throw Exception("The exploration tolerance has already been configured.");
    }
    if (t_value <= 0.) {
        throw Exception("The exploration tolerance must be positive.");
    }
    m_exploration_tolerance = t_value;
    return *this;
}

idol::Robust::CCG::InexactMaster &idol::Robust::CCG::InexactMaster::with_aggressive_floor(bool t_value) {
    if (m_aggressive_floor) {
        throw Exception("The floor has already been configured.");
    }
    m_aggressive_floor = t_value;
    return *this;
}

idol::Robust::CCG::InexactMaster &idol::Robust::CCG::InexactMaster::with_time_limit(double t_initial, double t_increase) {
    if (m_initial_time_limit) {
        throw Exception("The time limit of the master problem has already been configured.");
    }
    if (t_initial <= 0. || t_increase <= 0.) {
        throw Exception("The time limit of the master problem and its increase must be positive.");
    }
    m_initial_time_limit = t_initial;
    m_time_limit_increase = t_increase;
    return *this;
}

idol::Robust::CCG::InexactMaster &idol::Robust::CCG::InexactMaster::with_exploitation_frequency(unsigned int t_value) {
    if (m_exploitation_frequency) {
        throw Exception("The exploitation frequency has already been configured.");
    }
    m_exploitation_frequency = t_value;
    return *this;
}

namespace {

// Sets the gaps of an optimizer for one solve and restores its own values afterwards, also if the solve throws.
class GapGuard {
    idol::Optimizer& m_optimizer;
    const double m_relative_gap;
    const double m_absolute_gap;
public:
    GapGuard(idol::Optimizer& t_optimizer, double t_relative_gap, double t_absolute_gap)
        : m_optimizer(t_optimizer),
          m_relative_gap(t_optimizer.get_tol_mip_relative_gap()),
          m_absolute_gap(t_optimizer.get_tol_mip_absolute_gap()) {
        m_optimizer.set_tol_mip_relative_gap(t_relative_gap);
        m_optimizer.set_tol_mip_absolute_gap(t_absolute_gap);
    }
    GapGuard(const GapGuard&) = delete;
    GapGuard& operator=(const GapGuard&) = delete;
    ~GapGuard() {
        m_optimizer.set_tol_mip_relative_gap(m_relative_gap);
        m_optimizer.set_tol_mip_absolute_gap(m_absolute_gap);
    }
};

}

void idol::Robust::CCG::InexactMaster::initialize() {

    const auto& parent = get_parent();
    const auto& optimizer = get_master().optimizer();

    // Target accuracy. If the last master problem is solved with a valid floor, with U^j - L^j <= max(g |U^j|, a), and
    // no violated scenario exists, then U <= U^j + tol_opt and LB >= L^j, so that U - LB <= max(g |U^j|, a) + tol_opt.
    // With g <= eps / 2 and a <= eps_abs / 2, column-and-constraint generation then terminates, up to the optimality
    // tolerance tol_opt of the separation. Tighter tolerances of the master optimizer are kept.
    const double master_relative_gap = optimizer.get_tol_mip_relative_gap();
    const double master_absolute_gap = optimizer.get_tol_mip_absolute_gap();
    m_min_relative_gap = std::min(master_relative_gap, parent.get_tol_mip_relative_gap() / 2.);
    m_min_absolute_gap = std::min(master_absolute_gap, parent.get_tol_mip_absolute_gap() / 2.);
    // A bound is accepted above an invalid floor only beyond the tolerances of the master optimizer (Proposition 5).
    m_validity_margin_relative = master_relative_gap;
    m_validity_margin_absolute = master_absolute_gap;
    m_relative_gap = std::max(m_initial_relative_gap.value_or(.02), m_min_relative_gap);
    m_absolute_gap = std::max(master_absolute_gap, m_min_absolute_gap);

    // The master optimizer is never given more time than its own limit.
    m_master_time_limit = optimizer.get_param_time_limit();
    m_time_limit = m_initial_time_limit.value_or(Inf);

    // Finite convergence requires the exploration tolerance to be below eps / (1 + eps) (Theorem 4).
    const double epsilon = parent.get_tol_mip_relative_gap();
    const double limit = epsilon / (1. + epsilon);
    if (m_exploration_tolerance && *m_exploration_tolerance >= limit) {
        throw Exception("The exploration tolerance of the inexact master strategy must be below eps / (1 + eps), "
                        "where eps is the relative gap tolerance of column-and-constraint generation.");
    }
    m_tolerance = m_exploration_tolerance.value_or(.75 * limit);

    m_floor_ctr.reset();
    m_floor = -Inf;
    m_solved_floor = -Inf;
    m_last_floor_was_valid = true;
    m_last_solve_was_stopped = false;
    m_last_master_value = Inf;
    m_n_solves_without_valid_bound = 0;
    m_n_exploitations = 0;
    m_n_valid_bounds = 0;
}
bool idol::Robust::CCG::InexactMaster::is_valid_floor(double t_floor) const {
    return is_neg_inf(t_floor) || t_floor <= get_parent().get_best_bound();
}

void idol::Robust::CCG::InexactMaster::update_floor() {

    auto& master = get_master();
    const auto& formulation = get_parent().get_formulation();

    // The floor is imposed on the objective, i.e., on the first-stage cost plus the second-stage epigraph. Since the
    // epigraph is unbounded above, the master value becomes max(m, L) and feasibility is unchanged. Without epigraph,
    // the floor would restrict the first-stage decisions, so it is not imposed.
    const bool has_epigraph = formulation.has_second_stage_epigraph() && master.has(formulation.second_stage_epigraph());
    const double floor = has_epigraph ? m_floor : -Inf;

    if (is_neg_inf(floor)) {
        if (m_floor_ctr) {
            master.remove(*m_floor_ctr);
            m_floor_ctr.reset();
        }
        m_solved_floor = -Inf;
        return;
    }

    const auto& objective = master.get_obj_expr();
    if (objective.has_quadratic()) {
        throw Exception("The inexact master strategy requires a linear master objective.");
    }

    const double rhs = floor - objective.affine().constant();
    if (m_floor_ctr) {
        master.set_ctr_rhs(*m_floor_ctr, rhs);
    } else {
        LinExpr<Var> lhs = objective.affine().linear();
        m_floor_ctr = master.add_ctr(TempCtr(std::move(lhs), GreaterOrEqual, rhs), "inexact_master_floor");
    }
    m_solved_floor = floor;
}

void idol::Robust::CCG::InexactMaster::solve_master_problem() {

    const auto& parent = get_parent();
    auto& master = get_master();
    auto& optimizer = master.optimizer();

    while (true) {

        update_floor();
        m_last_floor_was_valid = is_valid_floor(m_solved_floor);

        const double time_limit = std::min(m_time_limit, m_master_time_limit);
        const double remaining_time = parent.get_remaining_time();

        {
            const GapGuard guard(optimizer, m_relative_gap, m_absolute_gap);
            with_nested_resource_limits(parent, optimizer, parent.get_param_thread_limit(), time_limit, [&] { master.optimize(); });
        }

        // Only a stop at the time limit of this strategy is part of the method; other limits end the run.
        m_last_solve_was_stopped = master.get_reason() == TimeLimit
                && time_limit < m_master_time_limit
                && time_limit < remaining_time;

        // Without a solution, the master problem is solved again with more time (by Proposition 5, the floor
        // cannot make it infeasible).
        if (!m_last_solve_was_stopped || master.get_status() == Feasible) {
            return;
        }

        m_time_limit += m_time_limit_increase;
        if (parent.get_param_logs()) {
            std::cout << "The master problem has no solution within its time limit; it is increased to " << m_time_limit << " s." << std::endl;
        }
    }

}

std::optional<double> idol::Robust::CCG::InexactMaster::process_master_problem() {

    const auto& master = get_master();
    const auto status = master.get_status();
    const double bound = master.get_best_bound();

    if (status == Optimal || status == Feasible) {
        m_last_master_value = master.get_best_obj(); // U^j
    }

    // If L > v*, the master value is exactly L (Proposition 5), so a bound above L proves L <= v*. The margin
    // absorbs the tolerances of the master optimizer.
    const double margin = m_validity_margin_absolute + m_validity_margin_relative * std::abs(m_solved_floor);
    std::optional<double> result;
    if (m_last_floor_was_valid || bound > m_solved_floor + margin) {
        result = bound;
        ++m_n_valid_bounds;
        m_n_solves_without_valid_bound = 0;
    } else {
        ++m_n_solves_without_valid_bound;
    }

    // Floor of the next master problem (step 1.3).
    const double lower_bound = std::max(get_parent().get_best_bound(), result.value_or(-Inf));
    const bool aggressive = m_aggressive_floor.value_or(true);
    m_floor = aggressive && (status == Optimal || status == Feasible) ? m_last_master_value : lower_bound;

    return result;
}

bool idol::Robust::CCG::InexactMaster::is_last_solve_at_full_accuracy() const {
    return m_last_floor_was_valid
           && m_relative_gap <= m_min_relative_gap
           && m_absolute_gap <= m_min_absolute_gap
           && !m_last_solve_was_stopped;
}

bool idol::Robust::CCG::InexactMaster::backtrack(bool t_scenarios_added) {

    if (t_scenarios_added) {
        // Exploitation if the master value is close to the upper bound (step 3), or if no valid lower bound has been
        // obtained for too long (Algorithm 3). The scenarios are added in any case.
        const double upper_bound = get_parent().get_best_obj();
        const bool close = !is_pos_inf(upper_bound) && upper_bound - m_last_master_value < m_tolerance * std::abs(upper_bound);
        const bool overdue = m_exploitation_frequency && m_n_solves_without_valid_bound > *m_exploitation_frequency;
        return (close || overdue) && exploit();
    }

    // No violated scenario: the upper bound is at most the master value (up to the optimality tolerance), and only a
    // more accurate master problem can close the gap. The next master problem is solved with a valid floor, tighter
    // gaps or more time, unless the last one already was as accurate as the strategy allows.
    if (is_last_solve_at_full_accuracy()) {
        return false;
    }

    exploit();
    return true;
}

bool idol::Robust::CCG::InexactMaster::exploit() {

    const bool floor_changes = !is_valid_floor(m_floor);
    const bool gaps_change = m_relative_gap > m_min_relative_gap || m_absolute_gap > m_min_absolute_gap;
    const bool time_changes = m_last_solve_was_stopped;
    if (!floor_changes && !gaps_change && !time_changes) {
        return false;
    }

    ++m_n_exploitations;
    const double reduction = m_gap_reduction.value_or(.8);
    m_floor = get_parent().get_best_bound(); // L_l, valid
    m_relative_gap = std::max(m_relative_gap * reduction, m_min_relative_gap);
    m_absolute_gap = std::max(m_absolute_gap * reduction, m_min_absolute_gap);
    if (!is_pos_inf(m_time_limit)) {
        m_time_limit += m_time_limit_increase;
    }
    m_n_solves_without_valid_bound = 0;

    if (get_parent().get_param_logs()) {
        std::cout << "Exploitation: floor = " << m_floor << ", gaps of the master problem = " << m_relative_gap
                  << " (relative), " << m_absolute_gap << " (absolute)";
        if (!is_pos_inf(m_time_limit)) {
            std::cout << ", time limit = " << m_time_limit << " s";
        }
        std::cout << "." << std::endl;
    }

    return true;
}
