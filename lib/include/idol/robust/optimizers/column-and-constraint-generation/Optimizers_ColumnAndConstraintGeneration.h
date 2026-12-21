//
// Created by henri on 11.12.24.
//

#ifndef IDOL_OPTIMIZERS_COLUMNANDCONSTRAINTGENERATION_H
#define IDOL_OPTIMIZERS_COLUMNANDCONSTRAINTGENERATION_H

#include "idol/robust/modeling/Description.h"
#include "idol/general/optimizers/Algorithm.h"
#include "idol/general/optimizers/OptimizerFactory.h"
#include "Formulation.h"
#include "idol/bilevel/modeling/Description.h"
#include "separation/Separation.h"
#include "master-strategies/MasterStrategy.h"
#include "scenario-strategies/ScenarioStrategy.h"

namespace idol::Optimizers::Robust {
    class ColumnAndConstraintGeneration;
}

class idol::Optimizers::Robust::ColumnAndConstraintGeneration : public Algorithm {

    const ::idol::Robust::Description &m_robust_description;
    const ::idol::Bilevel::Description &m_bilevel_description;
    std::unique_ptr<OptimizerFactory> m_master_optimizer;
    std::unique_ptr<idol::CCG::Formulation> m_formulation;
    bool m_check_for_repeated_scenarios;
    bool m_with_iteration_solution_pool;
    std::vector<PrimalPoint> m_iteration_solutions;
    unsigned int m_solution_index = 0;
    unsigned int m_n_iterations = 0;        // outer iterations: a master solve followed by a search for new scenarios
    unsigned int m_n_master_solves = 0;
    unsigned int m_n_feasibility_scenarios_added = 0;
    unsigned int m_n_optimality_scenarios_added = 0;
    unsigned int m_n_unified_scenarios_added = 0;
    unsigned int m_n_heuristic_scenarios_added = 0;
    bool m_last_iteration_was_inner = false; // the last master solve was only followed by an inner separation
    bool m_bound_stalled = false; // the last master solve did not increase the lower bound

    // Initial scenarios
    std::vector<Point<Var>> m_initial_scenarios;
    std::unique_ptr<OptimizerFactory> m_initial_scenario_by_minimization;
    std::unique_ptr<OptimizerFactory> m_initial_scenario_by_maximization;

    // Separation
    const bool m_with_annotation_for_infeasible_scenario = true;
    std::vector<std::unique_ptr<idol::Robust::CCG::Separation>> m_separations;
    unsigned int m_separation_index = 0;

    // Master problem
    std::unique_ptr<idol::Robust::CCG::MasterStrategy> m_master_strategy;
    std::unique_ptr<idol::Robust::CCG::ScenarioStrategy> m_scenario_strategy;

    std::optional<PrimalPoint> m_last_master_solution;
    std::optional<PrimalPoint> m_incumbent_solution;

    // Deferred certification: estimated upper bound and its first-stage solution, distinct from the certified ones.
    double m_estimated_upper_bound = Inf;
    std::optional<PrimalPoint> m_estimated_incumbent;
    idol::Robust::CCG::Separation* m_estimate_separation = nullptr;
    bool m_estimate_certified = false;
    unsigned int m_n_certifications = 0;

    // Timers
    Timer m_master_timer;
    Timer m_separation_timer;
public:
    ColumnAndConstraintGeneration(const Model& t_parent,
                                  const ::idol::Robust::Description &t_robust_description,
                                  const ::idol::Bilevel::Description &t_bilevel_description,
                                  const OptimizerFactory &t_master_optimizer,
                                  std::vector<Point<Var>> t_initial_scenarios,
                                  OptimizerFactory* t_initial_scenario_by_minimization,
                                  OptimizerFactory* t_initial_scenario_by_maximization,
                                  const std::list<std::unique_ptr<idol::Robust::CCG::Separation>>& t_separations,
                                  bool t_check_for_repeated_scenarios,
                                  bool t_with_iteration_solution_pool,
                                  const idol::Robust::CCG::MasterStrategy& t_master_strategy,
                                  const idol::Robust::CCG::ScenarioStrategy& t_scenario_strategy);

    [[nodiscard]] std::string name() const override;

    void validate_edit(ModelEdit, const Var* = nullptr, const Ctr* = nullptr) const override {
        throw Exception("Editing an active column-and-constraint generation formulation is not supported.");
    }

    [[nodiscard]] double get_var_primal(const Var &t_var) const override;
    [[nodiscard]] double get_var_reduced_cost(const Var &t_var) const override;
    [[nodiscard]] double get_var_ray(const Var &t_var) const override;
    [[nodiscard]] double get_ctr_dual(const Ctr &t_ctr) const override;
    [[nodiscard]] double get_ctr_farkas(const Ctr &t_ctr) const override;
    [[nodiscard]] const PrimalPoint& get_last_master_solution() const;
    /** The master point at the current solution index; its status describes the master solve, not robust feasibility. */
    [[nodiscard]] const PrimalPoint& get_selected_iteration_solution() const;
    [[nodiscard]] bool selected_solution_is_incumbent() const;

    [[nodiscard]] unsigned int get_n_solutions() const override;
    [[nodiscard]] unsigned int get_solution_index() const override;
    [[nodiscard]] unsigned int get_n_scenarios() const { return m_formulation->n_added_scenarios(); }
    /** The best uncertified estimate of the robust value (deferred certification); not a certified upper bound. */
    [[nodiscard]] double get_estimated_upper_bound() const { return m_estimated_upper_bound; }
    /** The number of deferred certifications performed during the last solve. */
    [[nodiscard]] unsigned int get_n_certifications() const { return m_n_certifications; }
    /** The number of outer iterations of the last run, i.e., of master solves followed by a search for new scenarios.
     *  Master solves followed only by an inner separation (Robust::CCG::BendersSeparation) are not counted; the
     *  iteration limit applies to outer iterations. */
    [[nodiscard]] unsigned int get_n_iterations() const { return m_n_iterations; }
    /** The number of master solves of the last run, inner iterations included. */
    [[nodiscard]] unsigned int get_n_master_solves() const { return m_n_master_solves; }
    [[nodiscard]] bool is_generated_scenario(const Point<Var>& t_scenario) const;

    /**
     * Sets the tolerances of a sub-solver (master problem or separation) that the user did not set: a tenth of the
     * gap, integrality and feasibility tolerances of CCG, so that the inaccuracy of the sub-solvers never consumes
     * the tolerances of CCG itself. The optimality tolerance of a sub-solver keeps its own meaning (e.g., reduced
     * costs) and is not managed.
     */
    void manage_sub_solver_tolerances(Optimizer& t_sub_solver) const;

    /**
     * The value from which a scenario at the master solution is added: it exceeds the master objective by the
     * absolute gap, so that a scenario already in the master problem is never added again, and it does not close the
     * gap with the current lower bound. Separations that stop at the first violating scenario stop at this value.
     */
    [[nodiscard]] double violation_threshold(double t_master_objective) const;

    /** Whether a scenario of value t_value at the master solution is added (see violation_threshold). */
    [[nodiscard]] bool is_violating_value(double t_value, double t_master_objective) const;
    [[nodiscard]] unsigned int get_n_feasibility_scenarios_added() const { return m_n_feasibility_scenarios_added; }
    [[nodiscard]] unsigned int get_n_optimality_scenarios_added() const { return m_n_optimality_scenarios_added; }
    [[nodiscard]] unsigned int get_n_unified_scenarios_added() const { return m_n_unified_scenarios_added; }
    [[nodiscard]] unsigned int get_n_heuristic_scenarios_added() const { return m_n_heuristic_scenarios_added; }
    [[nodiscard]] const Timer& get_master_timer() const { return m_master_timer; }
    [[nodiscard]] const Timer& get_separation_timer() const { return m_separation_timer; }
    [[nodiscard]] bool check_for_repeated_scenarios() const { return m_check_for_repeated_scenarios; }

    [[nodiscard]] const idol::CCG::Formulation& get_formulation() const { return *m_formulation; }
    [[nodiscard]] const idol::Robust::CCG::MasterStrategy& get_master_strategy() const { return *m_master_strategy; }
    [[nodiscard]] const idol::Robust::CCG::ScenarioStrategy& get_scenario_strategy() const { return *m_scenario_strategy; }
    [[nodiscard]] const idol::Robust::Description& get_robust_description() const { return m_robust_description; }
    [[nodiscard]] const idol::Bilevel::Description& get_bilevel_description() const { return m_bilevel_description; }

protected:
    void add(const Var &t_var) override;
    void add(const Ctr &t_ctr) override;
    void add(const QCtr &t_ctr) override;
    void remove(const Var &t_var) override;
    void remove(const Ctr &t_ctr) override;
    void remove(const QCtr &t_ctr) override;
    void update() override;
    void write(const std::string &t_name) override;
    void hook_before_optimize() override;
    void hook_optimize() override;
    void set_solution_index(unsigned int t_index) override;
    void update_obj() override;
    void update_rhs() override;
    void update_obj_constant() override;
    void update_mat_coeff(const Ctr &t_ctr, const Var &t_var) override;
    void update_ctr_type(const Ctr &t_ctr) override;
    void update_ctr_rhs(const Ctr &t_ctr) override;
    void update_var_type(const Var &t_var) override;
    void update_var_lb(const Var &t_var) override;
    void update_var_ub(const Var &t_var) override;
    void update_var_obj(const Var &t_var) override;

    void add_initial_scenarios();
    void add_initial_scenario_by_min_or_max(const OptimizerFactory& t_optimizer, double t_coefficient);
    void solve_master_problem();
    void check_termination_criteria();
    bool certify_estimate();
    bool certify_if_estimated_gap_closed();
    [[nodiscard]] std::optional<double> evaluate_first_stage_objective(const PrimalPoint& t_first_stage) const;

    void log_banner();
    void log_iteration();
    void log_iteration_separator();

    void solve_adversarial_problem();

    friend class idol::Robust::CCG::MasterStrategy;
    friend class idol::Robust::CCG::ScenarioStrategy;
    friend class idol::Robust::CCG::Separation;
};


#endif //IDOL_OPTIMIZERS_COLUMNANDCONSTRAINTGENERATION_H
