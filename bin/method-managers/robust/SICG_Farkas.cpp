#include "SICG_Farkas.h"
#include "SICG_Configuration.h"

#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/UnifiedSeparation.h"
#include "../milp/MILPMethodManager.h"

std::string RobustMethods::SICG_Farkas::description() const {
    return "Semi-infinite constraint generation with cut selection, pool expansion and Farkas-based outer separation.";
}

std::vector<RobustMethod::Conditions> RobustMethods::SICG_Farkas::conditions() {
    Conditions binary;
    binary.requires_two_stage_problem = true;
    binary.requires_binary_uncertainty = true;
    binary.requires_continuous_second_stage = true;
    binary.requires_decision_independent_uncertainty_set = true;
    binary.requires_no_objective_uncertainty = true;

    return { binary };
}

void RobustMethods::SICG_Farkas::set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const {
    const auto& args = t_manager.args();
    const auto sub_milp_optimizer = MILPMethodManager::get_sub_milp_optimizer(args);

    auto ccg = idol::Robust::ColumnAndConstraintGeneration(t_manager.robust_description(),
                                                           t_manager.bilevel_description());
    configure_sicg_pecs(ccg, *sub_milp_optimizer);

    auto farkas = idol::Robust::CCG::UnifiedSeparation();
    farkas.with_single_level_optimizer(*sub_milp_optimizer);
    farkas.with_binary_uncertainty_set(true);
    ccg.add_separation(farkas);

    t_model.use(ccg);
}
