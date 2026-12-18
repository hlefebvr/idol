#include "SICG_KKT_SOS1.h"
#include "SICG_Configuration.h"

#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "../milp/MILPMethodManager.h"

std::string RobustMethods::SICG_KKT_SOS1::description() const {
    return "Semi-infinite constraint generation with cut selection, pool expansion and KKT/SOS1 outer separation.";
}

std::vector<RobustMethod::Conditions> RobustMethods::SICG_KKT_SOS1::conditions() {
    Conditions conditions;
    conditions.requires_two_stage_problem = true;
    conditions.requires_continuous_second_stage = true;
    conditions.requires_decision_independent_uncertainty_set = true;
    conditions.requires_a_solver_with_sos1 = true;
    return { conditions };
}

void RobustMethods::SICG_KKT_SOS1::set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const {
    const auto& args = t_manager.args();
    MILPAnalysisResult milp_analysis;
    milp_analysis.has_sos_constraints = true;
    const auto sub_milp_optimizer = MILPMethodManager::get_sub_milp_optimizer(args, false, milp_analysis);

    auto ccg = idol::Robust::ColumnAndConstraintGeneration(t_manager.robust_description(),
                                                           t_manager.bilevel_description());
    configure_sicg_pecs(ccg, *sub_milp_optimizer);

    auto kkt = idol::Bilevel::KKT();
    kkt.with_sos1_constraints(true);
    kkt.with_single_level_optimizer(*sub_milp_optimizer);

    if (!args.complete_recourse) {
        auto feasibility = idol::Robust::CCG::FeasibilitySeparation();
        feasibility.with_bilevel_optimizer(kkt);
        feasibility.with_bounds_on_slack_variables(t_manager.stage_analysis().second_stage.all_bounded);
        ccg.add_separation(feasibility);
    }

    auto optimality = idol::Robust::CCG::OptimalitySeparation();
    optimality.with_bilevel_optimizer(kkt);
    ccg.add_separation(optimality);

    t_model.use(ccg);
}
