//
// Created by Henri on 21/01/2026.
//
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"
#include "idol/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"

idol::Robust::CCG::OptimalitySeparation::OptimalitySeparation(const OptimalitySeparation& t_src)
    : Separation(t_src),
      m_bilevel_optimizer(t_src.m_bilevel_optimizer ? t_src.m_bilevel_optimizer->clone() : nullptr),
      m_lazy_certification(t_src.m_lazy_certification),
      m_deferred_certification(t_src.m_deferred_certification) {

}

idol::Robust::CCG::OptimalitySeparation& idol::Robust::CCG::OptimalitySeparation::with_bilevel_optimizer(const OptimizerFactory& t_optimizer) {

    if (m_bilevel_optimizer) {
        throw Exception("A bilevel optimizer has already been set.");
    }

    m_bilevel_optimizer.reset(t_optimizer.clone());

    if (!dynamic_cast<idol::Bilevel::OptimizerInterface*>(m_bilevel_optimizer.get())) {
        std::cout << "WARNING: the bilevel optimizer you have provided does not implement the bilevel interface. "
                     "We are assuming you know what you are doing. If this is not intended, "
                     "you most likely are doing something wrong."
        << std::endl;
    }

    return *this;
}

void idol::Robust::CCG::OptimalitySeparation::initialize() {
    m_best_context.reset();
    m_best_estimate = Inf;
    m_model.reset();
    m_description.reset();
}

idol::Robust::CCG::Separation::Certification idol::Robust::CCG::OptimalitySeparation::certify_best_estimate() {

    if (!m_best_context) {
        throw Exception("No estimate to certify.");
    }

    const auto certificate = m_best_context->certify(get_parent());

    // What the certification learned is used by the live bilevel optimizer for the next separations.
    if (m_model) {
        if (auto* interface = dynamic_cast<Bilevel::DeferredCertificationInterface*>(&m_model->optimizer())) {
            interface->update_from_certification(*m_best_context);
        }
    }

    Certification result;
    result.status = certificate.status;
    result.reason = certificate.reason;
    // The bilevel problem minimizes minus the robust value: minus its certified lower bound is a certified upper bound.
    if (!is_neg_inf(certificate.best_bound) && !is_pos_inf(certificate.best_bound)) {
        result.upper_bound = -certificate.best_bound;
        m_best_estimate = *result.upper_bound;
    }

    return result;
}

void idol::Robust::CCG::OptimalitySeparation::update_separation_problem(const Model& t_model, const Bilevel::Description& t_description) {

    // The separation problem always has the same variables and constraints; only data depending on the
    // first-stage decision changes.
    for (const auto& ctr : m_model->ctrs()) {

        const double rhs = t_model.get_ctr_rhs(ctr);
        if (rhs != m_model->get_ctr_rhs(ctr)) {
            m_model->set_ctr_rhs(ctr, rhs);
        }

        const LinExpr<Var> old_row = m_model->get_ctr_row(ctr);
        const auto& new_row = t_model.get_ctr_row(ctr);
        for (const auto& [var, coefficient] : new_row) {
            if (old_row.get(var) != coefficient) {
                m_model->set_mat_coeff(ctr, var, coefficient);
            }
        }
        for (const auto& [var, coefficient] : old_row) {
            if (new_row.get(var) == 0.) {
                m_model->set_mat_coeff(ctr, var, 0.);
            }
        }

    }

    m_model->set_obj_expr(t_model.get_obj_expr());
    m_description->set_lower_level_obj(t_description.lower_level_obj());

}

void idol::Robust::CCG::OptimalitySeparation::operator()() {

    auto [model, description] = build_separation_problem();

    const bool deferred = m_deferred_certification.value_or(false);

    // Set optimizer
    const auto& formulation = get_formulation();
    if (deferred && !formulation.is_adjustable_robust_problem()) {
        throw Exception("Deferred certification is only available for adjustable robust problems.");
    }
    Model* separation_model = &model;
    if (formulation.is_adjustable_robust_problem()) {
        if (!m_model) {
            m_model = std::make_unique<Model>(std::move(model));
            m_description = std::make_unique<Bilevel::Description>(std::move(description));
            m_bilevel_optimizer->as<Bilevel::OptimizerInterface>().set_bilevel_description(*m_description);
            m_model->use(*m_bilevel_optimizer);
        } else {
            update_separation_problem(model, description);
        }
        separation_model = m_model.get();
    } else {
        description.set_lower_level_obj(get_bilevel_description().lower_level_obj());
        model.use(Bilevel::PessimisticAsOptimistic(description) + *m_bilevel_optimizer);
    }

    // Set optimizer parameters
    const auto& parent = get_parent();
    auto& optimizer = separation_model->optimizer();
    const double master_objective = get_master_solution().objective_value();
    if (m_lazy_certification.value_or(false)) {
        // The separation minimizes minus the robust objective, which includes the first-stage costs; it may stop at
        // the first scenario whose value is large enough to be added.
        optimizer.set_param_best_obj_stop(-parent.violation_threshold(master_objective));
    }
    // Optimize
    parent.manage_sub_solver_tolerances(optimizer);
    with_nested_resource_limits(parent, optimizer, [&] { separation_model->optimize(); });

    const auto status = separation_model->get_status();
    const auto reason = separation_model->get_reason();
    set_status(status, reason);

    // The separation minimizes minus the worst-case value: minus its lower bound is a certified upper bound on the
    // robust value of the first-stage decision, whatever the status.
    const double bound = separation_model->get_best_bound();
    if (!is_neg_inf(bound) && !is_pos_inf(bound)) {
        submit_upper_bound(-bound);
    }

    if (status != Feasible && status != Optimal) {
        terminate();
        return;
    }

    // Deferred certification: the estimate is not a bound, and is only submitted as such; the context of the best
    // estimate of the run is kept for its later certification.
    if (deferred) {
        auto* interface = dynamic_cast<Bilevel::DeferredCertificationInterface*>(&optimizer);
        if (!interface) {
            throw Exception("Deferred certification requires a bilevel optimizer implementing Bilevel::DeferredCertificationInterface.");
        }
        if (interface->has_estimated_bound()) {
            const double estimate = -interface->get_estimated_bound();
            submit_estimated_upper_bound(estimate);
            if (estimate < m_best_estimate) {
                m_best_estimate = estimate;
                m_best_context = interface->save_certification_context();
            }
        }
    }

    // A scenario is added only if it violates the master solution without closing the gap, so that no existing
    // scenario is repeated.
    const bool has_no_epigraph = formulation.should_have_epigraph_and_epigraph_is_not_in_master();
    if (!has_no_epigraph && !parent.is_violating_value(-separation_model->get_best_obj(), master_objective)) {
        return;
    }

    auto scenario = save_primal(get_robust_description().uncertainty_set(), *separation_model);
    add_scenario(std::move(scenario));
}

idol::Robust::CCG::OptimalitySeparation&
idol::Robust::CCG::OptimalitySeparation::with_lazy_certification(bool t_value) {
    if (m_lazy_certification) {
        throw Exception("Lazy certification has already been configured.");
    }
    if (t_value && m_deferred_certification.value_or(false)) {
        throw Exception("Lazy and deferred certification are mutually exclusive.");
    }
    m_lazy_certification = t_value;
    return *this;
}

idol::Robust::CCG::OptimalitySeparation&
idol::Robust::CCG::OptimalitySeparation::with_deferred_certification(bool t_value) {
    if (m_deferred_certification) {
        throw Exception("Deferred certification has already been configured.");
    }
    if (t_value && m_lazy_certification.value_or(false)) {
        throw Exception("Lazy and deferred certification are mutually exclusive.");
    }
    m_deferred_certification = t_value;
    return *this;
}
