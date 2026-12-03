#ifndef IDOL_PRESETS_BRANCH_AND_PRICE_H
#define IDOL_PRESETS_BRANCH_AND_PRICE_H

#include <utility>

#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeWithCGInfo.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/Wentges.h"
#include "idol/mixed-integer/optimizers/callbacks/cutting-planes/CglCutCallback.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/IntegerMaster.h"
#include "idol/mixed-integer/optimizers/presolve/OneRowBoundTightening.h"
#include "idol/mixed-integer/optimizers/presolve/StandardScaling.h"

namespace idol::Presets {

/**
 * Recommended branch-and-price configuration.
 *
 * Uses:
 * - MostInfeasible branching
 * - BestBound node selection
 * - One root callback checkpoint after 200 CG iterations or 30 seconds;
 *   disable with without_root_checkpoint()
 * - OneRowBoundTightening followed by StandardScaling (row scaling by default)
 * - Dantzig-Wolfe column generation with adaptive smoothing (Wentges rule)
 * - Cgl cutting planes at each node when idol is compiled with USE_CGL=ON
 *   (Cover, Flow Cover, Zero Half, MIR, Residual Capacity);
 *   gracefully omitted otherwise.
 * - IntegerMaster primal heuristic (solves the master as a MIP over the
 *   currently generated columns) fired every 10 nodes down to depth 30.
 *   Each invocation is capped at 30 s to bound its share of the budget.
 *
 */
inline BranchAndBound<NodeWithCGInfo> BranchAndPrice(
        Annotation<unsigned int> t_decomposition,
        const OptimizerFactory& t_master_optimizer,
        const OptimizerFactory& t_pricing_optimizer) {

    auto column_generation = DantzigWolfeDecomposition(std::move(t_decomposition))
            .with_master_optimizer(t_master_optimizer)
            .with_default_sub_problem_spec(
                    DantzigWolfe::SubProblem().add_optimizer(t_pricing_optimizer));

    auto branch_and_bound = BranchAndBound<NodeWithCGInfo>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .with_root_checkpoint(200, 30.)
            .add_callback(
                    Heuristics::IntegerMaster<NodeWithCGInfo>()
                            .with_optimizer(t_pricing_optimizer)
                            .with_frequency(10)
                            .with_max_depth(30)
                            .with_time_limit(30.)
            )
            .add_presolver(Presolvers::OneRowBoundTightening())
            .add_presolver(Presolvers::StandardScaling());

#ifdef IDOL_USE_CGL
    branch_and_bound.add_callback(CglCutCallback<NodeWithCGInfo>());
#endif

    return branch_and_bound + column_generation;
}

}

#endif // IDOL_PRESETS_BRANCH_AND_PRICE_H
