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
      m_lazy_certification(t_src.m_lazy_certification) {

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
    m_model.reset();
    m_description.reset();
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

    // Set optimizer
    const auto& formulation = get_formulation();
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
    const double violation_threshold = get_master_solution().objective_value() + parent.get_tol_optimality();
    if (m_lazy_certification.value_or(false)) {
        // The separation minimizes minus the robust objective, which includes the first-stage costs; a scenario
        // violates the master when its value exceeds the master objective by more than the tolerance.
        optimizer.set_param_best_obj_stop(-violation_threshold);
    }
    // Optimize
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

    // A scenario is added only if it violates the master solution, so that no existing scenario is repeated.
    const bool has_no_epigraph = formulation.should_have_epigraph_and_epigraph_is_not_in_master();
    if (!has_no_epigraph && -separation_model->get_best_obj() <= violation_threshold) {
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
    m_lazy_certification = t_value;
    return *this;
}
