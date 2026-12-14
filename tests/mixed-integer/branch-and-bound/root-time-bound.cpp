#include <catch2/catch_all.hpp>

#include "idol/modeling.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"

using namespace idol;

TEST_CASE("Root time limit retains a certified relaxation bound", "[root-time-bound]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    model.add_ctr(x >= .5);

    const LambdaOptimizer node_optimizer([x](LambdaContext& context) {
        context.set_status(Feasible);
        context.set_reason(TimeLimit);
        context.set_best_obj(.5);
        context.set_best_bound(0.);
        context.set_var_primal(x, .5);
    });

    model.use(BranchAndBound<>()
        .with_branching_rule(MostInfeasible())
        .with_node_selection_rule(BestBound()) + node_optimizer);
    model.optimize();

    CHECK(model.get_reason() == TimeLimit);
    CHECK(model.get_best_bound() == Catch::Approx(0.));
}
