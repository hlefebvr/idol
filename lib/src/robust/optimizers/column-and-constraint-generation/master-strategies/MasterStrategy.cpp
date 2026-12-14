//
// Created by henri on 14.12.26.
//
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/MasterStrategy.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/general/optimizers/NestedOptimizer.h"

idol::Model &idol::Robust::CCG::MasterStrategy::get_master() const {
    return m_parent->m_formulation->master();
}

void idol::Robust::CCG::MasterStrategy::solve_master_problem() {
    auto& master = get_master();
    with_nested_resource_limits(get_parent(), master.optimizer(), [&] { master.optimize(); });
}

std::optional<double> idol::Robust::CCG::MasterStrategy::process_master_problem() {
    return get_master().get_best_bound();
}
