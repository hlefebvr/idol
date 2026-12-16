//
// Created by Henri on 26/05/2026.
//
#include "BBBB.h"
#include "../milp/MILPMethodManager.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinBranching.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/logs/Info.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/PseudoCost.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/IntegerMaster.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/RENS.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/SimpleRounding.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/Optimizers_MaxMinRelaxation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/critical-value-column-and-constraint-generation/CriticalValueColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/critical-value-column-and-constraint-generation/Optimizers_CriticalValueColumnAndConstraintGeneration.h"

std::string RobustMethods::BBBB::description() const {
    return "Bilevel-based branch-and-bound.";
}

std::vector<RobustMethod::Conditions> RobustMethods::BBBB::conditions() {

    std::vector<Conditions> result;

    {
        Conditions conditions;
        conditions.requires_two_stage_problem = true;
        conditions.requires_decision_independent_uncertainty_set = true;
        conditions.requires_objective_uncertainty_only = true;
        conditions.requires_continuous_uncertainty_set = true;

        result.emplace_back(conditions);
    }

    {
        Conditions conditions;
        conditions.requires_two_stage_problem = true;
        conditions.requires_decision_independent_uncertainty_set = true;
        conditions.requires_binary_uncertainty = true;

        result.emplace_back(conditions);
    }

    return result;
}

void RobustMethods::BBBB::set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const {

    const auto& bilevel_description = t_manager.bilevel_description();
    const auto& robust_description = t_manager.robust_description();
    const auto& args = t_manager.args();
    const auto& uncertainty = t_manager.uncertainty_analysis();

    const auto sub_milp_optimizer = MILPMethodManager::get_sub_milp_optimizer(args);

    // Objective uncertainty with a continuous uncertainty set (Kurtz et al.): the master problem of the node optimizer
    // is continuous, and the duals of its cuts give the convex combination to branch on.
    const bool objective_uncertainty_only = !uncertainty.has_rhs_uncertainty && !uncertainty.has_matrix_uncertainty;
    const bool continuous_uncertainty = !uncertainty.has_binary && !uncertainty.has_general_integer;
    const bool branch_on_convex_combination = objective_uncertainty_only && continuous_uncertainty;

    auto node_optimizer = idol::Robust::CriticalValueColumnAndConstraintGeneration();
    node_optimizer.with_master_optimizer(*sub_milp_optimizer);
    node_optimizer.with_deterministic_optimizer(*sub_milp_optimizer);

    auto max_min_relaxation = idol::Robust::MaxMinRelaxation(robust_description, bilevel_description);
    max_min_relaxation.with_node_optimizer(node_optimizer);

    auto branch_and_bound = idol::BranchAndBound<idol::Robust::MaxMin::NodeInfo>();
    if (branch_on_convex_combination) {
        branch_and_bound.with_branching_rule(idol::Robust::MaxMin::ConvexCombination());
    } else {
        branch_and_bound.with_branching_rule(idol::Robust::MaxMin::Centroid());
    }
    branch_and_bound.with_node_selection_rule(idol::BestBound());
    branch_and_bound.with_logs(true);
    branch_and_bound.with_logger(idol::Logs::BranchAndBound::Info<idol::Robust::MaxMin::NodeInfo>().with_frequency_in_seconds(0).with_node_logs(false));

    t_model.use(branch_and_bound + max_min_relaxation);

}
