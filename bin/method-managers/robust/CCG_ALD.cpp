//
// Created by Henri on 14/12/2026.
//

#include "CCG_ALD.h"
#include "../../BoundProvider.h"
#include "../milp/MILPMethodManager.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/InexactMaster.h"

std::string RobustMethods::CCG_ALD::description() const {
    std::string result = "Column-and-constraint generation with separation by an augmented Lagrangian dual and a nested CCG";
    switch (m_certification) {
        case Certification::Systematic: result += "; systematic penalty certification"; break;
        case Certification::Lazy: result += "; lazy penalty certification"; break;
        case Certification::Deferred: result += "; deferred penalty certification"; break;
    }
    return result + "; see Subramanyam (2022) [https://doi.org/10.1007/s11081-021-09703-1] and "
                    "Lefebvre and Subramanyam (2025) [https://arxiv.org/abs/2411.04307].";
}

std::vector<RobustMethod::Conditions> RobustMethods::CCG_ALD::conditions() {

    std::vector<Conditions> result;

    {
        Conditions conditions;
        conditions.requires_two_stage_problem = true;
        conditions.requires_binary_uncertainty = true;
        conditions.requires_decision_independent_uncertainty_set = true;
        conditions.requires_a_solver_with_sos1 = true;

        result.emplace_back(conditions);
    }

    return result;
}

void RobustMethods::CCG_ALD::set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const {

    const auto& robust_description = t_manager.robust_description();
    const auto& bilevel_description = t_manager.bilevel_description();
    const auto& stage_analysis = t_manager.stage_analysis();
    const auto& args = t_manager.args();

    // The penalty is verified with SOS1 constraints.
    MILPAnalysisResult milp_analysis;
    milp_analysis.has_sos_constraints = true;

    const auto sub_milp_optimizer = MILPMethodManager::get_sub_milp_optimizer(args, false, milp_analysis);

    auto ccg = idol::Robust::ColumnAndConstraintGeneration(robust_description, bilevel_description);
    ccg.with_initial_scenario_by_maximization(*sub_milp_optimizer);
    ccg.with_master_optimizer(*sub_milp_optimizer);
    if (args.inexact == "on") {
        ccg.with_master_strategy(idol::Robust::CCG::InexactMaster());
    }

    // Feasibility is ensured by the feasibility separation or by complete recourse, so the follower check is not needed.
    auto ald = idol::Bilevel::MinMax::AugmentedLagrangian();
    ald.with_master_optimizer(*sub_milp_optimizer);
    ald.with_sub_problem_optimizer(*sub_milp_optimizer);
    ald.with_verification_optimizer(*sub_milp_optimizer);
    ald.with_follower_feasibility_check(false);
    if (!args.bound_provider.empty()) {
        ald.with_exact_penalty(read_certified_exact_penalty(args.bound_provider));
    }
    if (m_certification == Certification::Deferred) {
        ald.with_penalty_verification(false);
    }

    // The penalty is verified only when no violated scenario exists (Lefebvre and Subramanyam, 2025).
    if (!args.complete_recourse) {
        std::cout << "-- The problem is not known to have complete recourse, adding feasibility separation (use the --complete-recourse flag otherwise)." << std::endl;
        auto feasibility_separation = idol::Robust::CCG::FeasibilitySeparation();
        feasibility_separation.with_bilevel_optimizer(ald);
        feasibility_separation.with_bounds_on_slack_variables(stage_analysis.second_stage.all_bounded);
        if (m_certification != Certification::Systematic) {
            feasibility_separation.with_lazy_certification(true);
        }

        ccg.add_separation(feasibility_separation);
    }

    auto optimality_separation = idol::Robust::CCG::OptimalitySeparation();
    optimality_separation.with_bilevel_optimizer(ald);
    if (m_certification == Certification::Lazy) {
        optimality_separation.with_lazy_certification(true);
    } else if (m_certification == Certification::Deferred) {
        optimality_separation.with_deferred_certification(true);
    }

    ccg.add_separation(optimality_separation);

    t_model.use(ccg);
}
