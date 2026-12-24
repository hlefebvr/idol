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
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/LagrangianCutGeneration.h"
#include "idol/general/optimizers/OptimizerFactoryWithUniversalCallbacks.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/logs/Info.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/PseudoCost.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/DepthFirst.h"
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

    // The node oracle is selected by --separation or inferred from the problem.
    std::string oracle;
    if (!args.separation.empty()) {
        if (args.separation == "CVCCG") { oracle = "critical-value"; }
        else if (args.separation == "DW") { oracle = "dantzig-wolfe"; }
        else if (args.separation == "CG") { oracle = "cut-generation"; }
        else if (args.separation == "LCG") { oracle = "lagrangian-cut-generation"; }
        else { throw idol::Exception("BBBB supports --separation CVCCG, DW, CG, or LCG."); }
    }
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
    if (oracle == "lagrangian-cut-generation" && !binary_uncertainty) {
        std::cerr << "The lagrangian-cut-generation oracle requires binary uncertainty." << std::endl;
        exit(1);
    }
    if (oracle == "lagrangian-cut-generation" && !dynamic_cast<const idol::OptimizerFactoryWithUniversalCallbacks*>(sub_milp_optimizer.get())) {
        std::cerr << "The lagrangian-cut-generation oracle requires a MILP solver with universal callbacks (Cplex, Gurobi, SCIP or GLPK)." << std::endl;
        exit(1);
    }
    if (args.max_min_use_iis && oracle != "dantzig-wolfe" && oracle != "lagrangian-cut-generation") {
        std::cerr << "The --iis option requires the dantzig-wolfe or lagrangian-cut-generation BBBB node oracle." << std::endl;
        exit(1);
    }
    if (args.bbbb_cut_stop != "optimal" && oracle != "lagrangian-cut-generation") {
        std::cerr << "--bbbb-cut-stop " << args.bbbb_cut_stop << " is only available with the lagrangian-cut-generation oracle." << std::endl;
        exit(1);
    }
    if (!args.max_min_branch_diagnostics.empty() && oracle == "cut-generation") {
        std::cerr << "BBBB branch diagnostics currently require the centroid branching rule." << std::endl;
        exit(1);
    }
    if (!args.max_min_branching.empty() && oracle == "cut-generation") {
        std::cerr << "The --bbbb-branching option requires the critical-value or dantzig-wolfe oracle." << std::endl;
        exit(1);
    }
    if (args.max_min_use_iis && !args.max_min_branching.empty() && args.max_min_branching != "centroid") {
        std::cerr << "The --iis option is only available with centroid BBBB branching." << std::endl;
        exit(1);
    }
    if (args.max_min_branching == "meb" || args.max_min_branching == "mdb") {
        for (const auto& var : t_model.vars()) {
            if (bilevel_description.is_upper(var) && t_model.get_var_type(var) != idol::Binary) {
                std::cerr << "Multiway BBBB branching requires binary first-stage decisions." << std::endl;
                exit(1);
            }
        }
    }
    std::cout << "-- BBBB node oracle: " << oracle << "." << std::endl;
    std::cout << "-- BBBB branching: " << (oracle == "cut-generation" ? "convex-combination"
                        : (args.max_min_branching.empty() ? "centroid" : args.max_min_branching))
              << "; node selection: " << (args.max_min_node_selection.empty() ? "best-bound" : args.max_min_node_selection)
              << "." << std::endl;

    auto max_min_relaxation = idol::Robust::MaxMinRelaxation(robust_description, bilevel_description);
    auto branch_and_bound = idol::BranchAndBound<idol::Robust::MaxMin::NodeInfo>();

    if (oracle == "lagrangian-cut-generation") {
        auto node_optimizer = idol::Robust::MaxMin::LagrangianCutGeneration();
        node_optimizer.with_master_optimizer(*sub_milp_optimizer);
        node_optimizer.with_separation_optimizer(*sub_milp_optimizer);
        node_optimizer.with_first_violated_separation(args.bbbb_cut_stop == "first-violated");
        node_optimizer.with_adaptive_copy_penalty(args.bbbb_copy_penalty == "adaptive");
        max_min_relaxation.with_node_optimizer(node_optimizer);
    } else if (oracle == "dantzig-wolfe") {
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
        if (args.max_min_branching == "meb") {
            branch_and_bound.with_branching_rule(idol::Robust::MaxMin::MinimumExclusion()
                .with_diagnostics(args.max_min_branch_diagnostics));
        } else if (args.max_min_branching == "mdb") {
            branch_and_bound.with_branching_rule(idol::Robust::MaxMin::MaximumDiscrimination()
                .with_diagnostics(args.max_min_branch_diagnostics));
        } else {
            branch_and_bound.with_branching_rule(idol::Robust::MaxMin::Centroid()
                .with_iis(args.max_min_use_iis)
                .with_diagnostics(args.max_min_branch_diagnostics));
        }
        if (oracle == "lagrangian-cut-generation") {
            // As Lefebvre, Malaguti and Monaci (2024): the rounding of the branching point at every node.
            branch_and_bound.add_callback(idol::Robust::MaxMin::RoundingHeuristic());
        } else {
            branch_and_bound.add_callback(idol::Robust::MaxMin::ConsensusHeuristic().with_optimizer(*sub_milp_optimizer));
        }
    }

    if (args.max_min_node_selection == "depth-first") {
        branch_and_bound.with_node_selection_rule(idol::DepthFirst());
    } else {
        branch_and_bound.with_node_selection_rule(idol::BestBound());
    }
    branch_and_bound.with_n_threads(args.bbbb_threads);
    branch_and_bound.with_logs(true);
    branch_and_bound.with_logger(idol::Logs::BranchAndBound::Info<idol::Robust::MaxMin::NodeInfo>().with_frequency_in_seconds(0).with_node_logs(false));

    t_model.use(branch_and_bound + max_min_relaxation);

}
