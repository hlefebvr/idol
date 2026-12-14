#include <catch2/catch_all.hpp>

#include "idol/modeling.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"

using namespace idol;

namespace {

// Root: fractional x = 0.5 with bound 0. Child x = 0: integral, value 10. Child x = 1: integral, value 1.
// The optimum is therefore 1.
LambdaOptimizer scripted_nodes(const Var& t_x) {
    return LambdaOptimizer([t_x](LambdaContext& t_context) {
        const auto& model = t_context.get_model();
        const double lb = model.get_var_lb(t_x);
        const double ub = model.get_var_ub(t_x);
        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
        if (ub - lb > .5) {
            t_context.set_best_obj(0.);
            t_context.set_best_bound(0.);
            t_context.set_var_primal(t_x, .5);
        } else if (ub < .5) {
            t_context.set_best_obj(10.);
            t_context.set_best_bound(10.);
            t_context.set_var_primal(t_x, 0.);
        } else {
            t_context.set_best_obj(1.);
            t_context.set_best_bound(1.);
            t_context.set_var_primal(t_x, 1.);
        }
    });
}

}

TEST_CASE("The objective stop ends branch-and-bound without a fabricated bound", "[stop-parameters]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0., "x");

    model.use(BranchAndBound<>()
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .with_best_obj_stop(10.) + scripted_nodes(x));
    model.optimize();

    CHECK(model.get_status() == Feasible);
    CHECK(model.get_reason() == ObjLimit);
    CHECK(model.get_best_bound() <= model.get_best_obj());
    CHECK(model.get_best_bound() <= 1.);
}

TEST_CASE("The bound stop prunes without reporting it as an objective", "[stop-parameters]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0., "x");

    model.use(BranchAndBound<>()
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .with_best_bound_stop(.5) + scripted_nodes(x));
    model.optimize();

    // Both integral children have value at least 0.5, so the tree is pruned without an incumbent.
    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == ObjLimit);
    CHECK(is_pos_inf(model.get_best_obj()));
    CHECK(model.get_best_bound() == Catch::Approx(.5));
}

TEST_CASE("Unreached stops do not change the branch-and-bound proof", "[stop-parameters]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0., "x");

    model.use(BranchAndBound<>()
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .with_best_obj_stop(.5)
                      .with_best_bound_stop(20.) + scripted_nodes(x));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_reason() == Proved);
    CHECK(model.get_best_obj() == Catch::Approx(1.));
    CHECK(model.get_best_bound() == Catch::Approx(1.));
    CHECK(model.get_var_primal(x) == Catch::Approx(1.));
}
