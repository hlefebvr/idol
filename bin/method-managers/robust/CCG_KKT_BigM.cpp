#include "CCG_KKT_BigM.h"

#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "../milp/MILPMethodManager.h"

std::string RobustMethods::CCG_KKT_BigM::description() const {
    return "Column-and-constraint generation with KKT-based separation using user-provided big-M bounds.";
}

std::vector<RobustMethod::Conditions> RobustMethods::CCG_KKT_BigM::conditions() {
    Conditions conditions;
    conditions.requires_two_stage_problem = true;
    conditions.requires_continuous_second_stage = true;
    conditions.requires_decision_independent_uncertainty_set = true;
    conditions.requires_big_M_file = true;
    return { conditions };
}

void RobustMethods::CCG_KKT_BigM::set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const {
    const auto& args = t_manager.args();
    const auto sub_milp_optimizer = MILPMethodManager::get_sub_milp_optimizer(args);

    auto ccg = idol::Robust::ColumnAndConstraintGeneration(t_manager.robust_description(),
                                                           t_manager.bilevel_description());
    ccg.with_initial_scenario_by_maximization(*sub_milp_optimizer);
    ccg.with_master_optimizer(*sub_milp_optimizer);

    auto kkt = idol::Bilevel::KKT();
    kkt.with_single_level_optimizer(*sub_milp_optimizer);
    auto bound_provider = idol::Reformulators::KKT::BoundProviderMap::from_file(args.bound_provider);
    kkt.with_bound_provider(bound_provider);

    if (!args.complete_recourse) {
        auto feasibility_separation = idol::Robust::CCG::FeasibilitySeparation();
        feasibility_separation.with_bilevel_optimizer(kkt);
        feasibility_separation.with_bounds_on_slack_variables(t_manager.stage_analysis().second_stage.all_bounded);
        ccg.add_separation(feasibility_separation);
    }

    auto optimality_separation = idol::Robust::CCG::OptimalitySeparation();
    optimality_separation.with_bilevel_optimizer(kkt);
    ccg.add_separation(optimality_separation);

    t_model.use(ccg);
}
