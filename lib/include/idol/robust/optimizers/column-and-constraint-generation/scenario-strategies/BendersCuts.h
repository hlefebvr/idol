//
// Created by henri on 14.12.26.
//

#ifndef IDOL_CCG_BENDERSCUTS_H
#define IDOL_CCG_BENDERSCUTS_H

#include <memory>
#include <optional>
#include <vector>
#include "ScenarioStrategy.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ViolationNorm.h"
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/annotations/Annotation.h"

namespace idol::Robust::CCG {
    class BendersCuts;
    class BendersSeparation;
}

/**
 * Scenarios are represented by Benders cuts on the second-stage value instead of copies of the second-stage problem.
 *
 * For a scenario u and a master solution x^, the second-stage linear program Q(x^, u) is solved. Its dual bound D and
 * the duals pi of its rows give the cut  theta >= D + sum_r pi_r t_r(u) (x^ - x) + c(u) x,  valid for every x by
 * weak duality, where t_r(u) are the first-stage coefficients of row r and c(u) the uncertain first-stage costs. If the
 * second-stage problem is infeasible, the same construction applied to its phase-1 problem gives a feasibility cut.
 * Uncertain constraints without second-stage variables are added to the master problem as such.
 *
 * Scenarios added after the first master problem is solved are kept in a pool, whose cuts are refined by
 * Robust::CCG::BendersSeparation (semi-infinite constraint generation, Flambard, Arslan and Detienne, 2025). Without it,
 * each scenario receives a single cut (constraint generation, Bertsimas et al., 2012).
 *
 * The master problem must be bounded. By default, the initial scenarios are added as copies of the second-stage
 * problem. Alternatively, the master problem over the initial scenarios is solved once: its bound L gives the valid
 * floor c x + theta >= L, and the initial scenarios enter the pool with a cut at its solution.
 *
 * Requires continuous second-stage variables, a linear objective and an adjustable robust problem (no wait-and-see
 * follower).
 */
class idol::Robust::CCG::BendersCuts : public ScenarioStrategy {
public:
    /** A cut on the second-stage epigraph theta:  theta >= first_stage + constant, or 0 >= first_stage + constant. */
    struct Cut {
        bool feasibility = false;        ///< Whether the left-hand side is 0 (feasibility cut) rather than theta
        LinExpr<Var> first_stage;        ///< First-stage part of the right-hand side
        double constant = 0.;            ///< Constant part of the right-hand side
        double value_at_solution = 0.;   ///< Right-hand side at the master solution of the cut
    };

    /** The mountain climbing problem: max over u in U and (pi, alpha, beta) dual feasible of
     *  pi (b(u) - t(u) x^) + alpha l + beta u_y [+ c(u) x^], written as a minimization with two blocks, the uncertainty
     *  (block 0) and the duals of the second-stage problem (block 1). */
    struct MountainClimbing {
        std::unique_ptr<Model> model;                      ///< The problem
        std::optional<Annotation<unsigned int>> decomposition; ///< Block of each variable
        std::vector<Var> uncertainty;                      ///< Uncertainty variables (block 0)
        std::vector<Ctr> sources;                          ///< Second-stage rows of the original model
        std::vector<Var> row_duals;                        ///< Duals of these rows (block 1)
        std::vector<std::pair<Var, double>> bound_duals;   ///< Duals of the second-stage bounds, with the bounds (block 1)
        PrimalPoint initial_scenario;                      ///< The pooled scenario of departure
        PrimalPoint initial_duals;                         ///< The duals of its last cut

        /** The state of the current run, read by the iteration callback of the attached optimizer. */
        struct Run {
            PrimalPoint master_solution;                   ///< The master solution x^
            double best_value = 0.;                        ///< Best value of a cut at x^ so far
            double tolerance = 0.;                         ///< Minimal improvement
            std::vector<std::pair<PrimalPoint, bool>> iterates; ///< Improving iterates, and whether their duals are feasible
        };
        std::shared_ptr<Run> run = std::make_shared<Run>(); ///< Shared with the iteration callback
        bool has_optimizer = false;                        ///< Whether the optimizer of the problem is attached
    };
private:
    // Configuration
    std::unique_ptr<OptimizerFactory> m_optimizer;
    std::optional<bool> m_initial_scenarios_as_copies;
    std::optional<ViolationNorm> m_violation_norm;
    std::optional<bool> m_elastic_linking_rows_only;

    // Run-local state
    struct SecondStage;
    struct Recourse;
    std::shared_ptr<SecondStage> m_shared_second_stage; // with a fixed recourse, the second-stage problem of every scenario
    std::vector<std::shared_ptr<Recourse>> m_pool;
    std::vector<std::shared_ptr<Recourse>> m_candidates; // scenarios proposed by cut selection but not pooled
    unsigned int m_n_cuts = 0;
    unsigned int m_n_recourse_solves = 0;
    unsigned int m_n_separated_scenarios = 0;
    unsigned int m_n_mountain_climbing_problems = 0;
    unsigned int m_n_mountain_climbing_runs = 0;

    std::vector<Point<Var>> m_pending_initial_scenarios;
    std::vector<Cut> m_round_cuts;

    [[nodiscard]] const OptimizerFactory& optimizer() const;
    void check_applicability() const;
    [[nodiscard]] bool has_fixed_recourse() const;
    std::shared_ptr<Recourse> make_recourse(const Point<Var>& t_scenario);
    void make_phase_one(SecondStage& t_lp) const;
    [[nodiscard]] bool has_second_stage(const Ctr& t_ctr) const;
    std::shared_ptr<Recourse> find(const std::vector<std::shared_ptr<Recourse>>& t_recourses, const Point<Var>& t_scenario) const;
    void add_uncertain_first_stage_constraints(const Point<Var>& t_scenario) const;
    std::optional<Cut> compute_cut(Recourse& t_recourse, const PrimalPoint& t_first_stage);
    void add_cut(const Cut& t_cut);
    [[nodiscard]] double master_epigraph_value(const PrimalPoint& t_master_solution) const;
    [[nodiscard]] std::pair<LinExpr<Var>, double> row_at(const Ctr& t_ctr, const Point<Var>& t_scenario) const;
    [[nodiscard]] QuadExpr<Var> mountain_climbing_objective(const MountainClimbing& t_problem, const PrimalPoint& t_master_solution) const;
    void check_mountain_climbing(const Recourse& t_recourse) const;
    [[nodiscard]] LinExpr<Var> first_stage_cost_at(const Point<Var>& t_scenario) const;
protected:
    void initialize() override;
    void add_initial_scenario(const Point<Var>& t_scenario) override;
    void after_initial_scenarios() override;
    bool add_scenario(const Point<Var>& t_scenario) override;

    /** Whether the cut is violated by the master solution, beyond the optimality (or feasibility) tolerance. */
    [[nodiscard]] bool is_violated(const Cut& t_cut, const PrimalPoint& t_master_solution) const;

    /** The cut of the pooled scenario t_index at the master solution; none if the run was stopped. */
    std::optional<Cut> separate(unsigned int t_index, const PrimalPoint& t_master_solution);

    /** Cut of a scenario at the master solution, without pooling it; none if the run was stopped. */
    std::optional<Cut> separate(const Point<Var>& t_scenario, const PrimalPoint& t_master_solution);

    /** Adds a scenario to the pool and its cut at the master solution (or, if already pooled, its cut if violated).
     *  Returns whether the master problem changed; none if the run was stopped. */
    std::optional<bool> add_to_pool(const Point<Var>& t_scenario, const PrimalPoint& t_master_solution);

    /** Duals of the rows of the last solve of the pooled scenario t_index, as a linear function of the uncertainty
     *  evaluated at the master solution: the objective of cut selection. */
    [[nodiscard]] AffExpr<Var> scenario_objective(unsigned int t_index, const PrimalPoint& t_master_solution) const;

    /** Whether the scenario is already in the pool. */
    [[nodiscard]] bool is_pooled(const Point<Var>& t_scenario) const;

    /** Adds a scenario to the pool without a cut: its cut is computed when the pool is next separated. */
    void pool(const Point<Var>& t_scenario);

    /** Whether the dual feasible set of the second-stage problem depends on the uncertainty (uncertain second-stage
     *  coefficients or costs). */
    [[nodiscard]] bool has_uncertain_dual_feasible_set() const;

    /** The cut given by the duals of t_cut, the last cut of the pooled scenario t_index, at another scenario. Valid when
     *  the dual feasible set does not depend on the uncertainty. */
    [[nodiscard]] Cut cut_at(unsigned int t_index, const Cut& t_cut, const Point<Var>& t_scenario, const PrimalPoint& t_master_solution) const;

    /** Forgets the cuts added during the current round of separation, see add. */
    void start_round() { m_round_cuts.clear(); }

    /** Adds a cut to the master problem, unless the same cut was already added during the current round.
     *  Returns whether it was added. */
    bool add(const Cut& t_cut);

    /** The mountain climbing problem of the pooled scenario t_index at the master solution, starting from the scenario
     *  and the duals of its last cut. It is built once per pooled scenario; afterwards, only its objective, which
     *  depends on the master solution, and its starting duals are updated. Requires second-stage coefficients and
     *  costs that do not depend on the uncertainty. */
    MountainClimbing& mountain_climbing_problem(unsigned int t_index, const PrimalPoint& t_master_solution);

    /** The cut given by a point of the mountain climbing problem: valid by weak duality for its dual values. */
    [[nodiscard]] Cut cut_at(const MountainClimbing& t_problem, const PrimalPoint& t_point, const PrimalPoint& t_master_solution) const;

    /** The scenario of a point of the mountain climbing problem. */
    [[nodiscard]] Point<Var> scenario_at(const MountainClimbing& t_problem, const PrimalPoint& t_point) const;
public:
    BendersCuts() = default;

    /** Copies the configuration, not the run-local state. */
    BendersCuts(const BendersCuts& t_src);
    BendersCuts& operator=(const BendersCuts&) = delete;

    /** The optimizer of the second-stage linear programs and of cut selection; the master optimizer by default. */
    BendersCuts& with_optimizer(const OptimizerFactory& t_optimizer);

    /** Whether the initial scenarios are added as copies of the second-stage problem (true, by default), or bound the
     *  master problem through a valid floor computed by solving the master problem over them once. */
    BendersCuts& with_initial_scenarios_as_copies(bool t_value);

    /** The norm of the violation minimized by the phase one of an infeasible second stage (L1, by default); it gives
     *  the feasibility cuts. */
    BendersCuts& with_violation_norm(ViolationNorm t_norm);

    /** The phase one relaxes only the rows with first-stage variables (all rows, by default); the other rows must
     *  then be satisfiable for every scenario. */
    BendersCuts& with_elastic_linking_rows_only(bool t_value);

    /** The number of pooled scenarios of the last run. */
    [[nodiscard]] unsigned int get_n_pooled_scenarios() const { return m_pool.size(); }

    /** The number of cuts added during the last run. */
    [[nodiscard]] unsigned int get_n_cuts() const { return m_n_cuts; }

    /** The number of scenarios added by separations other than BendersSeparation during the last run. */
    [[nodiscard]] unsigned int get_n_separated_scenarios() const { return m_n_separated_scenarios; }

    /** The number of mountain climbing problems built during the last run (at most one per pooled scenario). */
    [[nodiscard]] unsigned int get_n_mountain_climbing_problems() const { return m_n_mountain_climbing_problems; }

    /** The number of mountain climbing runs during the last run. */
    [[nodiscard]] unsigned int get_n_mountain_climbing_runs() const { return m_n_mountain_climbing_runs; }

    /** The number of second-stage linear programs solved during the last run. */
    [[nodiscard]] unsigned int get_n_recourse_solves() const { return m_n_recourse_solves; }

    /** Returns a copy of the configuration. */
    [[nodiscard]] ScenarioStrategy* clone() const override { return new BendersCuts(*this); }

    friend class idol::Robust::CCG::BendersSeparation;
};

#endif //IDOL_CCG_BENDERSCUTS_H
