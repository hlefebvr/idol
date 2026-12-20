#ifndef IDOL_SICG_CONFIGURATION_H
#define IDOL_SICG_CONFIGURATION_H

#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/BendersSeparation.h"

namespace RobustMethods {

inline void configure_sicg_pecs(idol::Robust::ColumnAndConstraintGeneration& t_ccg,
                                const idol::OptimizerFactory& t_sub_optimizer,
                                bool t_mountain_climbing = false) {
    t_ccg.with_master_optimizer(t_sub_optimizer);
    t_ccg.with_initial_scenario_by_maximization(t_sub_optimizer);
    t_ccg.with_scenario_strategy(idol::Robust::CCG::BendersCuts().with_optimizer(t_sub_optimizer));
    auto benders = idol::Robust::CCG::BendersSeparation();
    benders.with_cut_selection(true).with_pool_expansion(true);
    if (t_mountain_climbing) { benders.with_mountain_climbing(true); }
    t_ccg.add_separation(benders);
}

}

#endif // IDOL_SICG_CONFIGURATION_H
