//
// Created by Henri on 26/05/2026.
//
#include "BBBB.h"
#include "../milp/MILPMethodManager.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinBranching.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinHeuristics.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/DantzigWolfe.h"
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

    const bool objective_uncertainty_only = !uncertainty.has_rhs_uncertainty && !uncertainty.has_matrix_uncertainty;
    const bool continuous_uncertainty = !uncertainty.has_binary && !uncertainty.has_general_integer;
    const bool binary_uncertainty = !uncertainty.has_continuous && !uncertainty.has_general_integer;

    // The node oracle: given (--oracle), or chosen from the problem.
    std::string oracle = args.max_min_oracle;
    if (oracle.empty()) {
        if (objective_uncertainty_only && continuous_uncertainty) {
            oracle = "cut-generation";
        } else if (binary_uncertainty) {
            oracle = "dantzig-wolfe";
        } else {
            oracle = "critical-value";
        }
    }

    if (oracle == "cut-generation" && !(objective_uncertainty_only && continuous_uncertainty)) {
        std::cerr << "The cut-generation oracle requires objective uncertainty with a continuous uncertainty set." << std::endl;
        exit(1);
    }
    if (oracle == "dantzig-wolfe" && !binary_uncertainty) {
        std::cerr << "The dantzig-wolfe oracle requires binary uncertainty." << std::endl;
        exit(1);
    }
    if (args.max_min_use_iis && oracle != "dantzig-wolfe") {
        std::cerr << "The --iis option requires the dantzig-wolfe BBBB node oracle." << std::endl;
        exit(1);
    }
    std::cout << "-- BBBB node oracle: " << oracle << "." << std::endl;

    auto max_min_relaxation = idol::Robust::MaxMinRelaxation(robust_description, bilevel_description);
    auto branch_and_bound = idol::BranchAndBound<idol::Robust::MaxMin::NodeInfo>();

    if (oracle == "dantzig-wolfe") {
        auto node_optimizer = idol::Robust::MaxMin::DantzigWolfe();
        node_optimizer.with_master_optimizer(*sub_milp_optimizer);
        node_optimizer.with_sub_problem_optimizer(*sub_milp_optimizer);
        max_min_relaxation.with_node_optimizer(node_optimizer);
    } else {
        auto node_optimizer = idol::Robust::CriticalValueColumnAndConstraintGeneration();
        node_optimizer.with_master_optimizer(*sub_milp_optimizer);
        node_optimizer.with_deterministic_optimizer(*sub_milp_optimizer);
        max_min_relaxation.with_node_optimizer(node_optimizer);
    }

    if (oracle == "cut-generation") {
        // The duals of the cuts give the convex combination to branch on (Kurtz et al.); the first-stage decisions of
        // the cuts are robust feasible.
        branch_and_bound.with_branching_rule(idol::Robust::MaxMin::ConvexCombination());
        branch_and_bound.add_callback(idol::Robust::MaxMin::FixedFirstStageHeuristic());
    } else {
        branch_and_bound.with_branching_rule(idol::Robust::MaxMin::Centroid().with_iis(args.max_min_use_iis));
        branch_and_bound.add_callback(idol::Robust::MaxMin::ConsensusHeuristic().with_optimizer(*sub_milp_optimizer));
    }

    branch_and_bound.with_node_selection_rule(idol::BestBound());
    branch_and_bound.with_logs(true);
    branch_and_bound.with_logger(idol::Logs::BranchAndBound::Info<idol::Robust::MaxMin::NodeInfo>().with_frequency_in_seconds(0).with_node_logs(false));

    t_model.use(branch_and_bound + max_min_relaxation);

}
