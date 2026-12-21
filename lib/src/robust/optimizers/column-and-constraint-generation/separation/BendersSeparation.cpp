//
// Created by henri on 14.12.26.
//
#include "idol/robust/optimizers/column-and-constraint-generation/separation/BendersSeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/mixed-integer/optimizers/padm/PADM.h"
#include "idol/mixed-integer/optimizers/padm/Optimizers_PADM.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"

idol::Robust::CCG::BendersSeparation::BendersSeparation(const BendersSeparation &t_src)
    : Separation(t_src),
      m_cut_selection(t_src.m_cut_selection),
      m_pool_expansion(t_src.m_pool_expansion),
      m_mountain_climbing(t_src.m_mountain_climbing),
      m_all_scenarios(t_src.m_all_scenarios),
      m_all_cuts(t_src.m_all_cuts),
      m_mountain_climbing_configuration(t_src.m_mountain_climbing_configuration) {

}

idol::Robust::CCG::BendersSeparation &idol::Robust::CCG::BendersSeparation::with_cut_selection(bool t_value) {
    if (m_cut_selection) {
        throw Exception("Cut selection has already been configured.");
    }
    m_cut_selection = t_value;
    return *this;
}

idol::Robust::CCG::BendersSeparation &idol::Robust::CCG::BendersSeparation::with_pool_expansion(bool t_value) {
    if (m_pool_expansion) {
        throw Exception("Pool expansion has already been configured.");
    }
    m_pool_expansion = t_value;
    return *this;
}

void idol::Robust::CCG::BendersSeparation::initialize() {
    m_selection_model.reset();
    m_n_selected_scenarios = 0;
}

std::optional<idol::Point<idol::Var>> idol::Robust::CCG::BendersSeparation::select_scenario(const AffExpr<Var> &t_objective) {

    auto& strategy = dynamic_cast<BendersCuts&>(get_scenario_strategy());

    if (!m_selection_model) {
        m_selection_model.emplace(get_robust_description().uncertainty_set().copy());
        m_selection_model->use(strategy.optimizer());
    }

    // max pi (b(u) - t(u) x^) over the uncertainty set
    AffExpr<Var> objective = t_objective;
    objective *= -1.;
    m_selection_model->set_obj_expr(std::move(objective));
    get_parent().manage_sub_solver_tolerances(m_selection_model->optimizer());
    with_nested_resource_limits(get_parent(), m_selection_model->optimizer(), [&] { m_selection_model->optimize(); });
    if (m_selection_model->get_status() != Optimal) {
        return std::nullopt;
    }

    Point<Var> result;
    for (const auto& var : m_selection_model->vars()) {
        result.set(var, m_selection_model->get_var_primal(var));
    }
    return result;
}

void idol::Robust::CCG::BendersSeparation::operator()() {

    auto* strategy = dynamic_cast<BendersCuts*>(&get_scenario_strategy());
    if (!strategy) {
        throw Exception("BendersSeparation requires Robust::CCG::BendersCuts as scenario strategy.");
    }

    const bool mountain_climbing = m_mountain_climbing.value_or(false);
    const bool pool_expansion = mountain_climbing || m_pool_expansion.value_or(false);
    const bool cut_selection = pool_expansion || m_cut_selection.value_or(false);
    const auto& master_solution = get_master_solution();
    const double tolerance = get_parent().get_tol_optimality();

    bool master_updated = false;
    const unsigned int n_pooled = strategy->get_n_pooled_scenarios(); // scenarios pooled during this call wait
    const bool fixed_dual_feasible_set = !strategy->has_uncertain_dual_feasible_set();
    strategy->start_round();

    for (unsigned int i = 0 ; i < n_pooled ; ++i) {

        const auto cut = strategy->separate(i, master_solution);
        if (!cut) {
            set_status(Unknown, get_parent().get_reason());
            return;
        }
        if (!strategy->is_violated(*cut, master_solution)) {
            continue;
        }

        master_updated = true;

        if (!cut_selection) {
            strategy->add(*cut);
            continue;
        }

        if (mountain_climbing) {
            strategy->add(*cut);
            if (!climb(i, cut->value_at_solution, master_solution)) {
                set_status(Unknown, get_parent().get_reason());
                return;
            }
            continue;
        }

        // Cut selection: the scenario maximizing the value of the duals of this cut at x^.
        const auto selected = select_scenario(strategy->scenario_objective(i, master_solution));
        if (!selected) {
            strategy->add(*cut);
            continue;
        }

        if (fixed_dual_feasible_set) {
            // As Flambard et al. (2026): the duals of this cut at the selected scenario give a cut at least as deep,
            // which replaces it; with pool expansion, the selected scenario is pooled and separated at the next round.
            ++m_n_selected_scenarios;
            strategy->add(strategy->cut_at(i, *cut, *selected, master_solution));
            if (pool_expansion) {
                strategy->pool(*selected);
            }
            continue;
        }

        // Otherwise, the duals of this cut need not be feasible at the selected scenario: the selected scenario is
        // separated on its own.
        strategy->add(*cut);
        if (strategy->is_pooled(*selected)) {
            continue;
        }

        if (pool_expansion) {
            ++m_n_selected_scenarios;
            if (!strategy->add_to_pool(*selected, master_solution)) {
                set_status(Unknown, get_parent().get_reason());
                return;
            }
            continue;
        }

        const auto selected_cut = strategy->separate(*selected, master_solution);
        if (!selected_cut) {
            set_status(Unknown, get_parent().get_reason());
            return;
        }
        // A feasibility cut is preferred to an optimality cut; cuts of the same kind compare by their value at x^.
        const bool deeper = selected_cut->feasibility != cut->feasibility
                ? selected_cut->feasibility
                : selected_cut->value_at_solution > cut->value_at_solution + tolerance;
        if (deeper && strategy->is_violated(*selected_cut, master_solution)) {
            ++m_n_selected_scenarios;
            strategy->add(*selected_cut);
        }
    }

    if (master_updated) {
        notify_master_updated();
    }
    set_status(Feasible, NotSpecified);
}

idol::Robust::CCG::BendersSeparation &idol::Robust::CCG::BendersSeparation::with_mountain_climbing(bool t_value) {
    if (m_mountain_climbing) {
        throw Exception("Mountain climbing has already been configured.");
    }
    m_mountain_climbing = t_value;
    return *this;
}

idol::Robust::CCG::BendersSeparation &idol::Robust::CCG::BendersSeparation::with_mountain_climbing_scenarios(bool t_value) {
    if (m_all_scenarios) {
        throw Exception("The scenarios of mountain climbing have already been configured.");
    }
    m_all_scenarios = t_value;
    return *this;
}

idol::Robust::CCG::BendersSeparation &idol::Robust::CCG::BendersSeparation::with_mountain_climbing_cuts(bool t_value) {
    if (m_all_cuts) {
        throw Exception("The cuts of mountain climbing have already been configured.");
    }
    m_all_cuts = t_value;
    return *this;
}

idol::Robust::CCG::BendersSeparation &idol::Robust::CCG::BendersSeparation::with_mountain_climbing_configuration(std::function<void(idol::PADM&)> t_configuration) {
    if (m_mountain_climbing_configuration) {
        throw Exception("The configuration of mountain climbing has already been given.");
    }
    m_mountain_climbing_configuration = std::move(t_configuration);
    return *this;
}

bool idol::Robust::CCG::BendersSeparation::climb(unsigned int t_index, double t_value, const PrimalPoint &t_master_solution) {

    auto& strategy = dynamic_cast<BendersCuts&>(get_scenario_strategy());
    auto& problem = strategy.mountain_climbing_problem(t_index, t_master_solution);
    auto& model = *problem.model;

    // The run starts from the value of the cut of the pooled scenario; the method stops as soon as the value of the
    // cut at x^ does not improve. Only improving iterates are recorded, with whether their duals are feasible.
    auto& run = *problem.run;
    run.master_solution = t_master_solution;
    run.best_value = t_value;
    run.tolerance = get_parent().get_tol_optimality();
    run.iterates.clear();

    if (!problem.has_optimizer) {
        // Alternating direction method: block 0 is the scenario, block 1 the duals. The optimizer is attached once;
        // its callback reads the state of the current run.
        const auto* strategy_ptr = &strategy;
        const auto* problem_ptr = &problem;
        const auto state = problem.run;
        auto padm = idol::PADM(*problem.decomposition)
                .with_sub_problem_spec(0, ADM::SubProblem().with_optimizer(strategy.optimizer()))
                .with_sub_problem_spec(1, ADM::SubProblem().with_optimizer(strategy.optimizer()))
                .with_iteration_callback([strategy_ptr, problem_ptr, state](const std::vector<PrimalPoint>& t_solutions) {
                    PrimalPoint point;
                    for (const auto& solution : t_solutions) {
                        if (solution.status() != Optimal && solution.status() != Feasible) {
                            return false;
                        }
                        for (const auto& [var, value] : solution) {
                            point.set(var, value);
                        }
                    }
                    const double value = strategy_ptr->cut_at(*problem_ptr, point, state->master_solution).value_at_solution;
                    if (value <= state->best_value + state->tolerance) {
                        return false;
                    }
                    state->best_value = value;
                    state->iterates.emplace_back(std::move(point), true);
                    return true;
                });
        padm.with_logs(false);
        if (m_mountain_climbing_configuration) {
            m_mountain_climbing_configuration(padm);
        }
        model.use(padm);
        problem.has_optimizer = true;
    }

    // Warm start at the pooled scenario and the duals of its last cut.
    auto& optimizer = model.optimizer().as<Optimizers::PADM>();
    optimizer.sub_problem_spec(0).with_initial_point(problem.initial_scenario, true);
    optimizer.sub_problem_spec(1).with_initial_point(problem.initial_duals, true);
    get_parent().manage_sub_solver_tolerances(optimizer);
    with_nested_resource_limits(get_parent(), optimizer, [&] { model.optimize(); });

    const auto& iterates = run.iterates;
    if (iterates.empty()) {
        return true;
    }

    if (m_all_cuts.value_or(false)) {
        for (const auto& [point, solved] : iterates) {
            const auto cut = strategy.cut_at(problem, point, t_master_solution);
            if (solved && strategy.is_violated(cut, t_master_solution)) {
                strategy.add(cut);
            }
        }
    }

    const auto pool = [&](const PrimalPoint& t_point) {
        const auto scenario = strategy.scenario_at(problem, t_point);
        if (strategy.is_pooled(scenario)) {
            return true;
        }
        ++m_n_selected_scenarios;
        return strategy.add_to_pool(scenario, t_master_solution).has_value();
    };

    if (m_all_scenarios.value_or(false)) {
        // Pooling may reallocate the pool, not the problem: the iterates are copied first.
        const auto points = iterates;
        for (const auto& [point, solved] : points) {
            if (!pool(point)) {
                return false;
            }
        }
        return true;
    }

    const auto last = iterates.back().first;
    return pool(last);
}
