//
// Created by henri on 11.12.24.
//
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/Standard.h"
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/RecourseCopies.h"

idol::Robust::ColumnAndConstraintGeneration::ColumnAndConstraintGeneration(const Robust::Description &t_robust_description,
                                                                           const Bilevel::Description &t_bilevel_description)
    : m_robust_description(t_robust_description),
      m_bilevel_description(t_bilevel_description) {

}

idol::Robust::ColumnAndConstraintGeneration::ColumnAndConstraintGeneration(
        const idol::Robust::ColumnAndConstraintGeneration &t_src)
        : OptimizerFactoryWithDefaultParameters<ColumnAndConstraintGeneration>(t_src),
          m_robust_description(t_src.m_robust_description),
          m_bilevel_description(t_src.m_bilevel_description),
          m_initial_scenarios(t_src.m_initial_scenarios),
          m_master_optimizer(t_src.m_master_optimizer ? t_src.m_master_optimizer->clone() : nullptr),
          m_initial_scenario_by_minimization(t_src.m_initial_scenario_by_minimization ? t_src.m_initial_scenario_by_minimization->clone() : nullptr),
          m_initial_scenario_by_maximization(t_src.m_initial_scenario_by_maximization ? t_src.m_initial_scenario_by_maximization->clone() : nullptr),
          m_check_for_repeated_scenarios(t_src.m_check_for_repeated_scenarios),
          m_with_iteration_solution_pool(t_src.m_with_iteration_solution_pool),
          m_master_strategy(t_src.m_master_strategy ? t_src.m_master_strategy->clone() : nullptr),
          m_scenario_strategy(t_src.m_scenario_strategy ? t_src.m_scenario_strategy->clone() : nullptr)
          {

    for (const auto& optimizer : t_src.m_separations) {
        m_separations.emplace_back(optimizer->clone());
    }

}

idol::OptimizerFactory *idol::Robust::ColumnAndConstraintGeneration::clone() const {
    return new ColumnAndConstraintGeneration(*this);
}

idol::Robust::ColumnAndConstraintGeneration &idol::Robust::ColumnAndConstraintGeneration::with_master_optimizer(
        const idol::OptimizerFactory &t_deterministic_optimizer) {

    if (m_master_optimizer) {
        throw Exception("Master optimizer already set");
    }

    m_master_optimizer.reset(t_deterministic_optimizer.clone());

    return *this;
}

idol::Optimizer *idol::Robust::ColumnAndConstraintGeneration::create(const idol::Model &t_model) const {

    if (!m_master_optimizer) {
        throw Exception("Master optimizer not set");
    }

    if (m_separations.empty()) {
        throw Exception("At least separation callback must be set");
    }

    auto* result = new Optimizers::Robust::ColumnAndConstraintGeneration(t_model,
                                                                         m_robust_description,
                                                                         m_bilevel_description,
                                                                         *m_master_optimizer,
                                                                         m_initial_scenarios,
                                                                         m_initial_scenario_by_minimization ? m_initial_scenario_by_minimization->clone() : nullptr,
                                                                         m_initial_scenario_by_maximization ? m_initial_scenario_by_maximization->clone() : nullptr,
                                                                         m_separations,
                                                                         m_check_for_repeated_scenarios.value_or(false),
                                                                         m_with_iteration_solution_pool,
                                                                         m_master_strategy ? *m_master_strategy : static_cast<const CCG::MasterStrategy&>(CCG::Standard()),
                                                                         m_scenario_strategy ? *m_scenario_strategy : static_cast<const CCG::ScenarioStrategy&>(CCG::RecourseCopies())
                                                                         );

    return result;
}

idol::Robust::ColumnAndConstraintGeneration &
idol::Robust::ColumnAndConstraintGeneration::reserve_initial_scenarios(unsigned int t_n) {
    m_initial_scenarios.reserve(t_n);
    return *this;
}

idol::Robust::ColumnAndConstraintGeneration &
idol::Robust::ColumnAndConstraintGeneration::add_initial_scenario(idol::Point<idol::Var> t_scenario) {
    m_initial_scenarios.emplace_back(std::move(t_scenario));
    return *this;
}

idol::Robust::ColumnAndConstraintGeneration &
idol::Robust::ColumnAndConstraintGeneration::with_initial_scenario_by_minimization(const OptimizerFactory& t_optimizer) {

    if (m_initial_scenario_by_minimization) {
        throw Exception("Initial scenario by minimization already set");
    }

    m_initial_scenario_by_minimization.reset(t_optimizer.clone());

    return *this;
}

idol::Robust::ColumnAndConstraintGeneration &
idol::Robust::ColumnAndConstraintGeneration::with_initial_scenario_by_maximization(const OptimizerFactory& t_optimizer) {

    if (m_initial_scenario_by_maximization) {
        throw Exception("Initial scenario by maximization already set");
    }

    m_initial_scenario_by_maximization.reset(t_optimizer.clone());

    return *this;
}

idol::Robust::ColumnAndConstraintGeneration& idol::Robust::ColumnAndConstraintGeneration::add_separation(const Robust::CCG::Separation& t_separation) {

    m_separations.emplace_back(t_separation.clone());

    return *this;
}

idol::Robust::ColumnAndConstraintGeneration &
idol::Robust::ColumnAndConstraintGeneration::with_check_for_repeated_scenarios(bool t_value) {

    if (m_check_for_repeated_scenarios.has_value()) {
        throw Exception("Checking for repeated scenarios has already been configured.");
    }

    m_check_for_repeated_scenarios = t_value;

    return *this;
}

idol::Robust::ColumnAndConstraintGeneration &
idol::Robust::ColumnAndConstraintGeneration::with_iteration_solution_pool(bool t_value) {
    m_with_iteration_solution_pool = t_value;
    return *this;
}

idol::Robust::ColumnAndConstraintGeneration &
idol::Robust::ColumnAndConstraintGeneration::with_master_strategy(const Robust::CCG::MasterStrategy& t_strategy) {

    if (m_master_strategy) {
        throw Exception("The master strategy has already been configured.");
    }

    m_master_strategy.reset(t_strategy.clone());

    return *this;
}

idol::Robust::ColumnAndConstraintGeneration &
idol::Robust::ColumnAndConstraintGeneration::with_scenario_strategy(const Robust::CCG::ScenarioStrategy& t_strategy) {

    if (m_scenario_strategy) {
        throw Exception("The scenario strategy has already been configured.");
    }

    m_scenario_strategy.reset(t_strategy.clone());

    return *this;
}
