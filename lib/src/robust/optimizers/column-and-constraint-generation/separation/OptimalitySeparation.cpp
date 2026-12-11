//
// Created by Henri on 21/01/2026.
//
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"
#include "idol/bilevel/optimizers/MultiplierValidation.h"
#include "idol/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"

idol::Robust::CCG::OptimalitySeparation::OptimalitySeparation(const OptimalitySeparation& t_src)
    : Separation(t_src),
      m_bilevel_optimizer(t_src.m_bilevel_optimizer ? t_src.m_bilevel_optimizer->clone() : nullptr),
      m_deferred_verification(t_src.m_deferred_verification) {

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

    if (m_deferred_verification.value_or(false)) {
        const auto* validation_factory =
            dynamic_cast<const Bilevel::MultiplierValidationFactory*>(m_bilevel_optimizer.get());
        if (!validation_factory || validation_factory->automatic_multiplier_validation_enabled()) {
            throw Exception("Deferred verification requires a bilevel optimizer with automatic multiplier validation disabled.");
        }
    }

    return *this;
}

void idol::Robust::CCG::OptimalitySeparation::operator()() {

    auto [model, description] = build_separation_problem();

    Model* separation_model = &model;
    Bilevel::Description* separation_description = &description;
    if (m_deferred_verification.value_or(false)) {
        m_pending_model = std::make_unique<Model>(std::move(model));
        m_pending_description = std::make_unique<Bilevel::Description>(std::move(description));
        separation_model = m_pending_model.get();
        separation_description = m_pending_description.get();
    } else {
        m_pending_model.reset();
        m_pending_description.reset();
    }

    // Set optimizer
    const auto& formulation = get_formulation();
    if (formulation.is_adjustable_robust_problem()) {
        m_bilevel_optimizer->as<Bilevel::OptimizerInterface>().set_bilevel_description(*separation_description);
        separation_model->use(*m_bilevel_optimizer);
    } else {
        separation_description->set_lower_level_obj(get_bilevel_description().lower_level_obj());
        separation_model->use(Bilevel::PessimisticAsOptimistic(*separation_description) + *m_bilevel_optimizer);
    }

    // Set optimizer parameters
    const auto& parent = get_parent();
    // Optimize
    auto& optimizer = separation_model->optimizer();
    with_nested_resource_limits(parent, optimizer, [&] { separation_model->optimize(); });

    const auto status = separation_model->get_status();
    const auto reason = separation_model->get_reason();
    set_status(status, reason);

    if (status != Feasible && status != Optimal) {
        terminate();
        return;
    }

    if (status == Optimal) {
        if (!m_deferred_verification.value_or(false)) {
            submit_upper_bound(-separation_model->get_best_obj());
        }
    }

    auto scenario = save_primal(get_robust_description().uncertainty_set(), *separation_model);
    if (!m_deferred_verification.value_or(false)) {
        add_scenario(std::move(scenario));
    } else {
        if (!formulation.has_second_stage_epigraph()) {
            throw Exception("Deferred verification requires a second-stage objective epigraph.");
        }
        const double scenario_value = -separation_model->get_best_obj();
        const double master_recourse_value = get_master_solution().get(formulation.second_stage_epigraph());
        if (scenario_value > master_recourse_value + parent.get_tol_optimality()) {
            add_scenario(std::move(scenario));
        }
    }
}

idol::Robust::CCG::OptimalitySeparation&
idol::Robust::CCG::OptimalitySeparation::with_deferred_verification(bool t_value) {
    if (m_deferred_verification) {
        throw Exception("Deferred verification has already been configured.");
    }
    if (t_value && m_bilevel_optimizer) {
        const auto* validation_factory =
            dynamic_cast<const Bilevel::MultiplierValidationFactory*>(m_bilevel_optimizer.get());
        if (!validation_factory || validation_factory->automatic_multiplier_validation_enabled()) {
            throw Exception("Deferred verification requires a bilevel optimizer with automatic multiplier validation disabled.");
        }
    }
    m_deferred_verification = t_value;
    return *this;
}

idol::Robust::CCG::ValidationResult idol::Robust::CCG::OptimalitySeparation::validate() {
    if (!m_deferred_verification.value_or(false)) {
        return ValidationResult::Verified;
    }
    if (!m_pending_model || !m_pending_description) {
        set_status(Unknown, NotSpecified);
        return ValidationResult::Inconclusive;
    }

    auto* validation = dynamic_cast<Bilevel::MultiplierValidationInterface*>(&m_pending_model->optimizer());
    if (!validation) {
        throw Exception("The configured bilevel optimizer does not expose multiplier validation.");
    }

    switch (validation->validate_multiplier()) {
        case Bilevel::MultiplierValidationStatus::Verified:
            return ValidationResult::Verified;
        case Bilevel::MultiplierValidationStatus::Corrected: {
            const auto status = m_pending_model->get_status();
            set_status(status, m_pending_model->get_reason());
            if (status != Optimal && status != Feasible) {
                return ValidationResult::Inconclusive;
            }
            if (status == Optimal) {
                submit_upper_bound(-m_pending_model->get_best_obj());
            }
            const auto& formulation = get_formulation();
            if (!formulation.has_second_stage_epigraph()) {
                throw Exception("Deferred verification requires a second-stage objective epigraph.");
            }
            const double scenario_value = -m_pending_model->get_best_obj();
            const double master_recourse_value =
                get_master_solution().get(formulation.second_stage_epigraph());
            if (scenario_value > master_recourse_value + get_parent().get_tol_optimality()) {
                add_scenario(save_primal(get_robust_description().uncertainty_set(), *m_pending_model));
            }
            return ValidationResult::Corrected;
        }
        case Bilevel::MultiplierValidationStatus::Inconclusive:
            set_status(m_pending_model->get_status(), m_pending_model->get_reason());
            return ValidationResult::Inconclusive;
    }
    return ValidationResult::Inconclusive;
}
