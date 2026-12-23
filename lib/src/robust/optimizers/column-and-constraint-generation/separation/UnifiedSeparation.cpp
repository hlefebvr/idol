//
// Created by Henri on 21/01/2026.
//
#include "idol/robust/optimizers/column-and-constraint-generation/separation/UnifiedSeparation.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Formulation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"
#include "idol/robust/modeling/deduce_second_stage_bounds.h"
#include <algorithm>

double idol::overestimate(const AffExpr<Var>& t_expr,
                          const std::function<double(const Var&)>& t_get_var_lb,
                          const std::function<double(const Var&)>& t_get_var_ub) {

    double result = t_expr.constant();

    for (const auto& [var, coeff] : t_expr.linear()) {
        if (coeff > 0) {
            const double ub = t_get_var_ub(var);
            if (is_pos_inf(ub)) {
                throw Exception("infinite bound returned for " + var.name());
            }
            result += coeff * ub;
        } else {
            const double lb = t_get_var_lb(var);
            if (is_neg_inf(lb)) {
                throw Exception("infinite bound returned for " + var.name());
            }
            result += coeff * lb;
        }
    }

    return result;
}

double idol::underestimate(const AffExpr<Var>& t_expr,
        const std::function<double(const Var&)>& t_get_var_lb,
        const std::function<double(const Var&)>& t_get_var_ub) {

    double result = t_expr.constant();

    for (const auto& [var, coeff] : t_expr.linear()) {
        if (coeff > 0) {
            result += coeff * t_get_var_lb(var);
        } else {
            result += coeff * t_get_var_ub(var);
        }
    }

    return result;
}

idol::Robust::CCG::UnifiedSeparation::UnifiedSeparation(const UnifiedSeparation& t_src)
    : Separation(t_src),
      m_single_level_optimizer(t_src.m_single_level_optimizer ? t_src.m_single_level_optimizer->clone() : nullptr),
      m_bilevel_optimizer(t_src.m_bilevel_optimizer ? t_src.m_bilevel_optimizer->clone() : nullptr),
      m_with_zero_one_uncertainty_set(t_src.m_with_zero_one_uncertainty_set),
      m_use_intrinsic_bounds(t_src.m_use_intrinsic_bounds),
      m_second_stage_bounds(t_src.m_second_stage_bounds) {

}

void idol::Robust::CCG::UnifiedSeparation::operator()() {

    auto [model, description] = build_separation_problem();
    const auto& ccg = get_parent();
    const auto& formulation = get_formulation();
    const double tol_feasibility = ccg.get_tol_feasibility();

    BoundProvider bound_provider(*this);

    if (m_bilevel_optimizer) {
        std::unique_ptr<OptimizerFactory> factory(m_bilevel_optimizer->clone());
        auto* bilevel = dynamic_cast<Bilevel::OptimizerInterface*>(factory.get());
        if (!bilevel) { throw Exception("Unified separation requires a bilevel optimizer factory."); }
        bilevel->set_bilevel_description(description);
        if (m_use_intrinsic_bounds) {
            if (auto* kkt = dynamic_cast<Bilevel::KKT*>(factory.get())) {
                kkt->with_bound_provider(bound_provider);
            } else if (auto* dual = dynamic_cast<Bilevel::MinMax::Dualize*>(factory.get())) {
                dual->with_bound_provider(bound_provider);
            } else if (auto* sd = dynamic_cast<Bilevel::StrongDuality*>(factory.get())) {
                sd->with_binary_product_linearization(bound_provider);
            } else {
                throw Exception("The selected unified reformulation cannot use intrinsic Big-M bounds.");
            }
        }
        model.use(*factory);
    } else if (!m_with_zero_one_uncertainty_set.value_or(false)) {
        if (!m_single_level_optimizer) { throw Exception("Unified separation requires an optimizer."); }
        auto kkt = idol::Bilevel::KKT(description);
        kkt.with_bound_provider(bound_provider);
        kkt.with_single_level_optimizer(*m_single_level_optimizer);
        kkt.with_kleinart_cuts(true);
        model.use(kkt);
    } else {
        if (!m_single_level_optimizer) { throw Exception("Unified separation requires an optimizer."); }
        auto dualize = idol::Bilevel::MinMax::Dualize(description);
        dualize.with_bound_provider(bound_provider);
        dualize.with_single_level_optimizer(*m_single_level_optimizer);
        model.use(dualize);
    }
    ccg.manage_sub_solver_tolerances(model.optimizer());
    with_nested_resource_limits(ccg, model.optimizer(), [&] { model.optimize(); });

    const auto status = model.get_status();
    const auto reason = model.get_reason();
    set_status(status, reason);

    if (status != Feasible && status != Optimal) {
        terminate();
        return;
    }

    // The penalized value is a violation measure, not the true worst-case recourse cost.
    // Zero slacks at one maximizing scenario do not make its value a valid robust upper bound.
    // When the global violation is zero, every scenario admits recourse satisfying the
    // epigraph, and the master solution itself is a certified incumbent.
    // A positive tolerance on this penalized objective cannot be converted into a
    // bound on the true recourse cost without a bound on the repair cost of slacks.
    if (status == Optimal && m_slack_for_objective && model.get_best_bound() >= 0.) {
        submit_upper_bound(get_master_solution().objective_value());
    }

    if (formulation.should_have_epigraph_and_epigraph_is_not_in_master() || model.get_best_obj() < -tol_feasibility) {

        auto scenario = save_primal(get_robust_description().uncertainty_set(), model);
        add_scenario(std::move(scenario));

        return;
    }

}

idol::Robust::CCG::UnifiedSeparation&
idol::Robust::CCG::UnifiedSeparation::with_bilevel_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_bilevel_optimizer || m_single_level_optimizer) {
        throw Exception("A unified separation optimizer has already been set.");
    }
    if (!dynamic_cast<const Bilevel::OptimizerInterface*>(&t_optimizer)) {
        throw Exception("Unified separation requires a bilevel optimizer factory.");
    }
    m_bilevel_optimizer.reset(t_optimizer.clone());
    return *this;
}

idol::Robust::CCG::UnifiedSeparation&
idol::Robust::CCG::UnifiedSeparation::with_intrinsic_bounds(bool t_value) {
    m_use_intrinsic_bounds = t_value;
    return *this;
}

idol::Robust::CCG::UnifiedSeparation& idol::Robust::CCG::UnifiedSeparation::with_single_level_optimizer(const OptimizerFactory& t_optimizer) {

    if (m_single_level_optimizer || m_bilevel_optimizer) {
        throw Exception("A bilevel optimizer has already been set.");
    }

    m_single_level_optimizer.reset(t_optimizer.clone());

    return *this;
}

idol::Robust::CCG::UnifiedSeparation& idol::Robust::CCG::UnifiedSeparation::with_binary_uncertainty_set(bool t_value) {

    if (m_with_zero_one_uncertainty_set) {
        throw Exception("Zero-one uncertainty set has already been configured.");
    }

    m_with_zero_one_uncertainty_set = t_value;

    return *this;
}

std::pair<idol::Model, idol::Bilevel::Description>
idol::Robust::CCG::UnifiedSeparation::build_separation_problem() {

    if (get_robust_description().uncertainty_set().qctrs().size() > 0 ||
        get_robust_description().uncertainty_set().sosctrs().size() > 0) {
        throw Exception("UnifiedSeparation does not copy quadratic or SOS uncertainty-set constraints.");
    }
    if (!get_robust_description().uncertain_obj().empty()) {
        throw Exception("UnifiedSeparation does not support uncertain objective coefficients.");
    }
    if (get_formulation().original_model().get_obj_expr().has_quadratic()) {
        throw Exception("UnifiedSeparation does not support quadratic objectives.");
    }

    m_slack_for_objective.reset();
    m_slack_for_constraints.clear();
    m_M = 1.;
    m_kappa = 0.;

    auto& original_model = get_parent().parent();
    const auto& formulation = get_formulation();
    const auto& robust_description = get_robust_description();
    const auto& bilevel_description = get_bilevel_description();
    const auto& uncertainty_set = robust_description.uncertainty_set();
    const auto& master_solution = get_master_solution();

    Bilevel::Description result_description(uncertainty_set.env());
    Model result_model = uncertainty_set.copy();
    for (const auto& var : uncertainty_set.vars()) {
        result_model.set_var_type(var, uncertainty_var_type(uncertainty_set.get_var_type(var)));
    }
    result_model.set_obj_expr(QuadExpr<>());

    if (formulation.has_second_stage_epigraph()) {
        const double x_0 = master_solution.get(formulation.second_stage_epigraph());
        // This scales the violation objective only. Certification below uses a zero global
        // violation and does not assume this coefficient makes the penalty exact.
        m_M = std::max(1., std::abs(x_0));
    }

    // With intrinsic bounds, a second-stage variable without bound receives the one deduced for the master solution, so
    // that its slacks are bounded; it is penalized as the original bounds: every feasible recourse is dominated by one
    // that satisfies it, so that the violation is zero if and only if it is zero without it.
    m_second_stage_bounds.reset();
    if (uses_intrinsic_bounds()) {
        m_second_stage_bounds.emplace();
        for (const auto& bound : deduce_second_stage_bounds(original_model, robust_description, bilevel_description, &master_solution)) {
            m_second_stage_bounds->emplace(bound.var.id(), std::make_pair(bound.lb, bound.ub));
        }
    }

    // Add second-stage variables
    for (const auto& var : formulation.second_stage_variables()) {

        const auto [lb, ub] = second_stage_bounds(var);
        const auto type = original_model.get_var_type(var);

        assert(type == Continuous);

        result_model.add(var, TempVar(-Inf, Inf, Continuous, 0, LinExpr<Ctr>()));
        result_description.make_lower_level(var);

        if (!is_neg_inf(lb)) {
            const auto slack = result_model.add_var(0, Inf, Continuous, -m_M, "__slack__lb_" + var.name());
            const auto c = result_model.add_ctr(var + slack >= lb, "__lb_" + var.name());
            result_description.make_lower_level(slack);
            result_description.make_lower_level(c);
            m_slack_for_constraints.emplace_back(slack);
        }

        if (!is_pos_inf(ub)) {
            const auto slack = result_model.add_var(0, Inf, Continuous, -m_M, "__slack__ub_" + var.name());
            const auto c = result_model.add_ctr(-var + slack >= -ub, "__ub_" + var.name());
            result_description.make_lower_level(slack);
            result_description.make_lower_level(c);
            m_slack_for_constraints.emplace_back(slack);
        }

    }

    // Add second-stage constraints
    for (const auto& ctr : formulation.second_stage_constraints()) {

        const auto type = original_model.get_ctr_type(ctr);
        const auto& row = original_model.get_ctr_row(ctr);
        double rhs = original_model.get_ctr_rhs(ctr);

        LinExpr<Var> new_row;
        for (const auto& [var, coeff] : row) {
            if (bilevel_description.is_upper(var)) {
                rhs -= coeff * master_solution.get(var);
                continue;
            }
            new_row += coeff * var;
        }

        for (const auto& [var, coeff] : robust_description.uncertain_rhs(ctr)) {
            new_row -= coeff * var;
        }

        for (const auto& [var, coeff] : robust_description.uncertain_mat_coeffs(ctr)) {
            if (bilevel_description.is_lower(var)) {
                throw Exception("Uncertain matrix coefficients cannot be handled.");
            }
            new_row += master_solution.get(var) * coeff;
        }

        if (type == GreaterOrEqual || type == Equal) {
            const auto slack = result_model.add_var(0, Inf, Continuous, -m_M, "__slack_" + ctr.name() + "_ge");
            const auto c = result_model.add_ctr(new_row + slack >= rhs, ctr.name() + "_ge");
            result_description.make_lower_level(c);
            result_description.make_lower_level(slack);
            m_slack_for_constraints.emplace_back(slack);
        }

        if (type == LessOrEqual || type == Equal) {
            const auto slack = result_model.add_var(0, Inf, Continuous, -m_M, "__slack_" + ctr.name() + "_le");
            const auto c = result_model.add_ctr(-new_row + slack >= -rhs, ctr.name() + "_le");
            result_description.make_lower_level(c);
            result_description.make_lower_level(slack);
            m_slack_for_constraints.emplace_back(slack);
        }

    }

    if (formulation.has_second_stage_epigraph()) {
        LinExpr<Var> objective;
        for (const auto& [var, coeff] : original_model.get_obj_expr().affine().linear()) {
            if (bilevel_description.is_lower(var)) {
                objective += coeff * var;
            }
        }
        const double x_0 = master_solution.get(formulation.second_stage_epigraph());
        const auto slack = result_model.add_var(0, Inf, Continuous, -1, "__slack_objective");
        const auto c = result_model.add_ctr(-objective + slack >= -x_0, "__objective");
        result_description.make_lower_level(c);
        result_description.make_lower_level(slack);
        m_slack_for_objective = slack;
    }

    result_description.set_lower_level_obj(-result_model.get_obj_expr());

    if (m_use_intrinsic_bounds || !m_bilevel_optimizer) {
        compute_kappa(result_model, result_description);
    }

    return {
        std::move(result_model),
        std::move(result_description)
    };
}

void idol::Robust::CCG::UnifiedSeparation::compute_kappa(const Model& t_separation_model, const Bilevel::Description& t_separation_bilevel_description) {

    const auto& original_model = get_parent().parent();
    const auto& master_solution = get_master_solution();
    const auto& formulation = get_formulation();
    //const auto& bilevel_description = get_bilevel_description();
    const auto& robust_description = get_robust_description();
    const auto& uncertainty_set = robust_description.uncertainty_set();

    const auto get_var_lb = [&](const Var& t_var) { return uncertainty_set.get_var_lb(t_var); };
    const auto get_var_ub = [&](const Var& t_var) { return uncertainty_set.get_var_ub(t_var); };

    m_kappa = 0;

    // Constraints
    for (const auto& ctr : t_separation_model.ctrs()) {

        if (uncertainty_set.has(ctr)) {
            continue;
        }

        const auto& lhs = t_separation_model.get_ctr_row(ctr);
        const auto rhs = t_separation_model.get_ctr_rhs(ctr);

        assert(t_separation_model.get_ctr_type(ctr) == GreaterOrEqual);

        AffExpr<Var> ctr_expr_without_second_stage_variables = rhs;
        for (const auto& [var, coeff] : lhs) {
            if (uncertainty_set.has(var)) {
                ctr_expr_without_second_stage_variables -= coeff * var;
                continue;
            }
            assert(t_separation_bilevel_description.is_lower(var));
        }

        m_kappa += std::max(0., overestimate(ctr_expr_without_second_stage_variables, get_var_lb, get_var_ub));
    }

    // Variable bounds
    for (const auto& var : formulation.second_stage_variables()) {
        const auto [lb, ub] = second_stage_bounds(var);
        m_kappa += std::max(0., lb);
        m_kappa += std::max(0., -ub);
    }

    m_kappa *= m_M;

    // Objective constraint
    if (formulation.has_second_stage_epigraph()) {
        m_kappa += std::max(0., -master_solution.get(formulation.second_stage_epigraph()));
    }

}

idol::Robust::CCG::UnifiedSeparation::BoundProvider::BoundProvider(const UnifiedSeparation& t_parent) : m_parent(t_parent) {

}

std::pair<double, double> idol::Robust::CCG::UnifiedSeparation::second_stage_bounds(const Var& t_var) const {
    // A deduced bound replaces only a missing one.
    const auto& original_model = get_parent().parent();
    double lb = original_model.get_var_lb(t_var), ub = original_model.get_var_ub(t_var);
    if (m_second_stage_bounds) {
        if (const auto it = m_second_stage_bounds->find(t_var.id()); it != m_second_stage_bounds->end()) {
            if (is_neg_inf(lb)) { lb = it->second.first; }
            if (is_pos_inf(ub)) { ub = it->second.second; }
        }
    }
    return { lb, ub };
}

double idol::Robust::CCG::UnifiedSeparation::BoundProvider::get_var_lb(const Var& t_var) {
    const auto& original_model = m_parent.get_parent().parent();
    if (original_model.has(t_var)) {
        return m_parent.second_stage_bounds(t_var).first - m_parent.m_kappa / m_parent.m_M;
    }
    return Reformulators::KKT::BoundProvider::get_var_lb(t_var);
}

double idol::Robust::CCG::UnifiedSeparation::BoundProvider::get_var_ub(const Var& t_var) {
    const auto& original_model = m_parent.get_parent().parent();
    if (original_model.has(t_var)) {
        return m_parent.second_stage_bounds(t_var).second + m_parent.m_kappa / m_parent.m_M;
    }
    if (m_parent.m_slack_for_objective && t_var.id() == m_parent.m_slack_for_objective->id()) {
        return m_parent.m_kappa;
    }
    if (std::any_of(m_parent.m_slack_for_constraints.begin(), m_parent.m_slack_for_constraints.end(),
                    [&](const Var& t_slack) { return t_slack.id() == t_var.id(); })) {
        return m_parent.m_kappa / m_parent.m_M;
    }
    return Reformulators::KKT::BoundProvider::get_var_ub(t_var);
}

double idol::Robust::CCG::UnifiedSeparation::BoundProvider::get_ctr_dual_lb(const Ctr& t_ctr) {
    return -m_parent.m_M;
}

double idol::Robust::CCG::UnifiedSeparation::BoundProvider::get_ctr_dual_ub(const Ctr& t_ctr) {
    return m_parent.m_M;
}

double idol::Robust::CCG::UnifiedSeparation::BoundProvider::get_ctr_slack_lb(const Ctr& t_ctr) {
    throw Exception("UnifiedSeparation::BoundProvider::get_ctr_slack_lb was called.");
}

double idol::Robust::CCG::UnifiedSeparation::BoundProvider::get_ctr_slack_ub(const Ctr& t_ctr) {
    const auto& model = this->model();
    const double rhs = model.get_ctr_rhs(t_ctr);
    assert(model.get_ctr_type(t_ctr) == GreaterOrEqual);
    auto row = model.get_ctr_row(t_ctr);
    double result = overestimate(row - rhs,
        [this](const Var& t_x) { return this->get_var_lb(t_x); },
        [this](const Var& t_x) { return this->get_var_ub(t_x); }
        );
    return result;
}

double idol::Robust::CCG::UnifiedSeparation::BoundProvider::get_var_ub_dual_lb(const Var& t_var) {
    throw Exception("UnifiedSeparation::BoundProvider::get_var_ub_dual_lb was called.");
}

double idol::Robust::CCG::UnifiedSeparation::BoundProvider::get_var_lb_dual_ub(const Var& t_var) {
    if (m_parent.m_slack_for_objective && t_var.id() == m_parent.m_slack_for_objective->id()) {
        return 1;
    }
    if (std::any_of(m_parent.m_slack_for_constraints.begin(), m_parent.m_slack_for_constraints.end(),
                    [&](const Var& t_slack) { return t_slack.id() == t_var.id(); })) {
        return m_parent.m_M;
    }
    throw Exception("No intrinsic dual bound is known for variable " + t_var.name());
}
