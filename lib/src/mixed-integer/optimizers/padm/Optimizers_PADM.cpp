//
// Created by henri on 18.09.24.
//

#include "idol/mixed-integer/optimizers/padm/Optimizers_PADM.h"
#include "idol/general/optimizers/logs.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/mixed-integer/modeling/objects/Versions.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"

#include <utility>
#include <fstream>

idol::Optimizers::PADM::PADM(const Model& t_model,
                             ADM::Formulation t_formulation,
                             std::vector<idol::ADM::SubProblem>&& t_sub_problem_specs,
                             PenaltyUpdate* t_penalty_update,
                             ADM::Style t_style,
                             SolutionStatus t_feasible_solution_status,
                             Plots::Manager* t_plot_manager,
                             std::function<bool(const std::vector<PrimalPoint>&)> t_iteration_callback)
                            : Algorithm(t_model),
                              m_formulation(std::move(t_formulation)),
                              m_sub_problem_specs(std::move(t_sub_problem_specs)),
                              m_penalty_update(t_penalty_update),
                              m_initial_penalty_update(t_penalty_update ? t_penalty_update->clone() : nullptr),
                              m_style(t_style),
                              m_feasible_solution_status(t_feasible_solution_status),
                              m_history_plotter(t_plot_manager ? new IterationPlot(*t_plot_manager) : nullptr),
                              m_iteration_callback(std::move(t_iteration_callback)) {

}


double idol::Optimizers::PADM::get_var_result(const idol::Var &t_var,
                                              const std::function<double(const Var &, unsigned int)> &t_function) const {


    const unsigned int sub_problem_id = m_formulation.sub_problem_id(t_var);

    if (sub_problem_id == -1) {
        const unsigned int n_sub_problems = m_formulation.n_sub_problems();
        const double value = t_function(t_var, 0);
        for (unsigned int i = 1 ; i < n_sub_problems ; ++i) {
            if (!equals(value, t_function(t_var, i), get_tol_feasibility())) {
                throw Exception("PADM copies of a shared variable do not agree.");
            }
        }
        return value;
    }

    return t_function(t_var, sub_problem_id);
}


double idol::Optimizers::PADM::get_var_primal(const idol::Var &t_var) const {

    return get_var_result(t_var, [this](const Var &t_var, unsigned int t_sub_problem_id) {
        return m_last_solutions[t_sub_problem_id].get(t_var);
    });

}

double idol::Optimizers::PADM::get_var_reduced_cost(const idol::Var &t_var) const {
    return get_var_result(t_var, [this](const Var &t_var, unsigned int t_sub_problem_id) {
        return m_formulation.sub_problem(t_sub_problem_id).model.get_var_reduced_cost(t_var);
    });
}

double idol::Optimizers::PADM::get_var_ray(const idol::Var &t_var) const {
    return get_var_result(t_var, [this](const Var &t_var, unsigned int t_sub_problem_id) {
        return m_formulation.sub_problem(t_sub_problem_id).model.get_var_ray(t_var);
    });
}

double idol::Optimizers::PADM::get_ctr_dual(const idol::Ctr &t_ctr) const {
    throw Exception("Not implemented");
}

double idol::Optimizers::PADM::get_ctr_farkas(const idol::Ctr &t_ctr) const {
    throw Exception("Not implemented");
}

unsigned int idol::Optimizers::PADM::get_n_solutions() const {
    return Algorithm::get_status() == Feasible || Algorithm::get_status() == Optimal ? 1 : 0;
}

unsigned int idol::Optimizers::PADM::get_solution_index() const {
    return 0;
}

void idol::Optimizers::PADM::add(const idol::Var &t_var) {
    throw Exception("Not implemented");
}

void idol::Optimizers::PADM::add(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented");
}

void idol::Optimizers::PADM::remove(const idol::Var &t_var) {
    throw Exception("Not implemented");
}

void idol::Optimizers::PADM::remove(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented");
}

void idol::Optimizers::PADM::update() {

}

void idol::Optimizers::PADM::write(const std::string &t_name) {

    // if ends with .sol
    if (t_name.size() > 4 && t_name.substr(t_name.size() - 4) == ".sol") {
        write_solution(t_name);
        return;
    }

    // if ends with .iter
    if (t_name.size() > 5 && t_name.substr(t_name.size() - 5) == ".iter") {
        write_iteration_history(t_name);
        return;
    }

    throw Exception("Not implemented");

}

void idol::Optimizers::PADM::write_solution(const std::string &t_name) {

    std::ofstream file(t_name);

    if (!file.is_open()) {
        throw Exception("Could not open file " + t_name);
    }

    file << "# Objective value = " << std::setprecision(12) << get_best_obj() << std::endl;
    for (const auto& var : parent().vars()) {
        file << var.name() << " " << std::setprecision(12) << get_var_primal(var) << std::endl;
    }

    file.close();

}

void idol::Optimizers::PADM::write_iteration_history(const std::string &t_name) {

    std::ofstream file(t_name);

    if (!file.is_open()) {
        throw Exception("Could not open file " + t_name);
    }

    file << "[\n";

    for (auto it = m_history.begin(), end = m_history.end(); it != end; ++it) {
        const auto& log = *it;

        // Writing the "outer", "inner", and "values" fields
        file << "\t{ \"outer\": " << log.outer_iteration
             << ", \"inner\": " << log.inner_iteration
             << ", \"values\": [ ";

        for (unsigned int i = 0, n = log.objective_value.size(); i < n; ++i) {
            file << log.objective_value[i];
            if (i != n - 1) {
                file << ", ";
            }
        }

        // Writing the "infeasibility" field as an array
        file << " ], \"infeasibility\": [ ";

        for (unsigned int i = 0, n = log.infeasibility.size(); i < n; ++i) {
            file << log.infeasibility[i];
            if (i != n - 1) {
                file << ", ";
            }
        }

        file << " ]}";

        // Add a comma except for the last element in the array
        if (std::next(it) != end) {
            file << ",";
        }
        file << "\n";
    }

    file << "]\n";

    file.close();

}

void idol::Optimizers::PADM::hook_before_optimize() {
    Optimizer::hook_before_optimize();

    set_status(Loaded);
    set_reason(NotSpecified);
    set_best_obj(Inf);
    set_best_bound(-Inf);

    const unsigned int n_sub_problems = m_formulation.n_sub_problems();

    // Every sub-problem objective is rebuilt from the dispatched objective at each solve.
    if (m_objective_edited) {
        m_formulation.redispatch_obj(parent());
        m_objective_edited = false;
    }

    m_outer_loop_iteration = 0;
    m_inner_loop_iterations = 0;
    m_first_run = true;
    m_n_restart = 0;
    m_last_iteration_with_no_feasibility_change.reset();
    m_last_objective_value_when_rescaled.reset();
    m_penalty_update.reset(m_initial_penalty_update ? m_initial_penalty_update->clone() : nullptr);
    m_use_inverse_initial_penalties = false;
    m_last_solutions = std::vector<PrimalPoint>(n_sub_problems);
    m_history.clear();

    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {

        auto& sub_problem = m_formulation.sub_problem(i);
        if (!sub_problem.model.has_optimizer()) {
            sub_problem.model.use(m_sub_problem_specs[i].optimizer_factory());
        }

        m_last_solutions[i] = m_sub_problem_specs[i].initial_point();
    }
}


void idol::Optimizers::PADM::hook_optimize() {

    if (get_param_iteration_limit() == 0) {
        return;
    }

    m_stop_requested = false;

    do {

        log_outer_loop();

        update_penalty_parameters();

        run_inner_loop();

        ++m_outer_loop_iteration;

        if (m_stop_requested) {
            set_status(is_feasible() ? m_feasible_solution_status : Unknown);
            set_reason(Interrupted);
            terminate();
            break;
        }

        if (is_terminated()) {
            break;
        }

        if (!m_first_run) {
            check_feasibility();
        }

        if (!is_terminated()) {
            check_outer_iteration_limit();
            check_time_limit();
        }

    } while (!is_terminated());

}

void idol::Optimizers::PADM::set_solution_index(unsigned int t_index) {
    if (t_index != 0) {
        throw Exception("Invalid solution index");
    }
}

void idol::Optimizers::PADM::validate_edit(ModelEdit t_edit, const Var*, const Ctr*) const {
    if (t_edit == ModelEdit::VarType || t_edit == ModelEdit::VarLb || t_edit == ModelEdit::VarUb) {
        return;
    }
    // Objective edits only change how the objective is dispatched to the sub-problems.
    if (t_edit == ModelEdit::Objective || t_edit == ModelEdit::ObjectiveConstant || t_edit == ModelEdit::VarObj) {
        return;
    }
    throw Exception("This edit is not supported by an active PADM formulation.");
}

void idol::Optimizers::PADM::update_obj() {
    m_objective_edited = true;
}

void idol::Optimizers::PADM::update_rhs() {
    throw Exception("Not implemented");
}

void idol::Optimizers::PADM::update_obj_constant() {
    m_objective_edited = true;
}

void idol::Optimizers::PADM::update_mat_coeff(const idol::Ctr &t_ctr, const idol::Var &t_var) {
    throw Exception("Not implemented");
}

void idol::Optimizers::PADM::update_ctr_type(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented");
}

void idol::Optimizers::PADM::update_ctr_rhs(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented");
}

void idol::Optimizers::PADM::update_var_type(const idol::Var &t_var) {
    const auto type = parent().get_var_type(t_var);
    for (auto& sub_problem : m_formulation.sub_problems()) {
        if (sub_problem.model.has(t_var)) {
            sub_problem.model.set_var_type(t_var, type);
        }
    }
}

void idol::Optimizers::PADM::update_var_lb(const idol::Var &t_var) {
    const auto lb = parent().get_var_lb(t_var);
    for (auto& sub_problem : m_formulation.sub_problems()) {
        if (sub_problem.model.has(t_var)) {
            sub_problem.model.set_var_lb(t_var, lb);
        }
    }
}

void idol::Optimizers::PADM::update_var_ub(const idol::Var &t_var) {
    const auto ub = parent().get_var_ub(t_var);
    for (auto& sub_problem : m_formulation.sub_problems()) {
        if (sub_problem.model.has(t_var)) {
            sub_problem.model.set_var_ub(t_var, ub);
        }
    }
}

void idol::Optimizers::PADM::update_var_obj(const idol::Var &t_var) {
    m_objective_edited = true;
}

bool idol::Optimizers::PADM::is_feasible() const {
    const auto& model = parent();
    const double tolerance = get_tol_feasibility();

    for (unsigned int i = 0, n = m_formulation.n_sub_problems(); i < n; ++i) {
        if (m_last_solutions[i].status() != Optimal && m_last_solutions[i].status() != Feasible) {
            return false;
        }
        for (const auto& var : m_formulation.sub_problem(i).l1_epigraph_vars) {
            if (m_last_solutions[i].get(var) > tolerance) {
                return false;
            }
        }
    }

    PrimalPoint point;
    for (const auto& var : model.vars()) {
        const unsigned int id = m_formulation.sub_problem_id(var);
        const double value = m_last_solutions[id == unsigned(-1) ? 0 : id].get(var);

        if (id == unsigned(-1)) {
            for (const auto& solution : m_last_solutions) {
                if (!equals(value, solution.get(var), tolerance)) {
                    return false;
                }
            }
        }

        if (is_inf(value) || !idol::is(value, GreaterOrEqual, model.get_var_lb(var), tolerance) ||
            !idol::is(value, LessOrEqual, model.get_var_ub(var), tolerance) ||
            (model.get_var_type(var) != Continuous && !is_integer(value, get_tol_integer()))) {
            return false;
        }
        point.set(var, value);
    }

    for (const auto& ctr : model.ctrs()) {
        if (!idol::is(evaluate(model.get_ctr_row(ctr), point), model.get_ctr_type(ctr),
                model.get_ctr_rhs(ctr), tolerance)) {
            return false;
        }
    }
    for (const auto& qctr : model.qctrs()) {
        if (!idol::is(evaluate(model.get_qctr_expr(qctr), point), model.get_qctr_type(qctr), 0., tolerance)) {
            return false;
        }
    }
    return true;
}

void idol::Optimizers::PADM::run_inner_loop() {

    const unsigned int n_sub_problems = m_formulation.n_sub_problems();

    if (n_sub_problems == 1) {
        solve_sub_problem(0, m_last_solutions);
        m_first_run = false;
        ++m_inner_loop_iterations;
        if (m_iteration_callback && !m_iteration_callback(m_last_solutions)) {
            m_stop_requested = true;
        }
        return;
    }

    for (unsigned int inner_loop_iteration = 0 ; inner_loop_iteration < m_max_inner_loop_iterations ; ++inner_loop_iteration) {

        bool solution_has_changed = false;
        bool feasibility_has_changed = false;
        const auto snapshot = m_style == ADM::Jacobi ? m_last_solutions : std::vector<PrimalPoint>();
        const auto& reference_solutions = m_style == ADM::Jacobi ? snapshot : m_last_solutions;

        for (unsigned int i = 0 ; i < n_sub_problems && !is_terminated() ; ++i) {
            const auto [changed, feas] = solve_sub_problem(i, reference_solutions);
            solution_has_changed |= changed;
            feasibility_has_changed |= feas;
        }

        m_first_run = false;
        ++m_inner_loop_iterations;

        log_inner_loop(inner_loop_iteration);
        make_history();

        if (m_iteration_callback && !m_iteration_callback(m_last_solutions)) {
            m_stop_requested = true;
            break;
        }

        if (is_terminated()) {
            break;
        }

        detect_stagnation(feasibility_has_changed);

        if (!solution_has_changed || get_remaining_time() <= 0) {
            break;
        }

    }

}

void idol::Optimizers::PADM::update_penalty_parameters() {

    if (!m_formulation.has_penalized_constraints()) {
        return;
    }

    if (m_inner_loop_iterations == 0) {
        m_formulation.initialize_penalty_parameters(m_use_inverse_initial_penalties);
        return;
    }

    bool has_rescaled = m_formulation.update_penalty_parameters(m_last_solutions, *m_penalty_update,
                                                                 get_tol_feasibility());

    if (has_rescaled) {
        detect_stagnation_due_to_rescaling();
    }

}

std::pair<bool, bool>
idol::Optimizers::PADM::solve_sub_problem(unsigned int t_sub_problem_id,
                                         const std::vector<PrimalPoint>& t_reference_solutions) {

    m_formulation.update(t_sub_problem_id, t_reference_solutions);

    auto& sub_problem = m_formulation.sub_problem(t_sub_problem_id);

    auto& optimizer = sub_problem.model.optimizer();
    if (!optimizer.has_explicit_logs()) {
        optimizer.set_param_logs(false);
    }
    with_nested_resource_limits(*this, optimizer, [&] { sub_problem.model.optimize(); });

    const auto status = sub_problem.model.get_status();

    if (status != Optimal && status != Feasible) {

        const auto& reason = sub_problem.model.get_reason();

        PrimalPoint sub_problem_solution;
        sub_problem_solution.set_status(status);
        sub_problem_solution.set_reason(reason);
        m_last_solutions[t_sub_problem_id] = std::move(sub_problem_solution);

        set_status(status);
        set_reason(reason);

        terminate();

        return { true, false };
    }

    auto current_solution = save_primal(sub_problem.model);

    bool solution_has_changed = m_first_run;
    for (const auto& var : sub_problem.model.vars()) {
        if (!equals(m_last_solutions[t_sub_problem_id].get(var), current_solution.get(var), get_tol_feasibility())) {
            solution_has_changed = true;
            break;
        }
    }
    const bool feas_has_changed = m_first_run || !equals(infeasibility_l1(t_sub_problem_id, m_last_solutions[t_sub_problem_id]),
                                                         infeasibility_l1(t_sub_problem_id, current_solution),
                                                         get_tol_feasibility());
    m_last_solutions[t_sub_problem_id] = std::move(current_solution);

    return { solution_has_changed, feas_has_changed };
}

void idol::Optimizers::PADM::compute_objective_value() {

    const auto& obj = parent().get_obj_expr();

    double result = obj.affine().constant();

    for (const auto& [var, constant] : obj.affine().linear()) {
        result += constant * get_var_primal(var);
    }

    for (const auto& [pair, constant] : obj) {
        result += constant * get_var_primal(pair.first) * get_var_primal(pair.second);
    }

    set_best_obj(result);

}

void idol::Optimizers::PADM::log_inner_loop(unsigned int t_inner_loop_iteration) {

    if (!get_param_logs()) {
        return;
    }

    const unsigned int n_sub_problems = m_formulation.n_sub_problems();

    std::cout << std::setw(10) << std::fixed << std::setprecision(5) << time().count() << '\t'
              << std::setw(5) << m_inner_loop_iterations << '\t'
              << std::setw(5) << m_outer_loop_iteration << '\t'
              << std::setw(5) << t_inner_loop_iteration << '\t';

    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
        std::cout << std::setw(12) << m_last_solutions[i].status() << '\t';
        std::cout << std::setw(12) << std::fixed << std::setprecision(8) << infeasibility_l1(i, m_last_solutions[i]) << '\t';
    }

    std::cout << std::endl;
}

double idol::Optimizers::PADM::infeasibility_linf(unsigned int t_sub_problem_id, const PrimalPoint& t_solution) const {

    double result = 0;

    for (const auto& var : m_formulation.sub_problem(t_sub_problem_id).l1_epigraph_vars) {
        const double val = t_solution.get(var);
        result = std::max(result, val);
    }

    return result;
}

double idol::Optimizers::PADM::infeasibility_l1(unsigned int t_sub_problem_id, const PrimalPoint& t_solution) const {

    double result = 0;

    for (const auto& var : m_formulation.sub_problem(t_sub_problem_id).l1_epigraph_vars) {
        result += t_solution.get(var);
    }

    return result;
}

void idol::Optimizers::PADM::check_feasibility() {

    if (!is_feasible()) {
        return;
    }

    set_status(m_feasible_solution_status);
    set_reason(Proved);
    compute_objective_value();
    terminate();

    if (m_feasible_solution_status == Optimal) {
        set_best_bound(get_best_obj());
    }

}

void idol::Optimizers::PADM::check_time_limit() {

    if (get_remaining_time() > 0) {
        return;
    }

    set_status(is_pos_inf(get_best_obj()) ? Unknown : Feasible);
    set_reason(TimeLimit);
    terminate();

}

void idol::Optimizers::PADM::check_outer_iteration_limit() {

    if (m_outer_loop_iteration < get_param_iteration_limit()) {
        return;
    }

    set_status(is_pos_inf(get_best_obj()) ? Unknown : Feasible);
    set_reason(IterLimit);
    terminate();

}

unsigned int idol::Optimizers::PADM::get_outer_loop_iteration_count() const {
    return m_outer_loop_iteration;
}

unsigned int idol::Optimizers::PADM::get_inner_loop_iteration_count() const {
    return m_inner_loop_iterations;
}

void idol::Optimizers::PADM::log_outer_loop() {

    if (!get_param_logs()) {
        return;
    }

    center(std::cout, " Outer loop iteration: " + std::to_string(m_outer_loop_iteration) + ' ', 100, '-');
    std::cout << std::endl;

}

void idol::Optimizers::PADM::make_history() {

    if (!is_terminated()) {

        const unsigned int n_sub_problems = m_formulation.n_sub_problems();

        std::vector<double> objective_values;
        std::vector<double> infeasibility_values;
        for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
            objective_values.emplace_back(m_formulation.sub_problem(i).model.get_best_obj());
            infeasibility_values.emplace_back(infeasibility_l1(i, m_last_solutions[i]));
        }

        if (m_history_plotter) {
            m_history_plotter->update(m_outer_loop_iteration,
                                     m_inner_loop_iterations,
                                     objective_values,
                                     infeasibility_values);
        }

        m_history.emplace_back(m_outer_loop_iteration,
                               m_inner_loop_iterations,
                               std::move(objective_values),
                               std::move(infeasibility_values)
                               );

    }

}

void idol::Optimizers::PADM::detect_stagnation(bool t_feasibility_has_changed) {

    if (t_feasibility_has_changed) {
        m_last_iteration_with_no_feasibility_change.reset();
        return;
    }

    if (!m_last_iteration_with_no_feasibility_change.has_value()) {
        m_last_iteration_with_no_feasibility_change = m_inner_loop_iterations;
        return;
    }

    if (m_inner_loop_iterations - m_last_iteration_with_no_feasibility_change.value() <= m_max_iterations_without_feasibility_change) {
        return;
    }

    restart();

}

void idol::Optimizers::PADM::detect_stagnation_due_to_rescaling() {

    const auto sum_sub_problems = std::accumulate(
            m_formulation.sub_problems().begin(),
            m_formulation.sub_problems().end(),
            0.,
            [](double t_acc, const auto& t_sub_problem) { return t_acc + t_sub_problem.model.get_best_obj(); });

    if (!m_last_objective_value_when_rescaled.has_value()) {
        m_last_objective_value_when_rescaled = sum_sub_problems;
        return;
    }

    if (!equals(sum_sub_problems, m_last_objective_value_when_rescaled.value(), get_tol_optimality())) {
        m_last_objective_value_when_rescaled = sum_sub_problems;
        return;
    }

    const bool has_diversified = m_penalty_update->diversify();

    if(!has_diversified) {
        restart();
    }

}

void idol::Optimizers::PADM::restart() {

    // Without penalized constraints, there is no penalty to diversify: stagnation is cycling.
    if (m_n_restart >= 1 || !m_penalty_update || !m_formulation.has_penalized_constraints()) {
        set_status(Unknown);
        set_reason(Cycling);
        terminate();
        return;
    }

    if (get_param_logs()) {
        std::cout << "Restarting with inverse initial penalty parameter..." << std::endl;
    }

    m_last_objective_value_when_rescaled.reset();
    m_last_iteration_with_no_feasibility_change.reset();
    while(m_penalty_update->diversify());
    m_use_inverse_initial_penalties = true;
    m_first_run = true;

    for (unsigned int i = 0 ; i < m_formulation.n_sub_problems() ; ++i) {
        m_last_solutions[i] = m_sub_problem_specs[i].initial_point();
    }

    m_formulation.initialize_penalty_parameters(m_use_inverse_initial_penalties);

    ++m_n_restart;
}

void idol::Optimizers::PADM::add(const idol::QCtr &t_ctr) {
    throw Exception("Quadratic constraints are not implemented");
}

void idol::Optimizers::PADM::remove(const idol::QCtr &t_ctr) {
    throw Exception("Quadratic constraints are not implemented");

}

idol::Optimizers::PADM::IterationPlot::IterationPlot(idol::Plots::Manager &t_manager) : m_manager(t_manager) {

}

#ifdef IDOL_USE_ROOT
#include <TGraph.h>
#include <TLine.h>
#include <TAxis.h>
#endif

void idol::Optimizers::PADM::IterationPlot::initialize(unsigned int t_n_sub_problems) {
#ifdef IDOL_USE_ROOT
    // Create the canvas
    m_canvas = m_manager.create<TCanvas>("canvas", "Sub-problems Objective and Infeasibility Progress", 1200, 600);

    // Create the pads for each sub-problem
    m_pads.resize(t_n_sub_problems * 2);

    m_objective_graphs.resize(t_n_sub_problems);
    m_objective_lines.resize(t_n_sub_problems);

    m_infeasibility_graphs.resize(t_n_sub_problems);
    m_infeasibility_lines.resize(t_n_sub_problems);

    for (unsigned int i = 0; i < t_n_sub_problems; ++i) {
        // Divide the canvas into two vertical panels (objectives on the left, infeasibilities on the right)
        m_pads[2 * i] = m_manager.create<TPad>(
                Form("pad_obj%d", i),
                Form("Objective Sub-problem %d", i),
                0.0, 1.0 - (i + 1) * (1.0 / t_n_sub_problems),
                0.5, 1.0 - i * (1.0 / t_n_sub_problems));
        m_pads[2 * i]->Draw();
        m_pads[2 * i]->cd();

        // Create a TGraph for each sub-problem's objectives
        m_objective_graphs[i] = m_manager.create<TGraph>();
        m_objective_graphs[i]->SetTitle(Form("Objective Value of Sub-problem %d; Inner Loop Iteration; Objective Value", i));
        m_objective_graphs[i]->Draw("APL");

        // Return to canvas
        m_canvas->cd();

        m_pads[2 * i + 1] = m_manager.create<TPad>(
                Form("pad_inf%d", i),
                Form("Infeasibility Sub-problem %d", i),
                0.5, 1.0 - (i + 1) * (1.0 / t_n_sub_problems),
                1.0, 1.0 - i * (1.0 / t_n_sub_problems));
        m_pads[2 * i + 1]->Draw();
        m_pads[2 * i + 1]->cd();

        // Create a TGraph for each sub-problem's infeasibilities
        m_infeasibility_graphs[i] = m_manager.create<TGraph>();
        m_infeasibility_graphs[i]->SetTitle(Form("Infeasibility of Sub-problem %d; Inner Loop Iteration; Infeasibility Value", i));
        m_infeasibility_graphs[i]->Draw("APL");

        // Return to canvas
        m_canvas->cd();
    }
#else
    throw Exception("idol was not compiled with ROOT.");
#endif
}

void
idol::Optimizers::PADM::IterationPlot::update(unsigned int t_outer_loop_iteration,
                                              unsigned int t_inner_loop_iteration,
                                              const std::vector<double> &t_objective_values,
                                              const std::vector<double> &t_infeasibilities) {

    if (!m_canvas) {
        initialize(t_objective_values.size());
    }

#ifdef IDOL_USE_ROOT
    const unsigned int n_sub_problems = t_objective_values.size();
    const bool outer_loop_changed = m_last_outer_iteration != t_outer_loop_iteration;

    for (unsigned int i = 0; i < n_sub_problems; ++i) {
        // Update objective graphs
        m_objective_graphs[i]->SetPoint(m_objective_graphs[i]->GetN(), t_inner_loop_iteration, t_objective_values[i]);

        m_pads[2 * i]->cd();
        m_objective_graphs[i]->Draw("ALP");

        if (outer_loop_changed) {
            auto* vertical_line = m_manager.create<TLine>(t_inner_loop_iteration,
                                                          m_objective_graphs[i]->GetYaxis()->GetXmin(),
                                                          t_inner_loop_iteration,
                                                          m_objective_graphs[i]->GetYaxis()->GetXmax());
            vertical_line->SetLineColor(kRed);
            vertical_line->SetLineStyle(2);  // Dashed line
            m_objective_lines[i].emplace_back(vertical_line);
        }

        for (auto* line : m_objective_lines[i]) {
            line->SetY1(m_objective_graphs[i]->GetYaxis()->GetXmin());
            line->SetY2(m_objective_graphs[i]->GetYaxis()->GetXmax());
            line->Draw("SAME");
        }

        // Update infeasibility graphs
        m_infeasibility_graphs[i]->SetPoint(m_infeasibility_graphs[i]->GetN(), t_inner_loop_iteration, t_infeasibilities[i]);

        m_pads[2 * i + 1]->cd();
        m_infeasibility_graphs[i]->Draw("ALP");

        if (outer_loop_changed) {
            auto* vertical_line = m_manager.create<TLine>(t_inner_loop_iteration,
                                                          m_infeasibility_graphs[i]->GetYaxis()->GetXmin(),
                                                          t_inner_loop_iteration,
                                                          m_infeasibility_graphs[i]->GetYaxis()->GetXmax());
            vertical_line->SetLineColor(kRed);
            vertical_line->SetLineStyle(2);  // Dashed line
            m_infeasibility_lines[i].emplace_back(vertical_line);
        }

        for (auto* line : m_infeasibility_lines[i]) {
            line->SetY1(m_infeasibility_graphs[i]->GetYaxis()->GetXmin());
            line->SetY2(m_infeasibility_graphs[i]->GetYaxis()->GetXmax());
            line->Draw("SAME");
        }
    }

    m_canvas->cd();
    m_canvas->Update();
#endif
}

idol::ADM::SubProblem &idol::Optimizers::PADM::sub_problem_spec(unsigned int t_sub_problem_id) {
    if (t_sub_problem_id >= m_sub_problem_specs.size()) {
        throw Exception("Sub-problem index out of bounds.");
    }
    return m_sub_problem_specs[t_sub_problem_id];
}
