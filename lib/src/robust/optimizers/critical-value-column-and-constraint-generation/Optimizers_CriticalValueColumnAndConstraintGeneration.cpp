//
// Created by Henri on 17/04/2026.
//
#include "idol/robust/optimizers/critical-value-column-and-constraint-generation/Optimizers_CriticalValueColumnAndConstraintGeneration.h"

#include "idol/general/optimizers/logs.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"

idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::CriticalValueColumnAndConstraintGeneration(const Model& t_model, const idol::Robust::Description& t_description, const OptimizerFactory& t_master_optimizer, const OptimizerFactory& t_deterministic_optimizer, bool t_use_indicator) :
    Algorithm(t_model),
    m_description(t_description),
    m_master_optimizer_factory(t_master_optimizer.clone()),
    m_deterministic_optimizer_factory(t_deterministic_optimizer.clone()),
    m_use_indicator(t_use_indicator) {

}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::hook_optimize() {

    if (!m_formulation) {
        m_formulation = std::make_unique<CVCCG::Formulation>(*this);
        for (const auto& [var, lb, ub] : m_pending_uncertainty_var_bounds) { set_uncertainty_var_bounds(var, lb, ub); }
        m_pending_uncertainty_var_bounds.clear();
    } else {
        m_formulation->load_cut_from_pool();
    }

    if (get_param_logs()) {
        if (m_formulation->uses_indicator()) {
            std::cout << "Using indicator functions." << std::endl;
        }
    }

    log_banner();

    do {

        solve_master_problem();

        analyze_master_problem();

        if (is_terminated()) { break; }

        solve_sub_problems();

        m_n_iterations++;

        log_iteration();

        check_termination_criterion();

        if (is_terminated()) { break; }

    } while (true);

    if (get_param_logs()) {
        if (!m_branching_candidates.empty()) {
            unsigned int n_fractional = 0;
            for (const auto& var : m_branching_candidates) {
                const double val = get_var_primal(var);
                n_fractional += !is_integer(val, get_tol_integer());
            }
            std::cout << "Solution diversity: " << (100.0 * n_fractional / static_cast<double>(m_branching_candidates.size())) << " %." << std::endl;
        }
    }
}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::solve_master_problem() {
    auto& master = m_formulation->master();
    auto& optimizer = master.optimizer();
    with_nested_resource_limits(*this, optimizer, [&] { master.optimize(); });
}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::analyze_master_problem() {

    const auto& master = m_formulation->master();
    const auto status = master.get_status();
    const auto reason = master.get_reason();

    if (status != Optimal) {
        set_status(status);
        set_reason(reason);
        terminate();
        return;
    }

    // Separation may add a cut after this solve and invalidate the master's live results.
    // Keep the last solved point available to callers of this optimizer on early termination.
    m_last_master_primal = save_primal(master);

    const double objective_value = master.get_best_obj();

    if (m_formulation->master_provides_a_valid_bound()) {
        set_best_bound(objective_value);
    }

}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::check_termination_criterion() {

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

}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::solve_sub_problems() {

    const auto& master = m_formulation->master();
    const auto& master_solution = save_primal(master);

    m_formulation->update_sub_problem_rhs(master_solution);

    std::list<PrimalPoint> scenarios;
    bool is_feasible = true;
    for (const auto& uncertainty : m_formulation->uncertainties()) {

        m_formulation->update_sub_problem_objective(master_solution, uncertainty);

        auto& sub_problem = m_formulation->sub_problem();
        auto& optimizer = sub_problem.optimizer();
        with_nested_resource_limits(*this, optimizer, [&] { sub_problem.optimize(); });

        const auto status = sub_problem.get_status();

        if (status == Infeasible) {
            // The uncertainty set at the master solution is empty: every robust constraint holds and the worst case of
            // the objective is -infinity at this feasible decision, so the problem is unbounded.
            set_status(Unbounded);
            set_reason(Proved);
            set_best_bound(-Inf);
            set_best_obj(-Inf);
            terminate();
            return;
        }

        if (status != Optimal) {
            set_status(status);
            set_reason(sub_problem.get_reason());
            terminate();
            return;
        }

        auto scenario = save_primal(sub_problem);

        if (!uncertainty.is_constraint()) {

            const double LB = get_best_bound();
            const double UB = LB - scenario.objective_value();
            if (relative_gap(LB, UB) > get_tol_mip_absolute_gap() && absolute_gap(LB, UB) > get_tol_mip_absolute_gap()) {
                scenarios.emplace_back(std::move(scenario));
            }

            continue;
        }

        if (!m_formulation->master_provides_a_valid_bound() || -scenario.objective_value() > get_tol_feasibility()) {
            scenarios.emplace_back(std::move(scenario));
            is_feasible = false;
            continue;
        }

    }

    if (scenarios.empty()) {
        set_status(Optimal);
        set_reason(Proved);
        set_best_obj(get_best_bound());
        terminate();
        return;
    }

    if (is_feasible && m_formulation->master_provides_a_valid_bound()) {
        assert(scenarios.size() == 1);
        set_best_obj(std::min(get_best_obj(), master_solution.get(m_formulation->epigraph_variable()) - scenarios.front().objective_value()));
    }

    if (scenarios.size() != 1) {
        throw Exception("Not implemented. The current implementation only allows for a single uncertain constraint");
    }

    for (auto&& scenario : scenarios) {
        const auto it = m_formulation->add_scenario_to_pool(std::move(scenario), PrimalPoint(master_solution));
        m_formulation->add_scenario_to_master(it);
    }

}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::log_banner() {

    if (!get_param_logs()) {
        return;
    }

    center(std::cout, "", 100, '*') << std::endl;
    center(std::cout, " Critical-Value Column-and-constraint Generation ", 100) << std::endl;
    center(std::cout, "", 100, '*') << std::endl;

    std::cout << std::setw(12) << "Time (s)" << "\t"
              << std::setw(5) << "# Iter." << "\t"
              << std::setw(5) << "# Scen." << "\t"
              << std::setw(5) << "# CV" << "\t"
              << std::setw(12) << "LB" << "\t"
              << std::setw(12) << "UB" << "\t"
              << std::setw(12) << "Gap (%)" << "\t"
              << std::setw(12) << "Abs. Gap"
              << std::endl;
    log_iteration_separator();
}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::log_iteration_separator() {

    if (!get_param_logs()) {
        return;
    }

    center(std::cout, "-", 100, '-') << std::endl;

}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::log_iteration() {

    if (!get_param_logs()) {
        return;
    }

    std::cout << std::setw(12) << pretty_double(time().count(), 5) << "s\t"
              << std::setw(5) << m_n_iterations << "\t"
              << std::setw(5) << m_formulation->n_scenarios_in_pool() << "\t"
              << std::setw(5) << m_formulation->n_critical_values() << "\t"
              << std::setw(12) << pretty_double(get_best_bound(), 5) << "\t"
              << std::setw(12) << pretty_double(get_best_obj(), 5) << "\t"
              << std::setw(12) << pretty_double(get_relative_gap() * 100, 5) << "\t"
              << std::setw(12) << pretty_double(get_absolute_gap(), 5)
              << std::endl;

}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::write(const std::string& t_name) {
    if (!m_formulation) {
        m_formulation = std::make_unique<CVCCG::Formulation>(*this);
    }
    m_formulation->master().write(t_name);
}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::hook_before_optimize() {
    Algorithm::hook_before_optimize();

    m_last_master_primal.reset();
    m_n_iterations = 0;
    m_is_diving = false;
    set_best_obj(Inf);
    set_best_bound(-Inf);

}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::set_solution_index(unsigned t_index) {
    if (t_index == 0) {
        return;
    }
    throw Exception("Solution index out of bounds.");
}

double idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::get_var_primal(const Var& t_var) const {
    if (!m_formulation) {
        throw Exception("No formulation is available.");
    }
    if (parent().has(t_var)) {
        if (!m_last_master_primal) {
            throw Exception("No master solution is available.");
        }
        return m_last_master_primal->get(t_var);
    }
    return m_formulation->get_scenario_var_primal(t_var);
}

double idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::get_var_reduced_cost(const Var& t_var) const {
    throw Exception("Not implemented get_var_reduced_cost");
}

double idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::get_var_ray(const Var& t_var) const {
    throw Exception("Not implemented get_var_ray");
}

double idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::get_ctr_dual(const Ctr& t_ctr) const {
    throw Exception("Not implemented get_ctr_dual");
}

double idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::get_ctr_farkas(const Ctr& t_ctr) const {
    throw Exception("Not implemented get_ctr_farkas");
}

unsigned idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::get_n_solutions() const {
    if (const auto status = get_status() ; status == Feasible || status == Optimal) {
        return 1;
    }
    return 0;
}

unsigned idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::get_solution_index() const {
    return 0;
}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::set_unc_var_lb(const Var& t_var, double t_lb) {
    m_formulation->set_unc_var_lb(t_var, t_lb);
}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::set_unc_var_ub(const Var& t_var, double t_ub) {
    m_formulation->set_unc_var_ub(t_var, t_ub);
}

void idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::set_uncertainty_var_bounds(const Var& t_var, double t_lb, double t_ub) {
    if (!m_formulation) {
        m_pending_uncertainty_var_bounds.emplace_back(t_var, t_lb, t_ub);
        return;
    }
    // The cuts are removed; the next optimization reloads the generated scenarios that satisfy the bounds.
    m_formulation->set_unc_var_lb(t_var, t_lb);
    m_formulation->set_unc_var_ub(t_var, t_ub);
}

std::vector<idol::Optimizers::Robust::CutGenerationInterface::ActiveCut>
idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration::active_cuts() const {

    if (!m_formulation) {
        throw Exception("Not available.");
    }

    const auto& master = m_formulation->master();

    // Duals exist only for a continuous master problem solved to optimality.
    bool has_duals = master.get_status() == Optimal;
    for (const auto& var : master.vars()) {
        if (master.get_var_type(var) != Continuous) {
            has_duals = false;
            break;
        }
    }

    std::vector<ActiveCut> result;
    for (const auto& uncertainty : m_formulation->uncertainties()) {
        for (const auto& cut : uncertainty.currently_present_cuts()) {
            std::optional<double> dual;
            if (has_duals) {
                dual = master.get_ctr_dual(cut.cut);
            }
            result.push_back({ cut.scenario->scenario, dual });
        }
    }

    return result;
}
