#include "SICG_Dual.h"
#include "SICG_Configuration.h"

#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "../milp/MILPMethodManager.h"

std::string RobustMethods::SICG_Dual::description() const {
    return "Semi-infinite constraint generation with cut selection, pool expansion and linearized LP-dual outer separation.";
}

std::vector<RobustMethod::Conditions> RobustMethods::SICG_Dual::conditions() {
    Conditions conditions;
    conditions.requires_two_stage_problem = true;
    conditions.requires_binary_uncertainty = true;
    conditions.requires_continuous_second_stage = true;
    conditions.requires_decision_independent_uncertainty_set = true;
    conditions.requires_no_objective_uncertainty = true;
    conditions.requires_big_M_file = true;
    return { conditions };
}

void RobustMethods::SICG_Dual::set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const {
    const auto& args = t_manager.args();
    const auto sub_milp_optimizer = MILPMethodManager::get_sub_milp_optimizer(args);

    auto ccg = idol::Robust::ColumnAndConstraintGeneration(t_manager.robust_description(),
                                                           t_manager.bilevel_description());
    configure_sicg_pecs(ccg, *sub_milp_optimizer);

    auto dualize = idol::Bilevel::MinMax::Dualize();
    dualize.with_single_level_optimizer(*sub_milp_optimizer);
    auto bound_provider = idol::Reformulators::KKT::BoundProviderMap::from_file(args.bound_provider);
    dualize.with_bound_provider(bound_provider);
    dualize.with_linearization(true);

    if (!args.complete_recourse) {
        auto feasibility = idol::Robust::CCG::FeasibilitySeparation();
        feasibility.with_bilevel_optimizer(dualize);
        feasibility.with_bounds_on_slack_variables(t_manager.stage_analysis().second_stage.all_bounded);
        ccg.add_separation(feasibility);
    }

    auto optimality = idol::Robust::CCG::OptimalitySeparation();
    optimality.with_bilevel_optimizer(dualize);
    ccg.add_separation(optimality);

    t_model.use(ccg);
}
