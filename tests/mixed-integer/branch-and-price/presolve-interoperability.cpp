#include <catch2/catch_all.hpp>

#include "idol/modeling.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/ArtificialCosts.h"
#include "idol/mixed-integer/optimizers/presolve/StandardScaling.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"

using namespace idol;

TEST_CASE("Presolve metadata reaches a LambdaOptimizer pricing model", "[presolve][lambda-pricing]") {
    const bool protect_pricing_variable = GENERATE(false, true);
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Annotation<bool> protected_variables(env, "protected_variables", false);
    Model model(env);
    const auto x = model.add_var(0., 2., Continuous, -8., "production");
    const auto capacity = model.add_ctr(x <= 2., "capacity");
    x.set(decomposition, 0);
    capacity.set(decomposition, 0);
    x.set(protected_variables, protect_pricing_variable);

    const auto observed_nonidentity_scale = std::make_shared<bool>(false);
    const LambdaOptimizer pricing([observed_nonidentity_scale](LambdaContext& context) {
        const auto& pricing_model = context.get_model();
        REQUIRE(pricing_model.has_presolve_info<Presolvers::StandardScaling>());
        const auto pricing_var = *pricing_model.vars().begin();
        const auto& info = pricing_model.presolve_info<Presolvers::StandardScaling>();
        const double scale = info.get_column_scale(pricing_var);
        *observed_nonidentity_scale = scale != 1.;

        const double original_lb = pricing_model.get_var_lb(pricing_var) * scale;
        const double original_ub = pricing_model.get_var_ub(pricing_var) * scale;
        const double scaled_cost = pricing_model.get_var_obj(pricing_var);
        const double original_cost = scaled_cost / scale;
        const double original_value = original_cost < 0. ? original_ub : original_lb;
        const double scaled_value = original_value / scale;
        PrimalPoint point;
        point.set(pricing_var, scaled_value);
        const double objective = evaluate(pricing_model.get_obj_expr(), point);
        context.set_var_primal(pricing_var, scaled_value);
        context.set_best_obj(objective);
        context.set_best_bound(objective);
        context.set_status(Optimal);
    });

    const auto column_generation = DantzigWolfeDecomposition(decomposition)
        .with_master_optimizer(GLPK::ContinuousRelaxation())
        .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(pricing))
        .with_infeasibility_strategy(DantzigWolfe::ArtificialCosts());
    auto scaling = Presolvers::StandardScaling().with_column_scaling(true);
    if (protect_pricing_variable) scaling.with_protected_variables(protected_variables);
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(column_generation)
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(scaling));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(*observed_nonidentity_scale == !protect_pricing_variable);
    CHECK(model.get_best_obj() == Catch::Approx(-16.));
    CHECK(model.get_var_primal(x) == Catch::Approx(2.));
    CHECK(x.get(decomposition) == 0);
    CHECK(capacity.get(decomposition) == 0);
}
