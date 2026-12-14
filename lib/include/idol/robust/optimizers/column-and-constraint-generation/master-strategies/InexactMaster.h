//
// Created by henri on 14.12.26.
//

#ifndef IDOL_CCG_INEXACTMASTER_H
#define IDOL_CCG_INEXACTMASTER_H

#include "MasterStrategy.h"
#include "idol/mixed-integer/modeling/constraints/Ctr.h"
#include "idol/general/numericals.h"

namespace idol::Robust::CCG {
    class InexactMaster;
}

/**
 * Inexact column-and-constraint generation (Tsang, Shehadeh and Curtis, 2023).
 *
 * The master problem is solved to a relative gap, possibly within a time limit, and is given a floor L on its
 * objective, with the second-stage epigraph unbounded above: its value is then max(m, L), where m is the value of the
 * master problem without floor. Its bound is a valid lower bound on the robust problem if the floor is valid, i.e., at
 * most the current lower bound, or if the bound exceeds the floor. After each master solve, the floor is set to the
 * value of the master solution (aggressive floor) or to the current lower bound.
 *
 * When the master value is close to the upper bound, or when no violated scenario is found, the algorithm exploits:
 * the floor is reset to the current lower bound, the relative gap is reduced and the time limit is increased.
 * Optionally, it also exploits when no valid lower bound has been obtained for a given number of master solves.
 *
 * The relative and absolute gaps of the master problem are reduced down to targets derived from the tolerances of
 * column-and-constraint generation (half of them), or to those of the master optimizer if they are tighter. A master
 * problem solved with a valid floor at these targets, without violated scenario, closes the gap.
 *
 * Differences with the published algorithm: violated scenarios found when exploiting are added to the master problem;
 * the gaps are computed with absolute values, so that objectives need not be positive; the absolute gap of the master
 * problem is controlled as well; an exploitation that would change nothing is not performed; and the solution returned
 * is the certified incumbent.
 *
 * M. Y. Tsang, K. S. Shehadeh and F. E. Curtis (2023). An inexact column-and-constraint generation method to solve
 * two-stage robust optimization problems. Operations Research Letters 51(1), 92-98.
 */
class idol::Robust::CCG::InexactMaster : public MasterStrategy {
    // Configuration
    std::optional<double> m_initial_relative_gap;
    std::optional<double> m_gap_reduction;
    std::optional<double> m_exploration_tolerance;
    std::optional<bool> m_aggressive_floor;
    std::optional<double> m_initial_time_limit;
    double m_time_limit_increase = 0.;
    std::optional<unsigned int> m_exploitation_frequency;

    // Run-local state
    double m_relative_gap = Inf;           // current relative gap of the master problem
    double m_absolute_gap = Inf;           // current absolute gap of the master problem
    double m_min_relative_gap = 0.;        // target accuracy of the master problem
    double m_min_absolute_gap = 0.;
    double m_validity_margin_relative = 0.;// tolerances of the master optimizer, used to accept bounds above the floor
    double m_validity_margin_absolute = 0.;
    double m_master_time_limit = Inf;      // time limit of the master optimizer, never exceeded
    double m_time_limit = Inf;             // current time limit of the master problem
    double m_tolerance = 0.;               // exploration tolerance used in this run
    std::optional<Ctr> m_floor_ctr;
    double m_floor = -Inf;                 // L
    double m_solved_floor = -Inf;          // floor of the last master solve
    bool m_last_floor_was_valid = true;
    bool m_last_solve_was_stopped = false; // the last master solve stopped at the time limit of the strategy
    double m_last_master_value = Inf;      // U^j
    unsigned int m_n_solves_without_valid_bound = 0;
    unsigned int m_n_exploitations = 0;
    unsigned int m_n_valid_bounds = 0;
protected:
    void initialize() override;
    void solve_master_problem() override;
    [[nodiscard]] bool accepts_stopped_master_problem() const override { return m_last_solve_was_stopped; }
    std::optional<double> process_master_problem() override;
    bool backtrack(bool t_scenarios_added) override;

    /** Resets the floor to the current lower bound, reduces the gaps and increases the time limit. Returns false, and
     *  does nothing, if none of them would change the next master problem. */
    bool exploit();

    /** Imposes the current floor on the master objective, if the master problem has an epigraph. */
    void update_floor();

    /** Whether the floor is at most the current lower bound, hence at most the optimal value. */
    [[nodiscard]] bool is_valid_floor(double t_floor) const;

    /** Whether the last master problem was solved with a valid floor, at the target gaps, without being stopped by the
     *  time limit of the strategy: solving it again cannot bring anything new. */
    [[nodiscard]] bool is_last_solve_at_full_accuracy() const;
public:
    /** The initial relative gap of the master problem, 0.02 by default. */
    InexactMaster& with_initial_relative_gap(double t_value);

    /** The factor by which the relative gap is reduced at each exploitation, 0.8 by default. */
    InexactMaster& with_gap_reduction(double t_value);

    /** Exploits if the master value is within this relative distance of the upper bound. By default, 0.75 eps / (1 + eps),
     *  where eps is the relative gap tolerance of column-and-constraint generation. */
    InexactMaster& with_exploration_tolerance(double t_value);

    /** Sets the floor to the value of the master solution (true, by default) or to the current lower bound (false). */
    InexactMaster& with_aggressive_floor(bool t_value);

    /** Solves the master problem within a time limit, increased by t_increase at each exploitation. */
    InexactMaster& with_time_limit(double t_initial, double t_increase);

    /** Exploits when no valid lower bound has been obtained for more than t_value master solves. */
    InexactMaster& with_exploitation_frequency(unsigned int t_value);

    /** The number of exploitations of the last run. */
    [[nodiscard]] unsigned int get_n_exploitations() const { return m_n_exploitations; }

    /** The number of master solves of the last run that provided a valid lower bound. */
    [[nodiscard]] unsigned int get_n_valid_bounds() const { return m_n_valid_bounds; }

    /** The relative gap of the master problem at the end of the last run. */
    [[nodiscard]] double get_relative_gap() const { return m_relative_gap; }

    /** The absolute gap of the master problem at the end of the last run. */
    [[nodiscard]] double get_absolute_gap() const { return m_absolute_gap; }

    /** The time limit of the master problem at the end of the last run. */
    [[nodiscard]] double get_time_limit() const { return m_time_limit; }

    /** Returns a copy of the configuration. */
    [[nodiscard]] MasterStrategy* clone() const override { return new InexactMaster(*this); }
};

#endif //IDOL_CCG_INEXACTMASTER_H
