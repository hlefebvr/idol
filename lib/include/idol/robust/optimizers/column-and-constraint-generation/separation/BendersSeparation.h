//
// Created by henri on 14.12.26.
//

#ifndef IDOL_CCG_BENDERSSEPARATION_H
#define IDOL_CCG_BENDERSSEPARATION_H

#include <functional>
#include <optional>
#include "Separation.h"
#include "idol/mixed-integer/modeling/models/Model.h"

namespace idol {
    class PADM;
}

namespace idol::Robust::CCG {
    class BendersSeparation;
}

/**
 * Separates Benders cuts for the scenarios already in the master problem (the inner loop of semi-infinite constraint
 * generation, Flambard, Arslan and Detienne, 2025). Requires Robust::CCG::BendersCuts as scenario strategy, and is
 * meant to be placed before the separations that search for new scenarios: the master problem is then solved again as
 * long as a pooled scenario has a violated cut.
 *
 * For each pooled scenario u, the second-stage linear program at the master solution x^ gives a cut, added if it is
 * violated. With cut selection, the duals pi of this cut define the scenario u' maximizing
 * pi (b(u') - t(u') x^) over the uncertainty set, and the cut of pi at u' replaces the cut of u (if the dual feasible set
 * depends on the uncertainty, the cut of u' is computed on its own and added if it is deeper). With pool expansion, u' is
 * also added to the pool, and separated at the next round. A cut is added at most once per round. With mountain climbing, cut selection is repeated by alternating between the scenario and the duals
 * (an alternating direction method, solved by idol::PADM with two blocks), and the last scenario is added to the pool;
 * optionally, every intermediate scenario is pooled, and every intermediate cut, valid by weak duality, is added.
 * Mountain climbing requires second-stage coefficients and costs that do not depend on the uncertainty.
 *
 * These heuristics only propose scenarios and cuts: every cut is valid.
 *
 * This separation never certifies an upper bound.
 */
class idol::Robust::CCG::BendersSeparation : public Separation {
    std::optional<bool> m_cut_selection;
    std::optional<bool> m_pool_expansion;
    std::optional<bool> m_mountain_climbing;
    std::optional<bool> m_all_scenarios;
    std::optional<bool> m_all_cuts;
    std::function<void(idol::PADM&)> m_mountain_climbing_configuration;

    // Run-local state
    std::optional<Model> m_selection_model;
    unsigned int m_n_selected_scenarios = 0;
protected:
    /** Resets the run-local state. */
    void initialize() override;

    /** Separates the pooled scenarios at the current master solution. */
    void operator()() override;

    /** Cut selection: a scenario maximizing an affine function over the uncertainty set; none if not solved. */
    std::optional<Point<Var>> select_scenario(const AffExpr<Var>& t_objective);

    /** Mountain climbing from the pooled scenario t_index, whose cut has value t_value at the master solution.
     *  Returns false if the run was stopped. */
    bool climb(unsigned int t_index, double t_value, const PrimalPoint& t_master_solution);
public:
    BendersSeparation() = default;

    /** Copies the configuration, not the run-local state. */
    BendersSeparation(const BendersSeparation& t_src);
    BendersSeparation& operator=(const BendersSeparation&) = delete;

    /** Searches for a deeper cut with the duals of a violated cut (cut selection). */
    BendersSeparation& with_cut_selection(bool t_value);

    /** Adds the scenarios found by cut selection to the pool (pool expansion); implies cut selection. */
    BendersSeparation& with_pool_expansion(bool t_value);

    /** Repeats cut selection by alternating between scenario and duals (mountain climbing); implies pool expansion. */
    BendersSeparation& with_mountain_climbing(bool t_value);

    /** With mountain climbing, adds every intermediate scenario to the pool. */
    BendersSeparation& with_mountain_climbing_scenarios(bool t_value);

    /** With mountain climbing, adds every intermediate cut that is violated. */
    BendersSeparation& with_mountain_climbing_cuts(bool t_value);

    /** Configures the idol::PADM optimizer of mountain climbing, after its default configuration (blocks, warm start,
     *  sub-problem optimizer and iteration callback), e.g., its style or its logs. */
    BendersSeparation& with_mountain_climbing_configuration(std::function<void(idol::PADM&)> t_configuration);

    /** The number of scenarios proposed by cut selection or mountain climbing during the last run. */
    [[nodiscard]] unsigned int get_n_selected_scenarios() const { return m_n_selected_scenarios; }

    /** Returns a copy of the configuration. */
    [[nodiscard]] Separation* clone() const override { return new BendersSeparation(*this); }

    /** The inner loop of semi-infinite constraint generation. */
    [[nodiscard]] bool is_inner() const override { return true; }
};

#endif //IDOL_CCG_BENDERSSEPARATION_H
