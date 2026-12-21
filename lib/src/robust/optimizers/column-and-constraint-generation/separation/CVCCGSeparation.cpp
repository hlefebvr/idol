#include "idol/robust/optimizers/column-and-constraint-generation/separation/CVCCGSeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/Optimizers_MaxMinRelaxation.h"
#include "idol/robust/optimizers/critical-value-column-and-constraint-generation/CriticalValueColumnAndConstraintGeneration.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include <cmath>

idol::Robust::CCG::CVCCGSeparation::CVCCGSeparation(const CVCCGSeparation& t_src)
    : Separation(t_src),
      m_master_optimizer(t_src.m_master_optimizer ? t_src.m_master_optimizer->clone() : nullptr),
      m_deterministic_optimizer(t_src.m_deterministic_optimizer ? t_src.m_deterministic_optimizer->clone() : nullptr) {}

idol::Robust::CCG::CVCCGSeparation&
idol::Robust::CCG::CVCCGSeparation::with_master_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_master_optimizer) { throw Exception("CVCCG master optimizer is already set."); }
    m_master_optimizer.reset(t_optimizer.clone());
    return *this;
}

idol::Robust::CCG::CVCCGSeparation&
idol::Robust::CCG::CVCCGSeparation::with_deterministic_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_deterministic_optimizer) { throw Exception("CVCCG deterministic optimizer is already set."); }
    m_deterministic_optimizer.reset(t_optimizer.clone());
    return *this;
}

void idol::Robust::CCG::CVCCGSeparation::operator()() {
    if (!m_master_optimizer || !m_deterministic_optimizer) {
        throw Exception("CVCCG separation requires master and deterministic optimizers.");
    }
    const auto& original = get_parent().parent();
    if (get_robust_description().uncertain_mat_coeffs().size() > 0) {
        throw Exception("CVCCG separation does not support uncertain matrix coefficients.");
    }

    Model fixed = original.copy();
    fixed.unuse();
    for (const auto& var : original.vars()) {
        if (!get_bilevel_description().is_upper(var)) { continue; }
        if (original.get_var_type(var) == Continuous) {
            throw Exception("CVCCG separation requires integer first-stage decisions.");
        }
        const double raw_value = get_master_solution().get(var);
        const double value = std::round(raw_value);
        if (std::abs(raw_value - value) > get_parent().get_tol_integer()) {
            throw Exception("CVCCG separation received a nonintegral first-stage decision.");
        }
        fixed.set_var_lb(var, value);
        fixed.set_var_ub(var, value);
    }

    auto cvccg = idol::Robust::CriticalValueColumnAndConstraintGeneration();
    cvccg.with_master_optimizer(*m_master_optimizer);
    cvccg.with_deterministic_optimizer(*m_deterministic_optimizer);
    auto maxmin = idol::Robust::MaxMinRelaxation(get_robust_description(), get_bilevel_description());
    maxmin.with_node_optimizer(cvccg);
    fixed.use(maxmin);
    auto& optimizer = fixed.optimizer();
    get_parent().manage_sub_solver_tolerances(optimizer);
    with_nested_resource_limits(get_parent(), optimizer, [&] { fixed.optimize(); });

    set_status(fixed.get_status(), fixed.get_reason());
    if (fixed.get_status() == Infeasible) {
        throw Exception("CVCCG found infeasible recourse; complete recourse was required.");
    }
    // At fixed x, the max-min relaxation equals the original worst-case value.
    // Its upper bound certifies the outer CCG incumbent; its lower bound comes from a concrete scenario.
    const double upper = fixed.get_best_obj();
    if (!is_pos_inf(upper) && !is_neg_inf(upper)) { submit_upper_bound(upper); }
    const double lower = fixed.get_best_bound();
    if (!is_pos_inf(lower) && !is_neg_inf(lower) &&
        get_parent().is_violating_value(lower, get_master_solution().objective_value())) {
        add_scenario(optimizer.as<idol::Optimizers::Robust::MaxMinRelaxation>().worst_case_scenario());
    }
}
