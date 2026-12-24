//
// Created by henri on 31.10.23.
//
#include "idol/mixed-integer/optimizers/dantzig-wolfe/ColumnGeneration.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include <algorithm>

idol::PrimalPoint idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::compute_mixed_integer_pricing_ray(
        const Model& t_pricing_problem, const OptimizerFactory& t_ray_optimizer) {

    if (t_pricing_problem.get_obj_expr().has_quadratic() ||
        t_pricing_problem.qctrs().size() != 0 || t_pricing_problem.sosctrs().size() != 0) {
        throw Exception("Explicit recession pricing requires a linear mixed-integer sub-problem.");
    }
    const auto directional_cost = t_pricing_problem.get_obj_expr().affine().linear();
    Model recession = t_pricing_problem.copy();
    recession.set_obj_expr(0.);

    for (const auto& var : t_pricing_problem.vars()) {
        if (t_pricing_problem.get_var_type(var) != Continuous) {
            recession.set_var_type(var, Integer);
        }
        recession.set_var_ub(var, Inf);
        recession.set_var_lb(var, -Inf);

        const bool finite_lb = !is_neg_inf(t_pricing_problem.get_var_lb(var));
        const bool finite_ub = !is_pos_inf(t_pricing_problem.get_var_ub(var));
        if (finite_lb) { recession.set_var_lb(var, 0.); }
        if (finite_ub) { recession.set_var_ub(var, 0.); }
    }
    for (const auto& ctr : t_pricing_problem.ctrs()) {
        recession.set_ctr_rhs(ctr, 0.);
    }
    recession.add_ctr(directional_cost <= -1.);
    recession.use(t_ray_optimizer);
    with_nested_resource_limits(m_parent, recession.optimizer(), [&] { recession.optimize(); });

    if (recession.get_status() != Optimal && recession.get_status() != Feasible) {
        throw NumericalException("Explicit recession pricing found no feasible improving direction (status " +
                                 std::to_string(static_cast<int>(recession.get_status())) + ", reason " +
                                 std::to_string(static_cast<int>(recession.get_reason())) + ").");
    }

    auto ray = save_primal(recession);
    // The auxiliary factory may solve a continuous relaxation; this check is
    // only for constructed directions, not native solver-returned MIP rays.
    for (const auto& var : t_pricing_problem.vars()) {
        if (t_pricing_problem.get_var_type(var) != Continuous &&
            !is_integer(ray.get(var), m_parent.get_tol_integer())) {
            throw Exception("Explicit recession pricing requires an optimizer that preserves integer direction variables.");
        }
    }
    ray.set_status(Unbounded);
    ray.set_reason(Proved);
    ray.set_objective_value(-Inf);
    return ray;
}

idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::ColumnGeneration(DantzigWolfeDecomposition &t_parent,
                                                                                bool t_use_farkas_for_infeasibility,
                                                                                double t_best_bound_stop)
        : m_parent(t_parent),
          m_use_farkas_for_infeasibility(t_use_farkas_for_infeasibility),
          m_best_bound_stop(t_best_bound_stop)
{

}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::execute() {

    m_status = Loaded;
    m_reason = NotSpecified;
    m_master_dual_solution.reset();
    m_master_primal_solution.reset();
    m_master_primal_ray.reset();
    m_pricing_dual_solution.reset();
    m_iteration_count = 0;
    m_n_generated_columns = 0;
    m_solve_dual_master = true;
    m_best_bound = -Inf;
    m_best_obj = +Inf;
    m_is_terminated = false;
    m_current_iteration_is_using_farkas = false;
    m_force_raw_pricing = false;
    m_numerical_policy = Default;
    m_n_iterations_without_generating_column = 0;
    m_iterations_since_bound_refresh = 0;
    initialize_sub_problem_phases();
    m_parent.m_stabilization->initialize();

    if (m_use_farkas_for_infeasibility) {
        m_parent.m_formulation.master().optimizer().set_param_infeasible_or_unbounded_info(true);
    }

    log_init();

    try {

        while (true) {

            const bool solved_master = m_solve_dual_master;
            if (solved_master) { solve_dual_master(); }

            log_master();

            ++m_iteration_count;
            ++m_parent.m_n_total_cg_iterations;
            if (m_parent.m_is_root_node) { ++m_parent.m_n_root_cg_iterations; }

            if (check_stopping_criterion()) { break; }

            if (solved_master && m_master_dual_solution) {
                m_parent.receive_shared_generators();
                unsigned int activated = 0;
                auto& formulation = m_parent.m_formulation;
                for (unsigned int i = 0; i < formulation.n_sub_problems(); ++i) {
                    activated += formulation.activate_improving_columns(
                        i, *m_master_dual_solution, m_current_iteration_is_using_farkas,
                        m_parent.m_sub_problem_specifications[i].max_column_per_pricing(),
                        m_current_iteration_is_using_farkas ? m_parent.get_tol_feasibility() : m_parent.get_tol_optimality());
                }
                if (activated > 0) {
                    m_n_iterations_without_generating_column = 0;
                    m_solve_dual_master = true;
                    continue;
                }
            }

            update_sub_problems();

            solve_sub_problems_in_parallel();

            analyze_sub_problems();

            log_sub_problems();

            if (check_numerical_stability()) { continue; }

            if (check_stopping_criterion()) { break; }

            m_solve_dual_master = pool_clean_up();

            const bool generated_columns = enrich_master();
            if (generated_columns) {
                m_parent.m_stabilization->reset_mispricing();
                update_adaptive_stabilization();
            }
            m_solve_dual_master |= generated_columns;
            m_solve_dual_master &= !m_is_terminated;

        }

    } catch (const NumericalException& e) {
        std::cerr << "Column generation numerical failure: " << e.what() << std::endl;
        // A recoverable solver numerical error (e.g., CPLEX Error 1256 singular
        // basis, 1265 dual-unbounded ray) occurred during the master or pricing
        // solve. The node has no valid proof bound, so B&B must not branch or
        // prune it as if pricing had completed. Semantic exceptions
        // (unsupported configuration, invalid user input) still propagate.
        m_status = Unknown;
        m_reason = Numerical;
        m_is_terminated = true;
    }

    if (m_status == Feasible || m_status == Optimal) {
        m_master_primal_solution = save_primal(m_parent.m_formulation.master());
    }

    log_master();

    log_end();

}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::update_adaptive_stabilization() {

    if (!m_stabilization_was_called || m_current_iteration_is_using_farkas || m_is_terminated ||
        !m_parent.m_stabilization->uses_pricing_subgradient()) {
        return;
    }

    auto& formulation = m_parent.m_formulation;
    const auto& master = formulation.master();
    const auto& original = m_parent.parent();
    const auto& pricing_dual = *m_pricing_dual_solution;
    const double tolerance = m_parent.get_tol_optimality();

    unsigned int n_direct_vars = 0;
    for (const auto& var : original.vars()) {
        n_direct_vars += master.has(var);
    }
    if (master.vars().size() != n_direct_vars + formulation.get_n_present_generators()) {
        return;
    }

    for (unsigned int i = 0; i < formulation.n_sub_problems(); ++i) {
        const auto& specification = m_parent.m_sub_problem_specifications[i];
        if (specification.lower_multiplicity() != 1. || specification.upper_multiplicity() != 1. ||
            formulation.sub_problem(i).get_status() != Optimal) {
            return;
        }
    }

    DualPoint subgradient;
    for (const auto& ctr : master.ctrs()) {
        const double rhs = master.get_ctr_rhs(ctr);
        if (is_inf(rhs)) { return; }
        subgradient.set(ctr, rhs);
    }

    for (const auto& var : original.vars()) {
        if (!master.has(var)) {
            continue;
        }

        double reduced_cost = master.get_var_obj(var);
        for (const auto& [ctr, coefficient] : master.get_var_column(var)) {
            reduced_cost -= pricing_dual.get(ctr) * coefficient;
        }

        const double lb = master.get_var_lb(var);
        const double ub = master.get_var_ub(var);
        double value = 0.;
        if (reduced_cost > tolerance) {
            if (is_neg_inf(lb)) { return; }
            value = lb;
        } else if (reduced_cost < -tolerance) {
            if (is_pos_inf(ub)) { return; }
            value = ub;
        } else if (lb > 0.) {
            value = lb;
        } else if (ub < 0.) {
            value = ub;
        }

        for (const auto& [ctr, coefficient] : master.get_var_column(var)) {
            subgradient.set(ctr, subgradient.get(ctr) - coefficient * value);
        }
    }

    for (unsigned int i = 0; i < formulation.n_sub_problems(); ++i) {
        auto& sub_problem = formulation.sub_problem(i);
        sub_problem.set_solution_index(0);
        const auto generator = save_primal(sub_problem);
        const auto column = formulation.generation_pattern(i).generate_linear(generator);
        for (const auto& [ctr, coefficient] : column) {
            subgradient.set(ctr, subgradient.get(ctr) - coefficient);
        }
    }

    m_parent.m_stabilization->observe_pricing_subgradient(subgradient);
}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::solve_dual_master() {

    auto& master = m_parent.m_formulation.master();

    auto& optimizer = master.optimizer();
    with_nested_resource_limits(m_parent, optimizer, [&] { master.optimize(); });

    // Always re-solve with infeasibility info when the master is Unbounded so that
    // the primal ray is available regardless of m_use_farkas_for_infeasibility.
    // For InfOrUnbnd, only re-solve when not using Farkas pricing (existing behaviour).
    if (master.get_status() == Unbounded ||
        (!m_use_farkas_for_infeasibility && master.get_status() == InfOrUnbnd)) {
        const bool infeasible_info = optimizer.get_param_infeasible_or_unbounded_info();
        optimizer.set_param_infeasible_or_unbounded_info(true);
        with_nested_resource_limits(m_parent, optimizer, [&] { master.optimize(); });
        optimizer.set_param_infeasible_or_unbounded_info(infeasible_info);
    }

    const bool save_dual_solution = m_iteration_count < parent().get_param_iteration_limit();

    const auto status = master.get_status();

    m_current_iteration_is_using_farkas = false;

    if (status == Optimal) {

        m_status = Feasible;

        const double iter_upper_bound = master.get_best_obj();

        m_best_obj = std::min(m_best_obj, iter_upper_bound);

        if (save_dual_solution) {
            m_master_dual_solution = save_dual(master);
        }

        return;
    }

    if (status == Feasible) {
        m_status = Feasible;
        m_reason = master.get_reason();
        m_best_obj = std::min(m_best_obj, master.get_best_obj());
        m_master_dual_solution.reset();
        m_is_terminated = true;
        return;
    }

    m_status = status;
    m_reason = master.get_reason();

    if (m_status == Unbounded) {
        try {
            m_master_primal_ray = save_ray(master);
        } catch (const Exception&) {
            // CPXgetray failed even after the info re-solve (e.g., the internal
            // LP re-solve shifted the status). Terminate this node cleanly.
            m_status = Unknown;
            m_reason = Numerical;
            m_is_terminated = true;
        }
    }

    if (m_status == Infeasible && m_use_farkas_for_infeasibility) {

        m_current_iteration_is_using_farkas = true;

        if (save_dual_solution) {
            m_master_dual_solution = save_farkas(master);
        }

        return;
    }

    m_master_dual_solution.reset();

    m_is_terminated = true;

}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::update_sub_problems() {

    auto& formulation = m_parent.m_formulation;
    assert(m_master_dual_solution.has_value());
    m_current_pricing_uses_raw_dual = m_current_iteration_is_using_farkas || m_numerical_policy >= NoDualSmoothing || m_force_raw_pricing;
    m_stabilization_was_called = !m_current_pricing_uses_raw_dual;
    if (m_current_pricing_uses_raw_dual) {
        m_pricing_dual_solution = m_master_dual_solution.value();
    } else {
        m_pricing_dual_solution = m_parent.m_stabilization->compute_smoothed_dual_solution(m_master_dual_solution.value());
        // If the stabilisation returned the master dual unchanged (NoStabilization,
        // or Wentges/Neame on their first call), pricing yields a valid Lagrangian
        // bound and should be treated as raw-dual for bound-computation purposes.
        if (m_parent.m_stabilization->last_result_equals_master_dual()) {
            m_current_pricing_uses_raw_dual = true;
        }
    }
    m_force_raw_pricing = false;

    for (unsigned int i = 0, n = formulation.n_sub_problems() ; i < n ; ++i) {
        formulation.update_sub_problem_objective(i, m_pricing_dual_solution.value(), m_current_iteration_is_using_farkas);
    }

}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::solve_sub_problems_in_parallel() {

    const unsigned int n_threads = std::min(m_parent.get_param_thread_limit(), m_parent.m_max_parallel_pricing);
    const unsigned int threads_per_sub_problem = std::max(1u, m_parent.get_param_thread_limit() / std::max(1u, n_threads));

    #pragma omp parallel for num_threads(n_threads) default(none) shared(threads_per_sub_problem)
    for (auto& sub_problem : m_parent.m_formulation.sub_problems()) {
        auto& optimizer = sub_problem.optimizer();
        with_nested_resource_limits(m_parent, optimizer, threads_per_sub_problem, [&] { sub_problem.optimize(); });
        if (sub_problem.get_status() == Unbounded || sub_problem.get_status() == InfOrUnbnd) {
            const bool infeasible_info = optimizer.get_param_infeasible_or_unbounded_info();
            optimizer.set_param_infeasible_or_unbounded_info(true);
            with_nested_resource_limits(m_parent, optimizer, threads_per_sub_problem, [&] { sub_problem.optimize(); });
            optimizer.set_param_infeasible_or_unbounded_info(infeasible_info);
        }
    }

}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::analyze_sub_problems() {

    bool all_sub_problems_have_valid_bounds = m_current_pricing_uses_raw_dual;
    double sum_reduced_costs = 0.;

    auto& formulation = m_parent.m_formulation;

    for (unsigned int i = 0, n = formulation.n_sub_problems() ; i < n ; ++i) {

        const auto& model = formulation.sub_problem(i);
        const auto status = model.get_status();
        const auto reason = model.get_reason();

        if (status == Optimal || status == Feasible) {
            const double upper_multiplicity = m_parent.m_sub_problem_specifications[i].upper_multiplicity();
            const double pricing_bound = status == Optimal ? model.get_best_obj() : model.get_best_bound();
            if (pricing_bound > model.get_best_obj() + m_parent.get_tol_optimality()) {
                all_sub_problems_have_valid_bounds = false;
                continue;
            }
            if (pricing_bound < 0.) {
                if (is_pos_inf(upper_multiplicity)) {
                    sum_reduced_costs = -Inf;
                } else {
                    sum_reduced_costs += upper_multiplicity * pricing_bound;
                }
            }
            continue;
        }

        all_sub_problems_have_valid_bounds = false;

        if (status == Unbounded) {
            continue;
        }

        m_status = status;
        m_reason = reason;
        m_is_terminated = true;
        return;

    }

    if (all_sub_problems_have_valid_bounds && !m_current_iteration_is_using_farkas) {

        assert(m_master_dual_solution.has_value());
        const double iter_lower_bound = m_master_dual_solution->objective_value() + sum_reduced_costs;

        if (m_best_bound <= iter_lower_bound) {

            m_parent.m_stabilization->update_stability_center(m_master_dual_solution.value());
            m_best_bound = std::min(m_best_obj, iter_lower_bound);

        }

        m_iterations_since_bound_refresh = 0;

    } else if (!m_current_iteration_is_using_farkas) {

        // Pricing used smoothed duals that genuinely differ from the master dual,
        // so the Lagrangian bound could not be computed this iteration. If this
        // persists, force a raw-dual pricing pass on the next iteration to refresh
        // the bound and prevent indefinite stalling under dual price smoothing.
        if (++m_iterations_since_bound_refresh >= m_bound_refresh_period) {
            m_force_raw_pricing = true;
        }

    }

}

bool idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::check_stopping_criterion() {

    if (m_is_terminated) {
        return true;
    }

    if (gap_is_closed()) {
        m_status = Optimal;
        m_reason = Proved;
        return true;
    }

    if (m_parent.get_remaining_time() <= 0) {
        m_reason = TimeLimit;
        return true;
    }

    if (m_iteration_count >= m_parent.get_param_iteration_limit()) {
        m_reason = IterLimit;
        return true;
    }

    if (m_parent.m_is_root_node &&
        m_iteration_count >= m_parent.m_max_root_cg_iterations) {
        m_reason = IterLimit;
        return true;
    }

    if (m_best_bound > m_best_bound_stop) {
        m_reason = ObjLimit;
        return true;
    }

    return false;
}

bool idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::gap_is_closed() const {
    return relative_gap(m_best_bound, m_best_obj) < m_parent.get_tol_mip_relative_gap()
           || absolute_gap(m_best_bound, m_best_obj) < m_parent.get_tol_mip_absolute_gap();
}

bool idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::enrich_master() {

    auto& formulation = m_parent.m_formulation;
    const double tol_feasibility = m_parent.get_tol_feasibility();
    const double tol_red_cost = m_parent.get_tol_optimality();
    const double ray_tolerance = m_current_iteration_is_using_farkas ? tol_feasibility : tol_red_cost;

    bool at_least_one_column_have_been_generated = false;

    for (unsigned int i = 0, n = formulation.n_sub_problems() ; i < n ; ++i) {

        auto& model = formulation.sub_problem(i);

        if (model.get_status() == Unbounded) {

            // Ensure the sub-problem optimizer has populated the primal ray.
            // Mirrors the master re-solve pattern in solve_dual_master.
            auto& sub_optimizer = model.optimizer();
            if (!sub_optimizer.get_param_infeasible_or_unbounded_info()) {
                sub_optimizer.set_param_infeasible_or_unbounded_info(true);
                with_nested_resource_limits(m_parent, sub_optimizer, [&] { model.optimize(); });
                sub_optimizer.set_param_infeasible_or_unbounded_info(false);
            }

            if (model.get_status() != Unbounded) {
                // Status shifted during the info re-solve; treat as terminated.
                m_status = model.get_status();
                m_reason = model.get_reason();
                m_is_terminated = true;
                continue;
            }

            const auto save_pricing_ray = [&]() {
                try {
                    return save_ray(model);
                } catch (const Exception& e) {
                    const bool is_mixed_integer = std::any_of(model.vars().begin(), model.vars().end(),
                            [&](const auto& var) { return model.get_var_type(var) != Continuous; });
                    if (is_mixed_integer) {
                        const auto* ray_optimizer = m_parent.m_sub_problem_specifications[i].ray_optimizer();
                        if (!ray_optimizer) {
                            if (!model.has_optimizer_factory()) {
                                throw Exception("Explicit recession pricing requires a ray or pricing optimizer factory.");
                            }
                            ray_optimizer = &model.optimizer_factory();
                        }
                        return compute_mixed_integer_pricing_ray(model, *ray_optimizer);
                    }
                    throw NumericalException("Unbounded pricing has no usable ray for sub-problem " +
                                             std::to_string(i) + ": " + e.what());
                }
            };
            auto ray = save_pricing_ray();
            if (!formulation.is_recession_direction(ray, i)) {
                // Neither a native nor a constructed direction can enter the
                // master without satisfying the homogeneous sub-problem.
                throw NumericalException("Pricing produced an invalid recession direction for sub-problem " + std::to_string(i) + ".");
            }

            if (m_parent.m_sub_problem_specifications[i].lower_multiplicity() <= tol_feasibility) {
                throw Exception("Ray generation for an optional block with zero point multiplicity is not currently supported.");
            }

            assert(m_master_dual_solution.has_value());
            double reduced_cost = formulation.compute_ray_reduced_cost(i,
                                                                        m_master_dual_solution.value(),
                                                                        ray,
                                                                        m_current_iteration_is_using_farkas);

            if (!m_current_pricing_uses_raw_dual && reduced_cost >= -ray_tolerance) {
                m_force_raw_pricing = true;
                formulation.update_sub_problem_objective(i,
                                                         m_master_dual_solution.value(),
                                                         m_current_iteration_is_using_farkas);
                auto& optimizer = model.optimizer();
                with_nested_resource_limits(m_parent, optimizer, [&] { model.optimize(); });
                if (model.get_status() == Unbounded || model.get_status() == InfOrUnbnd) {
                    const bool infeasible_info = optimizer.get_param_infeasible_or_unbounded_info();
                    optimizer.set_param_infeasible_or_unbounded_info(true);
                    with_nested_resource_limits(m_parent, optimizer, [&] { model.optimize(); });
                    optimizer.set_param_infeasible_or_unbounded_info(infeasible_info);
                }

                if (model.get_status() == Unbounded) {
                    ray = save_pricing_ray();
                    if (!formulation.is_recession_direction(ray, i)) {
                        throw NumericalException("Pricing produced an invalid recession direction during raw-dual repricing for sub-problem " + std::to_string(i) + ".");
                    }
                    reduced_cost = formulation.compute_ray_reduced_cost(i,
                                                                         m_master_dual_solution.value(),
                                                                         ray,
                                                                         m_current_iteration_is_using_farkas);
                }
            }

            if (model.get_status() == Unbounded) {
                if (reduced_cost >= -ray_tolerance) {
                    // This direction cannot certify improving raw pricing.
                    throw NumericalException("Raw-dual pricing is unbounded but its returned ray has directional reduced cost " + std::to_string(reduced_cost) + " for sub-problem " + std::to_string(i) + ".");
                }
                const auto n_active_before = formulation.present_generators(i).size();
                const auto n_stored_before = formulation.column_pool(i).size();
                formulation.generate_ray(i, std::move(ray));
                if (formulation.present_generators(i).size() == n_active_before) {
                    throw NumericalException("Raw-dual pricing returned an improving ray already active in the master for sub-problem " + std::to_string(i) + ".");
                }
                at_least_one_column_have_been_generated = true;
                if (formulation.column_pool(i).size() != n_stored_before) {
                    ++m_n_generated_columns;
                    m_parent.publish_last_generator(i);
                }
                continue;
            }

            if (const auto status = model.get_status(); status != Optimal && status != Feasible) {
                m_status = status;
                m_reason = model.get_reason();
                m_is_terminated = true;
                continue;
            }
        }

        if (m_current_iteration_is_using_farkas) {

            if (model.get_best_obj() < -tol_feasibility) {

                auto generator = save_primal(model);
                const auto n_active_before = formulation.present_generators(i).size();
                const auto n_stored_before = formulation.column_pool(i).size();
                formulation.generate_column(i, std::move(generator));
                if (formulation.present_generators(i).size() == n_active_before) {
                    // An active nonnegative master column cannot improve a valid
                    // Farkas certificate. Rebuild before trusting this certificate.
                    if (m_numerical_policy != Failure) {
                        next_numerical_policy();
                        return false;
                    }
                    throw NumericalException("Farkas pricing returned an improving point already active in the master for sub-problem " +
                                             std::to_string(i) + " (pricing value " +
                                             std::to_string(model.get_best_obj()) + ").");
                }
                at_least_one_column_have_been_generated = true;
                if (formulation.column_pool(i).size() != n_stored_before) {
                    ++m_n_generated_columns;
                    m_parent.publish_last_generator(i);
                }
                continue;

            }
            continue;
        }

        const auto n_solutions = model.get_n_solutions();

        for (unsigned int k = 0 ; k < n_solutions && k < m_parent.m_sub_problem_specifications[i].max_column_per_pricing() ; ++k) {

            model.set_solution_index(k);

            auto generator =  save_primal(model);

            assert(m_master_dual_solution.has_value());
            const double reduced_cost = formulation.compute_reduced_cost(i, m_master_dual_solution.value(), generator);

            if (reduced_cost < -tol_red_cost) {
                const auto n_active_before = formulation.present_generators(i).size();
                const auto n_stored_before = formulation.column_pool(i).size();
                formulation.generate_column(i, std::move(generator));
                if (formulation.present_generators(i).size() == n_active_before) {
                    throw NumericalException("Raw-dual pricing returned an improving point already active in the master for sub-problem " + std::to_string(i) + ".");
                }
                at_least_one_column_have_been_generated = true;
                if (formulation.column_pool(i).size() != n_stored_before) {
                    ++m_n_generated_columns;
                    m_parent.publish_last_generator(i);
                }
            }

        }

    }

    if (m_current_iteration_is_using_farkas && !at_least_one_column_have_been_generated) {
        m_status = Infeasible;
        m_reason = Proved;
        m_is_terminated = true;
        return false;
    }

    if (!m_current_iteration_is_using_farkas &&
        !m_current_pricing_uses_raw_dual &&
        !at_least_one_column_have_been_generated) {
        bool exact_pricing = true;
        for (const auto& sub_problem : formulation.sub_problems()) {
            exact_pricing &= sub_problem.get_status() == Optimal;
        }
        if (!exact_pricing || !m_parent.m_stabilization->advance_after_mispricing()) {
            m_force_raw_pricing = true;
        }
        return false;
    }

    if (at_least_one_column_have_been_generated) {
        m_n_iterations_without_generating_column = 0;
    } else {
        m_n_iterations_without_generating_column++;
    }
    return at_least_one_column_have_been_generated;
}

bool idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::check_numerical_stability() {

    auto& formulation = m_parent.m_formulation;
    const auto n_sub_problems = formulation.n_sub_problems();

    if (m_best_bound > m_best_obj + 1e-4) {
        m_status = Unknown;
        m_reason = Numerical;
        m_is_terminated = true;
        return false;
    }

    // Check max iteration without generating column
    if (m_n_iterations_without_generating_column >= m_max_n_iterations_without_generating_column) {
        next_numerical_policy();
        return true;
    }

    // Check for cg being stuck
    bool is_stuck = false;
    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
        const Point<Var>* last_generator = nullptr;
        unsigned int n_times_the_same = 0;
        for (const auto& [var, generator] : formulation.present_generators(i)) {
            if (last_generator) {
                if (equals(generator.objective_value(), last_generator->objective_value(), m_parent.get_tol_optimality())) {
                    if (((const SparseVector<Var, double>&) *last_generator - (const SparseVector<Var, double>&) generator).is_zero(m_parent.get_tol_feasibility())) {
                        ++n_times_the_same;
                    }
                } else {
                    n_times_the_same = 0;
                }
            }
            last_generator = &generator;
        }
        if (n_times_the_same > 10) {
            is_stuck = true;
            break;
        }
    }

    if (is_stuck) {
        next_numerical_policy();
        return true;
    }

    return false;
}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::initialize_sub_problem_phases() {

    // TODO handle phase restart here

    auto& formulation = m_parent.m_formulation;
    unsigned int n_sub_problems = formulation.n_sub_problems();

    m_sub_problems_phases.clear();
    m_sub_problems_phases.reserve(n_sub_problems);
    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
        const auto phase = m_parent.m_sub_problem_specifications[i].phases().begin();
        if (formulation.sub_problem(i).has_optimizer()) { continue; }
        formulation.sub_problem(i).use(**phase);
        m_sub_problems_phases.emplace_back(phase);
    }

}

bool idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::pool_clean_up() {

    auto& formulation = m_parent.m_formulation;
    const auto n_sub_problems = formulation.n_sub_problems();
    const auto n_master_vars = formulation.master().vars().size();

    std::optional<PrimalPoint> primal_solution;
    const auto& get_master_primal = [&]() {
        if (primal_solution) {
            return *primal_solution;
        }
        const auto& master = formulation.master();
        if (const auto status = master.get_status() ; status == Optimal || status == Feasible) {
            primal_solution = save_primal(master);
        } else {
            primal_solution = PrimalPoint();
        }
        return *primal_solution;
    };

    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
        const auto& sub_problem_specifications = m_parent.m_sub_problem_specifications[i];
        const auto n_active_columns = formulation.present_generators(i).size();
        const unsigned int threshold = sub_problem_specifications.column_pool_clean_up_threshold();
        if (n_active_columns >= threshold) {
            const double ratio = sub_problem_specifications.column_pool_clean_up_ratio();
            formulation.clean_up(i, ratio, get_master_primal(), true);
        }
    }

    return formulation.master().vars().size() != n_master_vars;
}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::next_numerical_policy() {

    if (m_numerical_policy == Failure) {
        return;
    }

    m_numerical_policy = static_cast<NumericalPolicy>(m_numerical_policy + 1);
    m_n_iterations_without_generating_column = 0;
    m_solve_dual_master = true;

    std::cerr << "Warning: Column generation seems to face numerical instability. \n"
                 "Switching to numerical policy \"" << m_numerical_policy << "\"." << std::endl;

    if (m_numerical_policy == ColumnPoolCleanUp) {
        const unsigned int n_sub_problems = m_parent.m_formulation.n_sub_problems();
        const auto& primals = PrimalPoint(); // save_primal(m_parent.m_formulation.master());
        for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
            m_parent.m_formulation.clean_up(i, .0, primals, false);
        }

        m_status = Infeasible;
        m_best_bound = -Inf;
        m_best_obj = Inf;

        return;
    }

    if (m_numerical_policy == Failure) {
        m_status = Unknown;
        m_reason = Numerical;
        m_is_terminated = true;
        return;
    }

}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::log_init() {

    if (!m_parent.get_param_logs() || !m_parent.m_logger) {
        return;
    }

    m_parent.m_logger->log_init(
            m_parent.m_formulation.n_sub_problems()
    );
}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::log_master() {

    if (!m_parent.get_param_logs() || !m_parent.m_logger || !m_master_dual_solution.has_value()) {
        return;
    }

    const auto& formulation = m_parent.m_formulation;

    m_parent.m_logger->log_master(
                m_iteration_count,
                m_parent.time().count(),
                m_status,
                m_master_dual_solution->status(),
                m_master_dual_solution->reason(),
                m_master_dual_solution->objective_value(),
                formulation.master().optimizer().time().count(),
                m_best_bound,
                m_best_obj,
                m_n_generated_columns,
                formulation.get_n_present_generators()
            );

}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::log_sub_problems() {

    if (!m_parent.get_param_logs() || !m_parent.m_logger) {
        return;
    }

    const auto& formulation = m_parent.m_formulation;

    for (unsigned int i = 0, n = formulation.n_sub_problems() ; i < n ; ++i) {
        const auto& sub_problem = formulation.sub_problem(i);
        m_parent.m_logger->log_sub_problem(
            m_iteration_count,
            m_parent.time().count(),
            i,
            m_status,
            sub_problem.get_status(),
            sub_problem.get_reason(),
            sub_problem.get_best_obj(),
            sub_problem.optimizer().time().count(),
            m_best_bound,
            m_best_obj,
            m_n_generated_columns,
            formulation.get_n_present_generators()
        );
    }

}

void idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::log_end() {

    if (!m_parent.get_param_logs() || !m_parent.m_logger) {
        return;
    }

    m_parent.m_logger->log_end(m_n_generated_columns);
}

std::ostream& idol::Optimizers::operator<<(std::ostream& t_os, DantzigWolfeDecomposition::ColumnGeneration::NumericalPolicy t_numerical_policy) {
    switch (t_numerical_policy) {
    case idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::Default: return t_os << "default";
    case idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::ColumnPoolCleanUp: return t_os << "clean up";
    case idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::NoDualSmoothing: return t_os << "no dual smoothing";
    case idol::Optimizers::DantzigWolfeDecomposition::ColumnGeneration::Failure: return t_os << "failure";
    }
    throw idol::Exception("Enum out of bounds.");
}
