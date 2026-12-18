//
// Created by henri on 14.12.26.
//
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/ScenarioStrategy.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"

idol::CCG::Formulation &idol::Robust::CCG::ScenarioStrategy::get_formulation() const {
    return *m_parent->m_formulation;
}

void idol::Robust::CCG::ScenarioStrategy::add_copy(const Point<Var> &t_scenario) const {
    m_parent->m_formulation->add_scenario_to_master(t_scenario,
                                                    m_parent->m_with_annotation_for_infeasible_scenario,
                                                    m_parent->m_check_for_repeated_scenarios);
}

const idol::OptimizerFactory &idol::Robust::CCG::ScenarioStrategy::get_master_optimizer() const {
    return *m_parent->m_master_optimizer;
}

const idol::PrimalPoint &idol::Robust::CCG::ScenarioStrategy::get_master_solution() const {
    return m_parent->get_last_master_solution();
}

void idol::Robust::CCG::ScenarioStrategy::stop(SolutionReason t_reason) const {
    m_parent->set_status(m_parent->m_incumbent_solution ? Feasible : Unknown);
    m_parent->set_reason(t_reason == Proved ? NotSpecified : t_reason);
    m_parent->terminate();
}
