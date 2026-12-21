#include <catch2/catch_all.hpp>
#include <memory>

#include "idol/modeling.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeWithCGInfo.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/IntegerMaster.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/SubProblem.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"

using namespace idol;

TEST_CASE("IntegerMaster preserves its own iteration limit when cloned", "[integer-master-limits]") {
    Env env;
    Model model(env);
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    x.set(decomposition, 0);
    model.add_ctr(x >= .5);

    auto observed_limit = std::make_shared<unsigned int>(0);
    const LambdaOptimizer integer_solver([observed_limit](LambdaContext& context) {
        *observed_limit = context.get_model().optimizer().get_param_iteration_limit();
        context.set_status(Unknown);
        context.set_reason(IterLimit);
    });

    const auto column_generation = DantzigWolfeDecomposition(decomposition)
        .with_master_optimizer(GLPK::ContinuousRelaxation())
        .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK()));

    model.use(BranchAndBound<NodeWithCGInfo>()
        .with_branching_rule(MostInfeasible())
        .with_node_selection_rule(BestBound())
        .add_callback(Heuristics::IntegerMaster<NodeWithCGInfo>()
            .with_optimizer(integer_solver)
            .with_time_limit(7.)
            .with_iteration_limit(123)) + column_generation);

    model.optimize();
    CHECK(*observed_limit == 123);

    auto tighter_solver = LambdaOptimizer([observed_limit](LambdaContext& context) {
        *observed_limit = context.get_model().optimizer().get_param_iteration_limit();
        context.set_status(Unknown);
        context.set_reason(IterLimit);
    });
    tighter_solver.with_iteration_limit(5);

    *observed_limit = 0;
    model.use(BranchAndBound<NodeWithCGInfo>()
        .with_branching_rule(MostInfeasible())
        .with_node_selection_rule(BestBound())
        .add_callback(Heuristics::IntegerMaster<NodeWithCGInfo>()
            .with_optimizer(tighter_solver)
            .with_time_limit(7.)
            .with_iteration_limit(123)) + column_generation);

    model.optimize();
    CHECK(*observed_limit == 5);
}

TEST_CASE("IntegerMaster keeps its root call separate from its node budget", "[integer-master-limits]") {
    Env env;
    Model model(env);
    Annotation<unsigned int> decomposition(env, "blocks", MasterId);
    const auto x = model.add_vars(Dim<2>(2, 3), 0., 1., Binary, 1., "x");
    for (unsigned int block = 0; block < 2; ++block) {
        for (unsigned int i = 0; i < 3; ++i) {
            x[block][i].set(decomposition, 3 * block + i);
        }
        model.add_ctr(x[block][0] + x[block][1] >= 1.);
        model.add_ctr(x[block][0] + x[block][2] >= 1.);
        model.add_ctr(x[block][1] + x[block][2] >= 1.);
    }

    auto calls = std::make_shared<unsigned int>(0);
    const LambdaOptimizer integer_solver([calls](LambdaContext& context) {
        ++*calls;
        context.set_status(Unknown);
        context.set_reason(IterLimit);
    });
    const auto column_generation = DantzigWolfeDecomposition(decomposition)
        .with_master_optimizer(GLPK::ContinuousRelaxation())
        .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK()));

    model.use(BranchAndBound<NodeWithCGInfo>()
        .with_branching_rule(MostInfeasible())
        .with_node_selection_rule(BestBound())
        .with_iteration_limit(20)
        .with_logs(false)
        .add_callback(Heuristics::IntegerMaster<NodeWithCGInfo>()
            .with_optimizer(integer_solver)
            .with_warmup_time(0.)
            .with_frequency(1)
            .with_node_time_budget_fraction(0.)) + column_generation);
    model.optimize();
    CHECK(*calls == 1);

    *calls = 0;
    model.use(BranchAndBound<NodeWithCGInfo>()
        .with_branching_rule(MostInfeasible())
        .with_node_selection_rule(BestBound())
        .with_iteration_limit(20)
        .with_logs(false)
        .add_callback(Heuristics::IntegerMaster<NodeWithCGInfo>()
            .with_optimizer(integer_solver)
            .with_warmup_time(0.)
            .with_frequency(1)
            .with_node_time_budget_fraction(1.)) + column_generation);
    model.optimize();
    CHECK(*calls > 1);
}
