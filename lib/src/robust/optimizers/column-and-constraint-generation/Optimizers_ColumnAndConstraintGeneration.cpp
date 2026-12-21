//
// Created by henri on 11.12.24.
//
#include <idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h>
#include <idol/mixed-integer/modeling/expressions/operations/operators.h>
#include <idol/bilevel/optimizers/BilevelOptimizerInterface.h>
#include <idol/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.h>
#include <idol/bilevel/modeling/write_to_file.h>
#include <algorithm>
#include <cassert>
#include "idol/general/optimizers/logs.h"
#include "idol/general/optimizers/NestedOptimizer.h"

idol::Optimizers::Robust::ColumnAndConstraintGeneration::ColumnAndConstraintGeneration(const idol::Model &t_parent,
                                                                                       const idol::Robust::Description &t_robust_description,
                                                                                       const idol::Bilevel::Description &t_bilevel_description,
                                                                                       const idol::OptimizerFactory &t_master_optimizer,
                                                                                       std::vector<Point<Var>> t_initial_scenarios,
                                                                                       OptimizerFactory* t_initial_scenario_by_minimization,
                                                                                       OptimizerFactory* t_initial_scenario_by_maximization,
                                                                                       const std::list<std::unique_ptr<idol::Robust::CCG::Separation>>& t_separations,
                                                                                       bool t_check_for_repeated_scenarios,
                                                                                       bool t_with_iteration_solution_pool,
                                                                                       const idol::Robust::CCG::MasterStrategy& t_master_strategy,
                                                                                       const idol::Robust::CCG::ScenarioStrategy& t_scenario_strategy)
                                                                                       : Algorithm(t_parent),
                                                                                         m_robust_description(t_robust_description),
                                                                                         m_bilevel_description(t_bilevel_description),
                                                                                         m_master_optimizer(t_master_optimizer.clone()),
                                                                                         m_initial_scenario_by_minimization(t_initial_scenario_by_minimization),
                                                                                         m_initial_scenario_by_maximization(t_initial_scenario_by_maximization),
                                                                                         m_initial_scenarios(std::move(t_initial_scenarios)),
                                                                                         m_check_for_repeated_scenarios(t_check_for_repeated_scenarios),
                                                                                         m_with_iteration_solution_pool(t_with_iteration_solution_pool),
                                                                                         m_master_strategy(t_master_strategy.clone()),
                                                                                         m_scenario_strategy(t_scenario_strategy.clone()) {

    m_separations.reserve(t_separations.size());
    for (const auto& optimizer : t_separations) {
        m_separations.emplace_back(optimizer->clone());
    }

}

const idol::PrimalPoint& idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_last_master_solution() const {
    if (!m_last_master_solution) {
        throw Exception("Last master solution is not available.");
    }
    return *m_last_master_solution;
}

bool idol::Optimizers::Robust::ColumnAndConstraintGeneration::selected_solution_is_incumbent() const {
    return m_incumbent_solution && m_solution_index == 0;
}

const idol::PrimalPoint& idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_selected_iteration_solution() const {
    const auto offset = m_incumbent_solution ? 1u : 0u;
    if (!m_with_iteration_solution_pool || m_solution_index < offset ||
        m_solution_index - offset >= m_iteration_solutions.size()) {
        throw Exception("The selected solution is not a stored master candidate.");
    }
    return m_iteration_solutions[m_solution_index - offset];
}

std::string idol::Optimizers::Robust::ColumnAndConstraintGeneration::name() const {
    return "column-and-constraint generation";
}

double idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_var_primal(const idol::Var &t_var) const {
    if (m_bilevel_description.is_lower(t_var)) {
        throw Exception("A CCG solution specifies first-stage variables only; recourse depends on the uncertainty scenario.");
    }
    if (!parent().has(t_var)) {
        throw Exception("An uncertainty parameter is not a decision variable of the robust model.");
    }
    if (selected_solution_is_incumbent()) {
        return m_incumbent_solution->get(t_var);
    }
    return get_selected_iteration_solution().get(t_var);
}

double idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_var_reduced_cost(const idol::Var &t_var) const {
    throw Exception("Not implemented get_var_reduced_cost");
}

double idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_var_ray(const idol::Var &t_var) const {
    throw Exception("Not implemented get_var_ray");
}

double idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_ctr_dual(const idol::Ctr &t_ctr) const {
    throw Exception("Not implemented get_ctr_dual");
}

double idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_ctr_farkas(const idol::Ctr &t_ctr) const {
    throw Exception("Not implemented get_ctr_farkas");
}

unsigned int idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_n_solutions() const {
    return (m_incumbent_solution ? 1u : 0u) + static_cast<unsigned int>(m_iteration_solutions.size());
}

unsigned int idol::Optimizers::Robust::ColumnAndConstraintGeneration::get_solution_index() const {
    return m_solution_index;
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::add(const idol::Var &t_var) {
    throw Exception("Not implemented add");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::add(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented add");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::add(const idol::QCtr &t_ctr) {
    throw Exception("Not implemented add");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::remove(const idol::Var &t_var) {
    throw Exception("Not implemented remove");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::remove(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented remove");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::remove(const idol::QCtr &t_ctr) {
    throw Exception("Not implemented remove");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update() {

}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::write(const std::string &t_name) {
    throw Exception("Not implemented write");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::hook_before_optimize() {
    Optimizer::hook_before_optimize();

    m_last_master_solution.reset();
    m_incumbent_solution.reset();
    m_iteration_solutions.clear();
    m_solution_index = 0;
    m_n_iterations = 0;
    m_n_master_solves = 0;
    m_n_feasibility_scenarios_added = 0;
    m_n_optimality_scenarios_added = 0;
    m_n_unified_scenarios_added = 0;
    m_n_heuristic_scenarios_added = 0;
    m_last_iteration_was_inner = false;
    m_bound_stalled = false;
    m_estimated_upper_bound = Inf;
    m_estimated_incumbent.reset();
    m_estimate_separation = nullptr;
    m_estimate_certified = false;
    m_n_certifications = 0;
    set_status(Loaded);
    set_reason(NotSpecified);
    set_best_obj(Inf);
    set_best_bound(-Inf);

    for (const auto& var : m_robust_description.uncertainty_set().vars()) {
        if (parent().has(var)) {
            throw Exception("Decision-dependent uncertainty is not supported by column-and-constraint generation.");
        }
    }
    m_formulation = std::make_unique<CCG::Formulation>(parent(),
                                                       m_robust_description,
                                                       m_bilevel_description);

    if (m_formulation->is_wait_and_see_follower()) {
        if (!m_master_optimizer->is<::idol::Bilevel::OptimizerInterface>()) {
            std::cerr << "Warning: the optimizer for the master problem is not a bilevel optimizer. "
                         "However, the overall problem is a robust bilevel problem with wait-and-see follower." << std::endl;
        } else {
            auto& bilevel_interface = m_master_optimizer->as<::idol::Bilevel::OptimizerInterface>();
            bilevel_interface.set_bilevel_description(m_formulation->bilevel_description_master());
        }
    }

    m_formulation->master().use(*m_master_optimizer);
    // Master strategies may adjust the gaps of the master problem from these values (e.g., an inexact master).
    manage_sub_solver_tolerances(m_formulation->master().optimizer());
    m_master_strategy->m_parent = this;
    m_scenario_strategy->m_parent = this;

    m_separation_index = 0;

}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::hook_optimize() {

    for (auto& separation : m_separations) {
        separation->initialize();
    }
    m_master_strategy->initialize();
    m_scenario_strategy->initialize();

    add_initial_scenarios();

    log_banner();

    while (true) {

        solve_master_problem();

        if (is_terminated()) { break; }

        // The estimated gap may close as soon as the lower bound increases.
        certify_if_estimated_gap_closed();

        if (is_terminated()) { break; }

        solve_adversarial_problem();

        // The iteration limit applies to outer iterations; inner iterations only refine known scenarios.
        if (!m_last_iteration_was_inner) {
            if (!is_terminated() && m_n_iterations >= get_param_iteration_limit()) {
                set_reason(IterLimit);
                terminate();
            }
        }

        if (is_terminated()) { break; }

        if (!m_last_iteration_was_inner) {
            ++m_n_iterations;
        }
    }

    if (get_param_logs()) {
        std::cout << "Done in " << m_n_iterations << " iterations and " << time().count() << " seconds." << std::endl;
        std::cout << "Reported status is " << get_status() << " (" << get_reason() << ")." << std::endl;
        std::cout << "Spent " << m_master_timer.cumulative_count() << " solving the master problem and "
                  << m_separation_timer.cumulative_count() << " solving the separation problem." << std::endl;
    }

}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::set_solution_index(unsigned int t_index) {
    if (t_index >= get_n_solutions()) {
        throw Exception("CCG solution index is out of range.");
    }
    m_solution_index = t_index;
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_obj() {
    throw Exception("Not implemented update_obj");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_rhs() {
    throw Exception("Not implemented update_rhs");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_obj_constant() {
    throw Exception("Not implemented update_obj_constant");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_mat_coeff(const idol::Ctr &t_ctr,
                                                                               const idol::Var &t_var) {
    throw Exception("Not implemented update_mat_coeff");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_ctr_type(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented update_ctr_type");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_ctr_rhs(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented update_ctr_rhs");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_var_type(const idol::Var &t_var) {
    throw Exception("Not implemented update_var_type");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_var_lb(const idol::Var &t_var) {
    throw Exception("Not implemented update_var_lb");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_var_ub(const idol::Var &t_var) {
    throw Exception("Not implemented update_var_ub");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::update_var_obj(const idol::Var &t_var) {
    throw Exception("Not implemented update_var_obj");
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::add_initial_scenarios() {

    for (const auto& scenario : m_initial_scenarios) {
        m_scenario_strategy->add_initial_scenario(scenario);
    }

    if (m_initial_scenario_by_minimization) {
        add_initial_scenario_by_min_or_max(*m_initial_scenario_by_minimization, 1.);
    }

    if (m_initial_scenario_by_maximization) {
        add_initial_scenario_by_min_or_max(*m_initial_scenario_by_maximization, -1.);
    }

    m_scenario_strategy->after_initial_scenarios();

}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::add_initial_scenario_by_min_or_max(const OptimizerFactory& t_optimizer, double t_coefficient) {

    Model model = m_robust_description.uncertainty_set().copy();
    model.set_obj_expr(idol_Sum(var, model.vars(), t_coefficient * var));
    model.use(t_optimizer);
    auto& optimizer = model.optimizer();
    this->manage_sub_solver_tolerances(optimizer);
    with_nested_resource_limits(*this, optimizer, [&] { model.optimize(); });

    const auto status = model.get_status();
    if (status != Optimal && status != Feasible) {
        throw Exception("Initial scenario by minimization failed.");
    }

    m_scenario_strategy->add_initial_scenario(save_primal(model));

}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::solve_master_problem() {

    auto& master = m_formulation->master();

    m_master_timer.start();
    m_master_strategy->solve_master_problem();
    m_master_timer.stop();
    ++m_n_master_solves;

    const auto status = master.get_status();
    const auto reason = master.get_reason();

    // The strategy tells which lower bound the master solve provides; without epigraph, none (the master problem
    // ignores the second-stage cost). The lower bound is the best of the valid bounds obtained so far.
    const auto bound = m_master_strategy->process_master_problem();
    const bool has_bound = bound && !m_formulation->should_have_epigraph_and_epigraph_is_not_in_master();

    const bool usable = status == Optimal || (status == Feasible && m_master_strategy->accepts_stopped_master_problem());
    if (!usable) {
        const bool proved_infeasible = status == Infeasible && reason == Proved;
        if (!(proved_infeasible && m_incumbent_solution) && has_bound) {
            set_best_bound(std::max(get_best_bound(), *bound));
        }
        // A stopped or unbounded scenario master does not certify a robust
        // primal point or robust unboundedness. Infeasibility is inherited only
        // when the scenario master itself has a proof.
        if (proved_infeasible && m_incumbent_solution) {
            set_status(Unknown);
            set_reason(Numerical);
        } else {
            set_status(proved_infeasible ? Infeasible : m_incumbent_solution ? Feasible : Unknown);
            set_reason(!proved_infeasible && reason == Proved ? NotSpecified : reason);
        }
        terminate();
        return;
    }

    // Save master solution
    m_last_master_solution = PrimalPoint();
    m_last_master_solution->set_objective_value(master.get_best_obj());
    m_last_master_solution->set_status(status);
    m_last_master_solution->set_reason(reason);
    for (const auto& var : parent().vars()) {
        if (get_bilevel_description().is_upper(var)) {
            m_last_master_solution->set(var, master.get_var_primal(var));
        }
    }
    if (m_formulation->has_second_stage_epigraph()) {
        const auto& epigraph = m_formulation->second_stage_epigraph();
        m_last_master_solution->set(epigraph, master.get_var_primal(epigraph));
    }
    if (m_with_iteration_solution_pool) {
        m_iteration_solutions.push_back(*m_last_master_solution);
    }

    // Update lower bound
    const double previous_bound = get_best_bound();
    if (has_bound) {
        set_best_bound(std::max(get_best_bound(), *bound));
    }
    m_bound_stalled = m_n_master_solves > 1 && get_best_bound() <= previous_bound + get_tol_mip_absolute_gap();

    check_termination_criteria();
}

bool idol::Optimizers::Robust::ColumnAndConstraintGeneration::certify_if_estimated_gap_closed() {

    if (is_terminated() || !m_estimated_incumbent || m_estimate_certified) {
        return false;
    }

    // Nothing to certify if the certified incumbent is already at least as good as the estimate.
    if (m_estimated_upper_bound >= get_best_obj()) {
        return false;
    }

    // Closing the estimated gap only triggers a certification; termination requires the certified bounds.
    const double lower_bound = get_best_bound();
    const bool estimated_gap_closed = absolute_gap(lower_bound, m_estimated_upper_bound) <= get_tol_mip_absolute_gap()
                                      || relative_gap(lower_bound, m_estimated_upper_bound) <= get_tol_mip_relative_gap();
    if (!estimated_gap_closed) {
        return false;
    }

    certify_estimate();
    return true;
}

bool idol::Optimizers::Robust::ColumnAndConstraintGeneration::certify_estimate() {

    if (!m_estimated_incumbent || m_estimate_certified) {
        return false;
    }

    if (get_param_logs()) {
        std::cout << "Certifying the estimated incumbent: estimated UB = " << m_estimated_upper_bound
                  << ", certified UB = " << get_best_obj() << ", LB = " << get_best_bound() << "." << std::endl;
    }

    ++m_n_certifications;
    const auto certification = m_estimate_separation->certify_best_estimate();
    m_estimate_certified = true;

    // A certified upper bound concerns the estimated incumbent, not the last master solution.
    if (certification.upper_bound && *certification.upper_bound < get_best_obj()) {
        set_best_obj(*certification.upper_bound);
        set_status(Feasible);
        m_incumbent_solution = *m_estimated_incumbent;
    }

    // An interrupted certification proves nothing beyond the certified bounds already available.
    const auto reason = certification.reason;
    const bool interrupted = (certification.status != Optimal && certification.status != Feasible)
            || reason == TimeLimit || reason == IterLimit || reason == NodeLimit || reason == MemoryLimit
            || reason == Interrupted || reason == Numerical;
    if (interrupted) {
        set_status(m_incumbent_solution ? Feasible : Unknown);
        set_reason(reason == Proved ? NotSpecified : reason);
        terminate();
        return false;
    }

    // The certified bound replaces the estimate (UB <- Z in the correction); a larger value shows that the estimate
    // was too optimistic, and the algorithm continues with the existing master problem.
    const double estimate = m_estimated_upper_bound;
    const bool too_optimistic = !certification.upper_bound
            || *certification.upper_bound > estimate + std::max(get_tol_mip_absolute_gap(), get_tol_mip_relative_gap() * std::abs(estimate));
    if (certification.upper_bound) {
        m_estimated_upper_bound = *certification.upper_bound;
    }

    if (get_param_logs()) {
        std::cout << "Certified UB = " << get_best_obj() << (too_optimistic ? " (estimate too optimistic)" : "") << "." << std::endl;
    }

    check_termination_criteria();

    return too_optimistic && !is_terminated();
}

std::optional<double> idol::Optimizers::Robust::ColumnAndConstraintGeneration::evaluate_first_stage_objective(const PrimalPoint& t_first_stage) const {

    const auto& objective = parent().get_obj_expr();
    if (objective.has_quadratic()) {
        return std::nullopt;
    }

    double result = objective.affine().constant();
    for (const auto& [var, coefficient] : objective.affine().linear()) {
        if (!get_bilevel_description().is_upper(var)) {
            return std::nullopt;
        }
        result += coefficient * t_first_stage.get(var);
    }

    return result;
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::check_termination_criteria() {
    
    if (is_terminated()) {
        return;
    }

    if (get_best_bound() > get_best_obj() + get_tol_mip_absolute_gap()) {
        if (get_param_logs()) {
            std::cerr << "The current best bound is larger than current best obj. This should should not happen. Terminating..." << std::endl;
        }
        set_status(Unknown);
        set_reason(Numerical);
        terminate();
        return;
    }

    set_status(is_pos_inf(get_best_obj()) ? Unknown : Feasible);

    if (get_remaining_time() == 0) {
        if (get_param_logs()) {
            std::cout << "The time limit has been reached. Terminating..." << std::endl;
        }
        set_reason(TimeLimit);
        terminate();
        return;
    }

    if (m_n_iterations > get_param_iteration_limit()) {
        if (get_param_logs()) {
            std::cout << "The iteration limit has been reached. Terminating..." << std::endl;
        }
        set_reason(IterLimit);
        terminate();
        return;
    }

    if (Algorithm::get_relative_gap() <= get_tol_mip_relative_gap() || Algorithm::get_absolute_gap() <= get_tol_mip_absolute_gap()) {
        if (get_param_logs()) {
            std::cout << "The optimality gap has been closed. Terminating..." << std::endl;
        }
        set_status(Optimal);
        set_reason(Proved);
        terminate();
        return;
    }

    // Objective stops end the solve without claiming optimality; bounds are kept as proved.
    if (!is_pos_inf(get_best_obj()) && get_best_obj() <= get_param_best_obj_stop()) {
        if (get_param_logs()) {
            std::cout << "The best objective stop has been reached. Terminating..." << std::endl;
        }
        set_reason(ObjLimit);
        terminate();
        return;
    }

    if (!is_neg_inf(get_best_bound()) && get_best_bound() >= get_param_best_bound_stop()) {
        if (get_param_logs()) {
            std::cout << "The best bound stop has been reached. Terminating..." << std::endl;
        }
        set_reason(ObjLimit);
        terminate();
        return;
    }

}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::log_banner() {

    if (!get_param_logs()) {
        return;
    }

    center(std::cout, "", 92, '*') << std::endl;
    center(std::cout, " Column-and-constraint Generation ", 92) << std::endl;
    center(std::cout, "", 92, '*') << std::endl;

    std::cout << std::setw(12) << "Time (s)" << "\t"
              << std::setw(5) << "# Iter." << "\t"
              << std::setw(5) << "# Scen." << "\t"
              << std::setw(12) << "LB" << "\t"
              << std::setw(12) << "UB" << "\t"
              << std::setw(12) << "Gap (%)" << "\t"
              << std::setw(12) << "Abs. Gap"
              << std::endl;
    log_iteration_separator();
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::log_iteration() {

    if (!get_param_logs()) {
        return;
    }

    std::cout << std::setw(12) << pretty_double(time().count(), 5) << "s\t"
              << std::setw(5) << m_n_iterations << "\t"
              << std::setw(5) << m_formulation->n_added_scenarios() << "\t"
              << std::setw(12) << pretty_double(get_best_bound(), 5) << "\t"
              << std::setw(12) << pretty_double(get_best_obj(), 5) << "\t"
              << std::setw(12) << pretty_double(get_relative_gap() * 100, 5) << "\t"
              << std::setw(12) << pretty_double(get_absolute_gap(), 5)
              << std::endl;

}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::manage_sub_solver_tolerances(Optimizer& t_sub_solver) const {
    t_sub_solver.set_managed_tolerances(get_tol_mip_relative_gap() / 10.,
                                        get_tol_mip_absolute_gap() / 10.,
                                        get_tol_integer() / 10.,
                                        get_tol_feasibility() / 10.);
}

bool idol::Optimizers::Robust::ColumnAndConstraintGeneration::is_violating_value(double t_value, double t_master_objective) const {
    return t_value >= violation_threshold(t_master_objective);
}

double idol::Optimizers::Robust::ColumnAndConstraintGeneration::violation_threshold(double t_master_objective) const {
    // A value must exceed the master objective by the absolute gap, so that a scenario of the master problem is never
    // found violating, and must not close the gap with the lower bound L, i.e., v - L > delta and
    // (v - L) / |v| > eps, which holds for v >= L / (1 - eps) if L >= 0, and for v >= L / (1 + eps) otherwise.
    const double delta = get_tol_mip_absolute_gap();
    const double above_master = t_master_objective + delta;
    const double lower_bound = get_best_bound();
    if (is_neg_inf(lower_bound)) {
        return above_master;
    }
    const double eps = get_tol_mip_relative_gap();
    const double relative = lower_bound >= 0. ? lower_bound / (1. - eps) : lower_bound / (1. + eps);
    return std::max({ above_master, lower_bound + delta, relative });
}

bool idol::Optimizers::Robust::ColumnAndConstraintGeneration::is_generated_scenario(const Point<Var>& t_scenario) const {
    const double tolerance = get_tol_feasibility();
    for (const auto& scenario : m_formulation->generated_scenarios()) {
        if ((scenario - t_scenario).is_zero(tolerance)) {
            return true;
        }
    }
    return false;
}

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::solve_adversarial_problem() {

    /*
    TODO: should we do smth like this again ?
    if (m_with_feasibility_separation_loop_reset) {
        m_index_feasibility_separation = 0;
    }
    */

    m_last_iteration_was_inner = false;
    const unsigned int n_separations = m_separations.size();
    const bool checks_feasibility = std::any_of(m_separations.begin(), m_separations.end(),
        [](const auto& t_separation) { return t_separation->checks_feasibility(); });
    bool feasibility_certified = !checks_feasibility; // Otherwise complete recourse is assumed.
    SolutionReason incomplete_feasibility_reason = NotSpecified;

    for (unsigned int i = 0 ; i < n_separations ; ++i) {

        auto& separation = *m_separations[i];

        if (separation.requires_feasibility_certificate() && !feasibility_certified) {
            set_status(m_incumbent_solution ? Feasible : Unknown);
            set_reason(incomplete_feasibility_reason);
            terminate();
            return;
        }

        separation.m_scenarios.clear();
        separation.m_submitted_upper_bound.reset();
        separation.m_submitted_estimate.reset();
        separation.m_master_updated = false;
        separation.m_parent = this;
        separation.m_status = Loaded;
        separation.m_reason = NotSpecified;

        m_separation_timer.start();
        separation();
        m_separation_timer.stop();

        if (separation.m_submitted_upper_bound && *separation.m_submitted_upper_bound < get_best_obj()) {
            set_best_obj(*separation.m_submitted_upper_bound);
            set_status(Feasible);
            m_incumbent_solution = *m_last_master_solution;
        }

        // An uncertified estimate never updates the certified incumbent; it defines the estimated incumbent.
        if (separation.m_submitted_estimate && *separation.m_submitted_estimate < m_estimated_upper_bound) {
            m_estimated_upper_bound = *separation.m_submitted_estimate;
            m_estimated_incumbent = *m_last_master_solution;
            m_estimate_separation = &separation;
            m_estimate_certified = false;
        }

        const bool is_last_separation = i == n_separations - 1;
        const auto& scenarios_to_add = separation.scenarios();

        if (separation.checks_feasibility()) {
            feasibility_certified = feasibility_certified ||
                (separation.m_status == Optimal && scenarios_to_add.size() == 0);
            if (!feasibility_certified) {
                incomplete_feasibility_reason = separation.m_reason;
            }
        }

        if (separation.m_status != Feasible && separation.m_status != Optimal) {
            set_status(m_incumbent_solution ? Feasible : Unknown);
            set_reason(separation.m_reason == Proved ? NotSpecified : separation.m_reason);
            terminate();
            return;
        }
        if (is_last_separation && separation.m_status != Optimal && scenarios_to_add.size() == 0
            && !separation.m_submitted_estimate && !separation.m_master_updated) {
            set_status(m_incumbent_solution ? Feasible : Unknown);
            set_reason(separation.m_reason);
            terminate();
            return;
        }

        if (check_termination_criteria() ; is_terminated()) {
            return;
        }

        // A scenario that does not change the master problem is already represented at the master solution (e.g., a
        // pooled scenario whose Benders cut is not violated): it is treated as no scenario, so that the same master
        // problem is never solved again.
        bool master_changed = separation.m_master_updated;
        for (const auto& scenario : scenarios_to_add) {
            // A stalled lower bound is the symptom of a cycle: a scenario already in the master problem would leave
            // it unchanged, and the next iteration would repeat this one. The master problem and the separation then
            // disagree beyond the tolerances.
            if (m_bound_stalled && !master_changed && is_generated_scenario(scenario)) {
                if (m_check_for_repeated_scenarios) {
                    throw Exception("Repeated CCG scenario.");
                }
                if (get_param_logs()) {
                    std::cout << "The lower bound stalled and the separation returned a scenario of the master problem: "
                                 "the master problem and the separation disagree beyond the tolerances. Terminating..." << std::endl;
                }
                set_status(m_incumbent_solution ? Feasible : Unknown);
                set_reason(Numerical);
                terminate();
                return;
            }
            const bool added = m_scenario_strategy->add_scenario(scenario);
            master_changed |= added;
            if (added) {
                if (separation.checks_feasibility() && separation.certifies_optimality()) {
                    ++m_n_unified_scenarios_added;
                } else if (separation.checks_feasibility()) {
                    ++m_n_feasibility_scenarios_added;
                } else if (separation.certifies_optimality()) {
                    ++m_n_optimality_scenarios_added;
                } else {
                    ++m_n_heuristic_scenarios_added;
                }
            }
            if (is_terminated()) {
                return;
            }
        }

        log_iteration();

        if (master_changed) {
            m_last_iteration_was_inner = separation.is_inner();
            m_master_strategy->backtrack(true);
            certify_if_estimated_gap_closed();
            return;
        }

        if (!is_last_separation) {
            continue;
        }

        // Without second-stage costs, a first-stage decision whose robust feasibility is established is worth
        // exactly its first-stage cost, which is a certified upper bound.
        if (feasibility_certified && !m_formulation->has_second_stage_objective()) {
            if (const auto value = evaluate_first_stage_objective(*m_last_master_solution) ; value && *value < get_best_obj()) {
                set_best_obj(*value);
                set_status(Feasible);
                m_incumbent_solution = *m_last_master_solution;
            }
            if (check_termination_criteria() ; is_terminated()) {
                return;
            }
        }

        // No violated scenario was found and the certified bounds do not close the gap. From the cheapest to the most
        // expensive step:
        //  1. if the estimated gap is closed, the estimated incumbent is certified (deferred certification);
        //  2. if the master problem can be solved more accurately (inexact master), it is, with the same scenarios;
        //  3. otherwise, an uncertified estimate, if any, is certified now.
        // A certification that shows the estimate to be too optimistic increases the penalty of the separation, and
        // the algorithm continues with the existing master problem.
        if (certify_if_estimated_gap_closed()) {
            return;
        }

        if (m_master_strategy->backtrack(false)) {
            return;
        }

        if (certify_estimate() || is_terminated()) {
            return;
        }

        // No violated scenario was found, but the certified bounds do not close the gap: the separation is not
        // accurate enough to conclude. No bound is inferred and no scenario is repeated.
        if (get_param_logs()) {
            std::cout << "No violated scenario was found, but the gap is not closed by certified bounds. Terminating..." << std::endl;
        }
        set_status(m_incumbent_solution ? Feasible : Unknown);
        set_reason(NotSpecified);
        terminate();
        return;

    }

    set_status(Unknown);
    set_reason(NotSpecified);
    terminate();

}

/*
unsigned int idol::Optimizers::Robust::ColumnAndConstraintGeneration::solve_feasibility_adversarial_problem() {

    auto [high_point_relaxation, slack_variables] = m_formulation->build_feasibility_separation_problem(*m_last_master_solution);

    // Set bilevel description
    const auto& separation_bilevel_description = m_formulation->bilevel_description_separation();
    m_optimizer_feasibility_separation[m_index_feasibility_separation]->as<Bilevel::OptimizerInterface>().set_bilevel_description(separation_bilevel_description);

    // Set optimizer
    high_point_relaxation.use(*m_optimizer_feasibility_separation[m_index_feasibility_separation]);
    // Solve adversarial problem
    m_separation_timer.start();
    auto& optimizer = high_point_relaxation.optimizer();
    with_nested_resource_limits(*this, optimizer, [&] { high_point_relaxation.optimize(); });
    m_separation_timer.stop();

    // Analyze results
    const auto status = high_point_relaxation.get_status();

    const bool is_last_optimizer = m_index_feasibility_separation == m_optimizer_feasibility_separation.size() - 1;

    if (status != Optimal && status != Feasible) {
        if (!is_last_optimizer) { // If we can, skip this optimizer
            ++m_index_feasibility_separation;
        } else { // otherwise, it's a fail
            set_status(Unknown);
            set_reason(high_point_relaxation.get_reason());
            terminate();
            return 0;
        }
    }

    if (is_last_optimizer && status != Optimal) { // if the last optimizer is not reporting optimal, it's a fail
        set_status(Unknown);
        set_reason(high_point_relaxation.get_reason());
        terminate();
        return 0;
    }

    const double objective_value = -high_point_relaxation.get_best_obj();
    const bool is_feasible = objective_value <= Tolerance::Feasibility;

    log_iteration(true, high_point_relaxation.optimizer().name(), status, high_point_relaxation.get_reason(), is_feasible);

    if (!is_feasible) {
        const auto scenario = save_primal(m_robust_description.uncertainty_set(), high_point_relaxation);
        m_formulation->add_scenario_to_master(scenario, m_with_annotation_for_infeasible_scenario, m_check_for_repeated_scenarios);
        return 1;
    }

    if (status == Feasible) {
        ++m_index_feasibility_separation;
    }

    return 0;
}

unsigned int idol::Optimizers::Robust::ColumnAndConstraintGeneration::solve_optimality_adversarial_problem() {

    const auto& master = m_formulation->master();

    auto high_point_relaxation = m_formulation->build_optimality_separation_problem(*m_last_master_solution);

    // Set bilevel description and optimizer
    const auto& separation_bilevel_description = m_formulation->bilevel_description_separation();
    if (m_formulation->is_adjustable_robust_problem()) {
        m_optimizer_optimality_separation[m_index_optimality_separation]->as<Bilevel::OptimizerInterface>().set_bilevel_description(separation_bilevel_description);
        high_point_relaxation.use(*m_optimizer_optimality_separation[m_index_optimality_separation]);
    } else {
        high_point_relaxation.use(Bilevel::PessimisticAsOptimistic(separation_bilevel_description) + *m_optimizer_optimality_separation[m_index_optimality_separation]);
    }
    // Solve adversarial problem
    m_separation_timer.start();
    auto& optimizer = high_point_relaxation.optimizer();
    with_nested_resource_limits(*this, optimizer, [&] { high_point_relaxation.optimize(); });
    m_separation_timer.stop();

    // Analyze results
    const auto status = high_point_relaxation.get_status();
    const bool is_last_optimizer = m_index_optimality_separation == m_optimizer_optimality_separation.size() - 1;

    if (status != Optimal && status != Feasible) {
        if (!is_last_optimizer) { // If we can, skip this optimizer
            ++m_index_feasibility_separation;
        } else { // otherwise, it's a failure
            std::cerr << "Last optimizer is nor optimal nor feasible (status=" << high_point_relaxation.get_status() << ", reason=" << high_point_relaxation.get_reason() << ")." << std::endl;
            set_status(Unknown);
            set_reason(high_point_relaxation.get_reason());
            terminate();
            return 1;
        }
    }

    if (is_last_optimizer && status != Optimal) { // if the last optimizer is not reporting optimal, it's a fail
        std::cerr << "Last optimizer is not optimal. " << high_point_relaxation.get_reason() << "." << std::endl;
        set_status(Unknown);
        set_reason(high_point_relaxation.get_reason());
        terminate();
        return 1;
    }

    const double LB = get_best_bound();
    const double UB = -high_point_relaxation.get_best_obj();
    const bool add_scenario = m_formulation->should_have_epigraph_and_epigraph_is_not_in_master() || (absolute_gap(LB, UB) >= Tolerance::MIPAbsoluteGap || relative_gap(LB, UB) >= Tolerance::MIPRelativeGap);

    if (status == Optimal) {
        set_best_obj(std::min(get_best_obj(), UB));
    } else if (status == Feasible) {
        ++m_index_optimality_separation;
    }

    log_iteration(false, high_point_relaxation.optimizer().name(), status, high_point_relaxation.get_reason(), add_scenario);

    if (add_scenario) {
        const auto scenario = save_primal(m_robust_description.uncertainty_set(), high_point_relaxation);
        m_formulation->add_scenario_to_master(scenario, true, m_check_for_repeated_scenarios);
        return 1;
    }

    return 0;

}

unsigned int idol::Optimizers::Robust::ColumnAndConstraintGeneration::solve_joint_adversarial_problem() {

    const auto& master = m_formulation->master();

    auto [high_point_relaxation, slack_variables] = m_formulation->build_joint_separation_problem(*m_last_master_solution);

    // Set bilevel description
    const auto& separation_bilevel_description = m_formulation->bilevel_description_separation();
    m_optimizer_joint_separation[m_index_joint_separation]->as<Bilevel::OptimizerInterface>().set_bilevel_description(separation_bilevel_description);

    // Set optimizer
    high_point_relaxation.use(*m_optimizer_joint_separation[m_index_joint_separation]);

    // Solve adversarial problem
    m_separation_timer.start();
    auto& optimizer = high_point_relaxation.optimizer();
    with_nested_resource_limits(*this, optimizer, [&] { high_point_relaxation.optimize(); });
    m_separation_timer.stop();

    // Analyze results
    const auto status = high_point_relaxation.get_status();

    const bool is_last_optimizer = m_index_joint_separation == m_optimizer_joint_separation.size() - 1;

    if (status != Optimal && status != Feasible) {
        if (!is_last_optimizer) { // If we can, skip this optimizer
            ++m_index_joint_separation;
        } else { // otherwise, it's a fail
            set_status(Unknown);
            set_reason(high_point_relaxation.get_reason());
            terminate();
            return 0;
        }
    }

    if (is_last_optimizer && status != Optimal) { // if the last optimizer is not reporting optimal, it's a fail
        set_status(Unknown);
        set_reason(high_point_relaxation.get_reason());
        terminate();
        return 0;
    }

    const auto scenario = save_primal(m_robust_description.uncertainty_set(), high_point_relaxation);

    if (m_formulation->should_have_epigraph_and_epigraph_is_not_in_master()) {
        log_iteration(true, high_point_relaxation.optimizer().name(), status, high_point_relaxation.get_reason(), false);
        m_formulation->add_scenario_to_master(scenario, m_with_annotation_for_infeasible_scenario, m_check_for_repeated_scenarios);
        return 1;
    }

    bool is_feasible = true;
    for (unsigned int i = 0, n = std::max<unsigned int>(slack_variables.size(), 1) ; i < n ; ++i) {
        if (high_point_relaxation.get_var_primal(slack_variables[i]) > Tolerance::Feasibility) {
            is_feasible = false;
            break;
        }
    }

    if (!is_feasible) {
        log_iteration(true, high_point_relaxation.optimizer().name(), status, high_point_relaxation.get_reason(), is_feasible);
        m_formulation->add_scenario_to_master(scenario, m_with_annotation_for_infeasible_scenario, m_check_for_repeated_scenarios);
        return 1;
    }

    log_iteration(false, high_point_relaxation.optimizer().name(), status, high_point_relaxation.get_reason(), is_feasible);

    const double LB = m_formulation->master().get_best_obj();
    const double UB = LB - high_point_relaxation.get_best_obj();
    const bool add_scenario = UB > LB && (absolute_gap(LB, UB) > Tolerance::MIPAbsoluteGap || relative_gap(LB, UB) > Tolerance::MIPRelativeGap);

    if (status == Optimal) {
        set_best_obj(std::min(get_best_obj(), UB));
    }

    if (add_scenario) {
        m_formulation->add_scenario_to_master(scenario, m_with_annotation_for_infeasible_scenario, m_check_for_repeated_scenarios);
        return 1;
    }

    if (status == Feasible) {
        ++m_index_joint_separation;
    }

    return 0;
}
*/

void idol::Optimizers::Robust::ColumnAndConstraintGeneration::log_iteration_separator() {

    if (!get_param_logs()) {
        return;
    }

    center(std::cout, "-", 92, '-') << std::endl;

}
