//
// Created by henri on 14.12.26.
//
#include <algorithm>
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Formulation.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"

// The second-stage linear program min q(u) y  s.t.  W_r(u) y (type) b_r(u) - t_r(u) x^, kept across master solutions:
// the right-hand sides are set before each solve. With a fixed recourse (W and q independent of u), all scenarios share
// one; otherwise each scenario has its own.
struct idol::Robust::CCG::BendersCuts::SecondStage {
    Model model;
    std::unique_ptr<Model> phase_one;          // the same rows, relaxed by slack variables, min total slack (lazy)
    std::vector<Ctr> sources;                  // rows of the original model
    std::vector<Ctr> rows;
    std::vector<LinExpr<Var>> second_stage;    // W_r(u)
    std::vector<Ctr> phase_one_rows;

    explicit SecondStage(Env& t_env) : model(t_env) {}
};

// A scenario: its data in the rows of the second-stage problem, and the duals of its last cut.
struct idol::Robust::CCG::BendersCuts::Recourse {
    Point<Var> scenario;
    std::shared_ptr<SecondStage> lp;
    std::vector<LinExpr<Var>> first_stage;     // t_r(u)
    std::vector<double> rhs;                   // b_r(u)
    LinExpr<Var> first_stage_cost;             // c(u)
    std::vector<double> duals;                 // duals of the last solve (phase one if infeasible)
    std::unique_ptr<MountainClimbing> mountain_climbing; // built on first use
    bool last_feasible = true;
};

idol::Robust::CCG::BendersCuts::BendersCuts(const BendersCuts &t_src)
    : m_optimizer(t_src.m_optimizer ? t_src.m_optimizer->clone() : nullptr),
      m_initial_scenarios_as_copies(t_src.m_initial_scenarios_as_copies),
      m_violation_norm(t_src.m_violation_norm),
      m_elastic_linking_rows_only(t_src.m_elastic_linking_rows_only) {

}

idol::Robust::CCG::BendersCuts &idol::Robust::CCG::BendersCuts::with_optimizer(const OptimizerFactory &t_optimizer) {
    if (m_optimizer) {
        throw Exception("The optimizer of the Benders cuts has already been configured.");
    }
    m_optimizer.reset(t_optimizer.clone());
    return *this;
}

idol::Robust::CCG::BendersCuts &idol::Robust::CCG::BendersCuts::with_initial_scenarios_as_copies(bool t_value) {
    if (m_initial_scenarios_as_copies) {
        throw Exception("The representation of the initial scenarios has already been configured.");
    }
    m_initial_scenarios_as_copies = t_value;
    return *this;
}

idol::Robust::CCG::BendersCuts &idol::Robust::CCG::BendersCuts::with_violation_norm(ViolationNorm t_norm) {
    if (m_violation_norm) {
        throw Exception("The violation norm has already been configured.");
    }
    m_violation_norm = t_norm;
    return *this;
}

idol::Robust::CCG::BendersCuts &idol::Robust::CCG::BendersCuts::with_elastic_linking_rows_only(bool t_value) {
    if (m_elastic_linking_rows_only) {
        throw Exception("The elastic rows have already been configured.");
    }
    m_elastic_linking_rows_only = t_value;
    return *this;
}

const idol::OptimizerFactory &idol::Robust::CCG::BendersCuts::optimizer() const {
    return m_optimizer ? *m_optimizer : get_master_optimizer();
}

void idol::Robust::CCG::BendersCuts::initialize() {
    m_pool.clear();
    m_candidates.clear();
    m_shared_second_stage.reset();
    m_pending_initial_scenarios.clear();
    m_n_cuts = 0;
    m_n_recourse_solves = 0;
    m_n_separated_scenarios = 0;
    m_n_mountain_climbing_problems = 0;
    m_n_mountain_climbing_runs = 0;
    check_applicability();
}

void idol::Robust::CCG::BendersCuts::check_applicability() const {

    const auto& formulation = get_formulation();
    const auto& parent = formulation.original_model();

    if (formulation.is_wait_and_see_follower()) {
        throw Exception("Benders cuts require an adjustable robust problem; wait-and-see followers are not supported.");
    }
    if (parent.get_obj_expr().has_quadratic()) {
        throw Exception("Benders cuts require a linear objective.");
    }
    for (const auto& var : formulation.second_stage_variables()) {
        if (parent.get_var_type(var) != Continuous) {
            throw Exception("Benders cuts require continuous second-stage variables; " + var.name() + " is not.");
        }
    }
}

bool idol::Robust::CCG::BendersCuts::has_fixed_recourse() const {
    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();
    for (const auto& ctr : get_formulation().second_stage_constraints()) {
        for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(ctr)) {
            if (bilevel.is_lower(var)) {
                return false;
            }
        }
    }
    for (const auto& [var, coefficient] : robust.uncertain_obj()) {
        if (bilevel.is_lower(var)) {
            return false;
        }
    }
    return true;
}

std::shared_ptr<idol::Robust::CCG::BendersCuts::Recourse> idol::Robust::CCG::BendersCuts::make_recourse(const Point<Var> &t_scenario) {

    const auto& formulation = get_formulation();
    const auto& parent = formulation.original_model();
    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();

    auto result = std::make_shared<Recourse>();
    result->scenario = t_scenario;

    const bool fixed_recourse = has_fixed_recourse();
    const bool build = !fixed_recourse || !m_shared_second_stage;
    result->lp = build ? std::make_shared<SecondStage>(parent.env()) : m_shared_second_stage;
    auto& lp = *result->lp;

    // Second-stage variables, with their (possibly uncertain) costs.
    if (build) {
        for (const auto& var : formulation.second_stage_variables()) {
            lp.model.add(var, TempVar(parent.get_var_lb(var), parent.get_var_ub(var), Continuous, parent.get_var_obj(var), LinExpr<Ctr>()));
        }
    }
    for (const auto& [var, coefficient] : robust.uncertain_obj()) {
        const double value = evaluate(coefficient, t_scenario);
        if (bilevel.is_upper(var)) {
            result->first_stage_cost += value * var;
        } else {
            lp.model.set_var_obj(var, lp.model.get_var_obj(var) + value);
        }
    }

    // Rows with second-stage variables; the right-hand sides are set for each first-stage solution.
    for (const auto& ctr : formulation.second_stage_constraints()) {

        // The same structural test as add_uncertain_first_stage_constraints, whatever the values at this scenario.
        if (!has_second_stage(ctr)) {
            continue; // an uncertain first-stage constraint, added to the master problem as such
        }

        LinExpr<Var> second_stage, first_stage;
        for (const auto& [var, coefficient] : parent.get_ctr_row(ctr)) {
            if (bilevel.is_upper(var)) {
                first_stage += coefficient * var;
            } else if (build) {
                second_stage += coefficient * var;
            }
        }
        for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(ctr)) {
            if (bilevel.is_upper(var)) {
                first_stage += evaluate(coefficient, t_scenario) * var;
            } else if (build) {
                second_stage += evaluate(coefficient, t_scenario) * var;
            }
        }

        const double rhs = parent.get_ctr_rhs(ctr) + evaluate(robust.uncertain_rhs(ctr), t_scenario);

        if (build) {
            lp.sources.emplace_back(ctr);
            lp.rows.emplace_back(lp.model.add_ctr(TempCtr(LinExpr<Var>(second_stage), parent.get_ctr_type(ctr), rhs)));
            lp.second_stage.emplace_back(std::move(second_stage));
        }
        result->first_stage.emplace_back(std::move(first_stage));
        result->rhs.emplace_back(rhs);
    }

    if (build) {
        lp.model.use(optimizer());
    }
    if (fixed_recourse) {
        m_shared_second_stage = result->lp;
    }

    return result;
}

void idol::Robust::CCG::BendersCuts::make_phase_one(SecondStage &t_lp) const {

    // min total slack  s.t.  W_r(u) y - s <= rhs, W_r(u) y + s >= rhs, or W_r(u) y + s+ - s- = rhs, s >= 0.
    // With the LInf norm: min t  s.t.  W_r(u) y - t <= rhs, W_r(u) y + t >= rhs, or W_r(u) y + s+ - s- = rhs, s <= t.
    const auto& formulation = get_formulation();
    const double slack_cost = m_violation_norm.value_or(ViolationNorm::L1) == ViolationNorm::L1 ? 1. : 0.;
    const auto& parent = formulation.original_model();

    t_lp.phase_one = std::make_unique<Model>(parent.env());
    auto& phase_one = *t_lp.phase_one;
    for (const auto& var : formulation.second_stage_variables()) {
        phase_one.add(var, TempVar(parent.get_var_lb(var), parent.get_var_ub(var), Continuous, 0., LinExpr<Ctr>()));
    }
    std::optional<Var> largest;
    if (slack_cost == 0.) {
        largest = phase_one.add_var(0., Inf, Continuous, 1., "__benders_slack_largest");
    }
    std::vector<Var> slacks;
    for (unsigned int r = 0, n = t_lp.rows.size() ; r < n ; ++r) {
        const auto type = parent.get_ctr_type(t_lp.sources[r]);
        LinExpr<Var> elastic = t_lp.second_stage[r];
        const bool rigid = m_elastic_linking_rows_only.value_or(false) && !formulation.has_first_stage_variables(t_lp.sources[r]);
        if (rigid) {
            t_lp.phase_one_rows.emplace_back(phase_one.add_ctr(TempCtr(std::move(elastic), type, 0.)));
            continue;
        }
        if (largest && type == LessOrEqual) {
            elastic -= *largest;
        } else if (largest && type == GreaterOrEqual) {
            elastic += *largest;
        }
        if (largest && type != Equal) {
            t_lp.phase_one_rows.emplace_back(phase_one.add_ctr(TempCtr(std::move(elastic), type, 0.)));
            continue;
        }
        if (type != GreaterOrEqual) {
            const auto slack = phase_one.add_var(0., Inf, Continuous, slack_cost, "__benders_slack_minus");
            elastic -= slack;
            slacks.emplace_back(slack);
        }
        if (type != LessOrEqual) {
            const auto slack = phase_one.add_var(0., Inf, Continuous, slack_cost, "__benders_slack_plus");
            elastic += slack;
            slacks.emplace_back(slack);
        }
        // The right-hand sides are set before each solve.
        t_lp.phase_one_rows.emplace_back(phase_one.add_ctr(TempCtr(std::move(elastic), type, 0.)));
    }
    if (largest) {
        for (const auto& slack : slacks) {
            phase_one.add_ctr(slack - *largest <= 0);
        }
    }
    phase_one.use(optimizer());
}

bool idol::Robust::CCG::BendersCuts::has_second_stage(const Ctr &t_ctr) const {
    const auto& parent = get_formulation().original_model();
    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();
    for (const auto& [var, coefficient] : parent.get_ctr_row(t_ctr)) {
        if (bilevel.is_lower(var)) {
            return true;
        }
    }
    for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(t_ctr)) {
        if (bilevel.is_lower(var)) {
            return true;
        }
    }
    return false;
}

std::shared_ptr<idol::Robust::CCG::BendersCuts::Recourse>
idol::Robust::CCG::BendersCuts::find(const std::vector<std::shared_ptr<Recourse>>& t_recourses, const Point<Var>& t_scenario) const {
    const double tolerance = get_parent().get_tol_feasibility();
    for (const auto& recourse : t_recourses) {
        if ((recourse->scenario - t_scenario).is_zero(tolerance)) {
            return recourse;
        }
    }
    return nullptr;
}

void idol::Robust::CCG::BendersCuts::add_uncertain_first_stage_constraints(const Point<Var> &t_scenario) const {

    auto& formulation = get_formulation();
    const auto& parent = formulation.original_model();
    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();

    for (const auto& ctr : formulation.second_stage_constraints()) {
        if (has_second_stage(ctr)) {
            continue;
        }
        LinExpr<Var> row;
        for (const auto& [var, coefficient] : parent.get_ctr_row(ctr)) {
            row += coefficient * var;
        }
        for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(ctr)) {
            row += evaluate(coefficient, t_scenario) * var;
        }
        const double rhs = parent.get_ctr_rhs(ctr) + evaluate(robust.uncertain_rhs(ctr), t_scenario);
        formulation.master().add_ctr(TempCtr(std::move(row), parent.get_ctr_type(ctr), rhs));
    }
}

std::optional<idol::Robust::CCG::BendersCuts::Cut>
idol::Robust::CCG::BendersCuts::compute_cut(Recourse &t_recourse, const PrimalPoint &t_first_stage) {

    const auto& parent = get_parent();

    auto& lp = *t_recourse.lp;
    std::vector<double> first_stage_values;
    first_stage_values.reserve(lp.rows.size());
    for (unsigned int r = 0, n = lp.rows.size() ; r < n ; ++r) {
        const double value = evaluate(t_recourse.first_stage[r], t_first_stage);
        first_stage_values.emplace_back(value);
        lp.model.set_ctr_rhs(lp.rows[r], t_recourse.rhs[r] - value);
    }

    ++m_n_recourse_solves;
    parent.manage_sub_solver_tolerances(lp.model.optimizer());
    with_nested_resource_limits(parent, lp.model.optimizer(), [&] { lp.model.optimize(); });
    const auto status = lp.model.get_status();

    Model* solved = &lp.model;
    const std::vector<Ctr>* rows = &lp.rows;
    Cut result;

    if (status == Infeasible || status == InfOrUnbnd) {
        if (!lp.phase_one) {
            make_phase_one(lp);
        }
        auto& phase_one = *lp.phase_one;
        for (unsigned int r = 0, n = lp.rows.size() ; r < n ; ++r) {
            phase_one.set_ctr_rhs(lp.phase_one_rows[r], t_recourse.rhs[r] - first_stage_values[r]);
        }
        ++m_n_recourse_solves;
        parent.manage_sub_solver_tolerances(phase_one.optimizer());
        with_nested_resource_limits(parent, phase_one.optimizer(), [&] { phase_one.optimize(); });
        if (phase_one.get_status() != Optimal) {
            stop(phase_one.get_reason());
            return std::nullopt;
        }
        if (phase_one.get_best_bound() <= parent.get_tol_feasibility()) {
            throw Exception("The second-stage problem of a scenario is unbounded; Benders cuts require a second-stage "
                            "problem that is bounded below.");
        }
        solved = &phase_one;
        rows = &lp.phase_one_rows;
        result.feasibility = true;
    } else if (status == Unbounded) {
        throw Exception("The second-stage problem of a scenario is unbounded; Benders cuts require a second-stage "
                        "problem that is bounded below.");
    } else if (status != Optimal) {
        stop(lp.model.get_reason());
        return std::nullopt;
    }

    // theta >= D + sum_r pi_r t_r (x^ - x) [+ c x]: pi_r = dD / d(rhs_r), and D is the bound of the linear program at
    // x^, which equals the dual objective of pi (with the duals of the bounds) up to the tolerances of the solver.
    t_recourse.last_feasible = !result.feasibility;
    t_recourse.duals.assign(rows->size(), 0.);
    result.constant = solved->get_best_bound();
    for (unsigned int r = 0, n = rows->size() ; r < n ; ++r) {
        const double dual = solved->get_ctr_dual((*rows)[r]);
        t_recourse.duals[r] = dual;
        if (dual == 0.) {
            continue;
        }
        result.constant += dual * first_stage_values[r];
        result.first_stage -= dual * t_recourse.first_stage[r];
    }
    if (!result.feasibility) {
        result.first_stage += t_recourse.first_stage_cost;
    }
    result.value_at_solution = result.constant + evaluate(result.first_stage, t_first_stage);

    return result;
}

void idol::Robust::CCG::BendersCuts::add_cut(const Cut &t_cut) {

    auto& formulation = get_formulation();
    auto& master = formulation.master();

    if (!formulation.has_second_stage_epigraph()) {
        formulation.add_epigraph_to_master();
    }

    LinExpr<Var> lhs = -1. * t_cut.first_stage;
    if (!t_cut.feasibility) {
        lhs += formulation.second_stage_epigraph();
    }
    master.add_ctr(TempCtr(std::move(lhs), GreaterOrEqual, t_cut.constant), t_cut.feasibility ? "benders_feasibility_cut" : "benders_optimality_cut");
    ++m_n_cuts;
}

double idol::Robust::CCG::BendersCuts::master_epigraph_value(const PrimalPoint &t_master_solution) const {
    const auto& formulation = get_formulation();
    if (!formulation.has_second_stage_epigraph() || !formulation.master().has(formulation.second_stage_epigraph())) {
        return -Inf;
    }
    return t_master_solution.get(formulation.second_stage_epigraph());
}

bool idol::Robust::CCG::BendersCuts::is_violated(const Cut &t_cut, const PrimalPoint &t_master_solution) const {
    if (t_cut.feasibility) {
        return t_cut.value_at_solution > get_parent().get_tol_feasibility();
    }
    // The cut value plus the first-stage cost is the value of the scenario at the master solution.
    const double epigraph = master_epigraph_value(t_master_solution);
    if (is_neg_inf(epigraph)) {
        return true;
    }
    const double master_objective = t_master_solution.objective_value();
    return get_parent().is_violating_value(t_cut.value_at_solution + master_objective - epigraph, master_objective);
}

bool idol::Robust::CCG::BendersCuts::is_pooled(const Point<Var> &t_scenario) const {
    const double tolerance = get_parent().get_tol_feasibility();
    for (const auto& recourse : m_pool) {
        if ((recourse->scenario - t_scenario).is_zero(tolerance)) {
            return true;
        }
    }
    return false;
}

std::optional<idol::Robust::CCG::BendersCuts::Cut> idol::Robust::CCG::BendersCuts::separate(unsigned int t_index, const PrimalPoint &t_master_solution) {
    return compute_cut(*m_pool.at(t_index), t_master_solution);
}

std::optional<idol::Robust::CCG::BendersCuts::Cut> idol::Robust::CCG::BendersCuts::separate(const Point<Var> &t_scenario, const PrimalPoint &t_master_solution) {
    // A scenario proposed again reuses its second-stage problem; it is moved to the pool if it is pooled later.
    auto recourse = find(m_pool, t_scenario);
    if (!recourse) {
        recourse = find(m_candidates, t_scenario);
    }
    if (!recourse) {
        recourse = make_recourse(t_scenario);
        m_candidates.emplace_back(recourse);
    }
    return compute_cut(*recourse, t_master_solution);
}

std::optional<bool> idol::Robust::CCG::BendersCuts::add_to_pool(const Point<Var> &t_scenario, const PrimalPoint &t_master_solution) {

    // Already pooled: a new cut at the current solution, only if it is violated.
    if (const auto pooled = find(m_pool, t_scenario)) {
        const auto cut = compute_cut(*pooled, t_master_solution);
        if (!cut) {
            return std::nullopt;
        }
        if (!is_violated(*cut, t_master_solution)) {
            return false;
        }
        add_cut(*cut);
        return true;
    }

    pool(t_scenario);
    const auto cut = compute_cut(*m_pool.back(), t_master_solution);
    if (!cut) {
        return std::nullopt;
    }
    add_cut(*cut);
    return true;
}

void idol::Robust::CCG::BendersCuts::pool(const Point<Var> &t_scenario) {

    if (find(m_pool, t_scenario)) {
        return;
    }

    add_uncertain_first_stage_constraints(t_scenario);
    auto recourse = find(m_candidates, t_scenario);
    if (recourse) {
        m_candidates.erase(std::find(m_candidates.begin(), m_candidates.end(), recourse));
    } else {
        recourse = make_recourse(t_scenario);
    }
    m_pool.emplace_back(recourse);
}

bool idol::Robust::CCG::BendersCuts::has_uncertain_dual_feasible_set() const {

    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();

    for (const auto& ctr : get_formulation().second_stage_constraints()) {
        for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(ctr)) {
            if (bilevel.is_lower(var)) {
                return true;
            }
        }
    }
    for (const auto& [var, coefficient] : robust.uncertain_obj()) {
        if (bilevel.is_lower(var)) {
            return true;
        }
    }
    return false;
}

idol::Robust::CCG::BendersCuts::Cut
idol::Robust::CCG::BendersCuts::cut_at(unsigned int t_index, const Cut &t_cut, const Point<Var> &t_scenario, const PrimalPoint &t_master_solution) const {

    // t_cut reads theta >= beta + sum_r pi_r (b_r(u) - t_r(u) x) [+ c(u) x] at the pooled scenario u, where beta, the
    // part of the dual objective given by the bounds of the second-stage variables, does not depend on u.
    const auto& recourse = *m_pool.at(t_index);

    Cut result;
    result.feasibility = t_cut.feasibility;
    result.constant = t_cut.constant;
    for (unsigned int r = 0, n = recourse.lp->sources.size() ; r < n ; ++r) {
        const double dual = recourse.duals.empty() ? 0. : recourse.duals[r];
        if (dual == 0.) {
            continue;
        }
        auto [first_stage, rhs] = row_at(recourse.lp->sources[r], t_scenario);
        result.constant += dual * (rhs - recourse.rhs[r]);
        result.first_stage -= dual * first_stage;
    }
    if (!result.feasibility) {
        result.first_stage += first_stage_cost_at(t_scenario);
    }
    result.value_at_solution = result.constant + evaluate(result.first_stage, t_master_solution);

    return result;
}

bool idol::Robust::CCG::BendersCuts::add(const Cut &t_cut) {

    const double tolerance = get_parent().get_tol_feasibility();
    for (const auto& cut : m_round_cuts) {
        if (cut.feasibility == t_cut.feasibility
            && is_zero(cut.constant - t_cut.constant, tolerance)
            && (cut.first_stage - t_cut.first_stage).is_zero(tolerance)) {
            return false;
        }
    }

    add_cut(t_cut);
    m_round_cuts.emplace_back(t_cut);
    return true;
}

idol::AffExpr<idol::Var> idol::Robust::CCG::BendersCuts::scenario_objective(unsigned int t_index, const PrimalPoint &t_master_solution) const {

    const auto& recourse = *m_pool.at(t_index);
    const auto& parent = get_formulation().original_model();
    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();

    // sum_r pi_r (b_r(u) - t_r(u) x^) [+ c(u) x^], an affine function of the uncertainty u.
    AffExpr<Var> result;
    for (unsigned int r = 0, n = recourse.lp->sources.size() ; r < n ; ++r) {
        const double dual = recourse.duals.empty() ? 0. : recourse.duals[r];
        if (dual == 0.) {
            continue;
        }
        const auto& ctr = recourse.lp->sources[r];
        double nominal = parent.get_ctr_rhs(ctr);
        for (const auto& [var, coefficient] : parent.get_ctr_row(ctr)) {
            if (bilevel.is_upper(var)) {
                nominal -= coefficient * t_master_solution.get(var);
            }
        }
        result += dual * nominal;
        result += dual * robust.uncertain_rhs(ctr);
        for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(ctr)) {
            if (bilevel.is_upper(var)) {
                result -= (dual * t_master_solution.get(var)) * coefficient;
            }
        }
    }
    if (recourse.last_feasible) {
        for (const auto& [var, coefficient] : robust.uncertain_obj()) {
            if (bilevel.is_upper(var)) {
                result += t_master_solution.get(var) * coefficient;
            }
        }
    }
    return result;
}

void idol::Robust::CCG::BendersCuts::add_initial_scenario(const Point<Var> &t_scenario) {
    if (m_initial_scenarios_as_copies.value_or(true)) {
        add_copy(t_scenario);
        return;
    }
    m_pending_initial_scenarios.emplace_back(t_scenario);
}

void idol::Robust::CCG::BendersCuts::after_initial_scenarios() {

    if (m_pending_initial_scenarios.empty()) {
        return;
    }

    // The master problem over the initial scenarios, with copies, gives a valid lower bound L and a first-stage
    // solution x0. The floor c x + theta >= L bounds the master problem, and the initial scenarios enter the pool
    // with their cut at x0.
    const auto& parent = get_parent();
    idol::CCG::Formulation restricted(get_formulation().original_model(), parent.get_robust_description(), parent.get_bilevel_description());
    restricted.master().use(get_master_optimizer());
    for (const auto& scenario : m_pending_initial_scenarios) {
        restricted.add_scenario_to_master(scenario, true, false);
    }
    auto& restricted_master = restricted.master();
    parent.manage_sub_solver_tolerances(restricted_master.optimizer());
    with_nested_resource_limits(parent, restricted_master.optimizer(), [&] { restricted_master.optimize(); });

    if (restricted_master.get_status() != Optimal) {
        // No bound available: the initial scenarios are added as copies.
        for (const auto& scenario : m_pending_initial_scenarios) {
            add_copy(scenario);
        }
        m_pending_initial_scenarios.clear();
        return;
    }

    PrimalPoint first_stage;
    for (const auto& var : get_formulation().original_model().vars()) {
        if (parent.get_bilevel_description().is_upper(var)) {
            first_stage.set(var, restricted_master.get_var_primal(var));
        }
    }

    auto& formulation = get_formulation();
    if (!formulation.has_second_stage_epigraph()) {
        formulation.add_epigraph_to_master();
    }
    auto& master = formulation.master();
    const auto& objective = master.get_obj_expr().affine();
    master.add_ctr(TempCtr(LinExpr<Var>(objective.linear()), GreaterOrEqual, restricted_master.get_best_bound() - objective.constant()),
                   "benders_initial_floor");

    for (const auto& scenario : m_pending_initial_scenarios) {
        if (!add_to_pool(scenario, first_stage)) {
            break;
        }
    }
    m_pending_initial_scenarios.clear();
}

bool idol::Robust::CCG::BendersCuts::add_scenario(const Point<Var> &t_scenario) {
    ++m_n_separated_scenarios;
    return add_to_pool(t_scenario, get_master_solution()).value_or(false);
}

std::pair<idol::LinExpr<idol::Var>, double> idol::Robust::CCG::BendersCuts::row_at(const Ctr &t_ctr, const Point<Var> &t_scenario) const {

    const auto& parent = get_formulation().original_model();
    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();

    LinExpr<Var> first_stage;
    for (const auto& [var, coefficient] : parent.get_ctr_row(t_ctr)) {
        if (bilevel.is_upper(var)) {
            first_stage += coefficient * var;
        }
    }
    for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(t_ctr)) {
        if (bilevel.is_upper(var)) {
            first_stage += evaluate(coefficient, t_scenario) * var;
        }
    }
    return { std::move(first_stage), parent.get_ctr_rhs(t_ctr) + evaluate(robust.uncertain_rhs(t_ctr), t_scenario) };
}

idol::LinExpr<idol::Var> idol::Robust::CCG::BendersCuts::first_stage_cost_at(const Point<Var> &t_scenario) const {
    LinExpr<Var> result;
    for (const auto& [var, coefficient] : get_parent().get_robust_description().uncertain_obj()) {
        if (get_parent().get_bilevel_description().is_upper(var)) {
            result += evaluate(coefficient, t_scenario) * var;
        }
    }
    return result;
}

void idol::Robust::CCG::BendersCuts::check_mountain_climbing(const Recourse &t_recourse) const {

    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();

    // The dual feasible set must not depend on the uncertainty, so that every dual point gives a valid cut.
    for (const auto& ctr : t_recourse.lp->sources) {
        for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(ctr)) {
            if (bilevel.is_lower(var)) {
                throw Exception("Mountain climbing requires second-stage coefficients that do not depend on the uncertainty.");
            }
        }
    }
    for (const auto& [var, coefficient] : robust.uncertain_obj()) {
        if (bilevel.is_lower(var)) {
            throw Exception("Mountain climbing requires second-stage costs that do not depend on the uncertainty.");
        }
    }
}

idol::QuadExpr<idol::Var>
idol::Robust::CCG::BendersCuts::mountain_climbing_objective(const MountainClimbing &t_problem, const PrimalPoint &t_master_solution) const {

    const auto& parent = get_formulation().original_model();
    const auto& robust = get_parent().get_robust_description();
    const auto& bilevel = get_parent().get_bilevel_description();

    // min -[ sum_r pi_r (b_r(u) - t_r(u) x^) + alpha l + beta u_y + c(u) x^ ]
    QuadExpr<Var> objective;
    for (unsigned int r = 0, n = t_problem.sources.size() ; r < n ; ++r) {
        const auto& ctr = t_problem.sources[r];
        const auto& dual = t_problem.row_duals[r];
        double constant = parent.get_ctr_rhs(ctr);
        for (const auto& [var, coefficient] : parent.get_ctr_row(ctr)) {
            if (bilevel.is_upper(var)) {
                constant -= coefficient * t_master_solution.get(var);
            }
        }
        objective += -constant * dual;
        for (const auto& [uncertainty, coefficient] : robust.uncertain_rhs(ctr)) {
            objective += -coefficient * (dual * uncertainty);
        }
        for (const auto& [var, coefficient] : robust.uncertain_mat_coeffs(ctr)) {
            const double value = t_master_solution.get(var); // a first-stage variable (checked)
            for (const auto& [uncertainty, factor] : coefficient) {
                objective += (factor * value) * (dual * uncertainty);
            }
        }
    }
    for (const auto& [dual, bound] : t_problem.bound_duals) {
        objective += -bound * dual;
    }
    for (const auto& [var, coefficient] : robust.uncertain_obj()) {
        const double value = t_master_solution.get(var);
        for (const auto& [uncertainty, factor] : coefficient) {
            objective += (-factor * value) * uncertainty;
        }
    }
    return objective;
}

idol::Robust::CCG::BendersCuts::MountainClimbing&
idol::Robust::CCG::BendersCuts::mountain_climbing_problem(unsigned int t_index, const PrimalPoint &t_master_solution) {

    auto& recourse = *m_pool.at(t_index);
    ++m_n_mountain_climbing_runs;

    if (recourse.mountain_climbing) {
        // Only the objective (through x^) and the starting duals change.
        auto& problem = *recourse.mountain_climbing;
        problem.model->set_obj_expr(mountain_climbing_objective(problem, t_master_solution));
        for (unsigned int r = 0, n = problem.row_duals.size() ; r < n ; ++r) {
            problem.initial_duals.set(problem.row_duals[r], recourse.duals.empty() ? 0. : recourse.duals[r]);
        }
        return problem;
    }

    check_mountain_climbing(recourse);
    ++m_n_mountain_climbing_problems;

    const auto& formulation = get_formulation();
    const auto& parent = formulation.original_model();
    const auto& robust = get_parent().get_robust_description();

    recourse.mountain_climbing = std::make_unique<MountainClimbing>();
    auto& result = *recourse.mountain_climbing;
    result.model = std::make_unique<Model>(robust.uncertainty_set().copy());
    auto& model = *result.model;
    result.decomposition.emplace(model.env(), "__benders_mountain_climbing", 0);
    const auto& decomposition = *result.decomposition;
    for (const auto& var : model.vars()) {
        result.uncertainty.emplace_back(var);
        result.initial_scenario.set(var, recourse.scenario.get(var));
    }
    result.sources = recourse.lp->sources;

    // Row duals, of the sign of a minimization dual: >= rows: pi >= 0;  <= rows: pi <= 0;  = rows: pi free.
    for (unsigned int r = 0, n = recourse.lp->sources.size() ; r < n ; ++r) {
        const auto& ctr = recourse.lp->sources[r];
        const auto type = parent.get_ctr_type(ctr);
        const double lb = type == GreaterOrEqual ? 0. : -Inf;
        const double ub = type == LessOrEqual ? 0. : Inf;
        const auto dual = model.add_var(lb, ub, Continuous, 0., "__benders_dual_" + ctr.name());
        dual.set(decomposition, 1);
        result.row_duals.emplace_back(dual);
        result.initial_duals.set(dual, recourse.duals.empty() ? 0. : recourse.duals[r]);
    }

    // Dual feasibility: sum_r W_rj pi_r + alpha_j + beta_j = q_j, with alpha_j >= 0 for a finite lower bound and
    // beta_j <= 0 for a finite upper bound, which add alpha_j l_j + beta_j u_j to the dual objective.
    for (const auto& var : formulation.second_stage_variables()) {
        LinExpr<Var> lhs;
        for (unsigned int r = 0, n = recourse.lp->sources.size() ; r < n ; ++r) {
            const double coefficient = parent.get_ctr_row(recourse.lp->sources[r]).get(var);
            if (coefficient != 0.) {
                lhs += coefficient * result.row_duals[r];
            }
        }
        const double lb = parent.get_var_lb(var);
        const double ub = parent.get_var_ub(var);
        if (!is_neg_inf(lb)) {
            const auto alpha = model.add_var(0., Inf, Continuous, 0., "__benders_lb_dual_" + var.name());
            alpha.set(decomposition, 1);
            lhs += alpha;
            result.bound_duals.emplace_back(alpha, lb);
        }
        if (!is_pos_inf(ub)) {
            const auto beta = model.add_var(-Inf, 0., Continuous, 0., "__benders_ub_dual_" + var.name());
            beta.set(decomposition, 1);
            lhs += beta;
            result.bound_duals.emplace_back(beta, ub);
        }
        model.add_ctr(TempCtr(std::move(lhs), Equal, parent.get_var_obj(var)));
    }

    model.set_obj_expr(mountain_climbing_objective(result, t_master_solution));

    return result;
}

idol::Point<idol::Var> idol::Robust::CCG::BendersCuts::scenario_at(const MountainClimbing &t_problem, const PrimalPoint &t_point) const {
    Point<Var> result;
    for (const auto& var : t_problem.uncertainty) {
        result.set(var, t_point.get(var));
    }
    return result;
}

idol::Robust::CCG::BendersCuts::Cut
idol::Robust::CCG::BendersCuts::cut_at(const MountainClimbing &t_problem, const PrimalPoint &t_point, const PrimalPoint &t_master_solution) const {

    const auto scenario = scenario_at(t_problem, t_point);

    // theta >= sum_r pi_r (b_r(u) - t_r(u) x) + alpha l + beta u_y + c(u) x, by weak duality.
    Cut result;
    for (const auto& [dual, bound] : t_problem.bound_duals) {
        result.constant += t_point.get(dual) * bound;
    }
    for (unsigned int r = 0, n = t_problem.sources.size() ; r < n ; ++r) {
        const double dual = t_point.get(t_problem.row_duals[r]);
        if (dual == 0.) {
            continue;
        }
        auto [first_stage, rhs] = row_at(t_problem.sources[r], scenario);
        result.constant += dual * rhs;
        result.first_stage -= dual * first_stage;
    }
    result.first_stage += first_stage_cost_at(scenario);
    result.value_at_solution = result.constant + evaluate(result.first_stage, t_master_solution);
    return result;
}
