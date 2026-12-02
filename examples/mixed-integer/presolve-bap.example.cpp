#include <iostream>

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

struct Result {
    double objective;
    double production;
};

Result solve(const OptimizerFactory& t_pricing_optimizer, bool t_protect_production) {
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Annotation<bool> protected_variables(env, "protected_variables", false);
    Model model(env);
    const auto production = model.add_var(0., 2., Continuous, -8., "production");
    const auto capacity = model.add_ctr(production <= 2., "capacity");
    production.set(decomposition, 0);
    capacity.set(decomposition, 0);
    production.set(protected_variables, t_protect_production);

    const auto column_generation = DantzigWolfeDecomposition(decomposition)
        .with_master_optimizer(GLPK::ContinuousRelaxation())
        .with_default_sub_problem_spec(
            DantzigWolfe::SubProblem().add_optimizer(t_pricing_optimizer))
        .with_infeasibility_strategy(DantzigWolfe::ArtificialCosts());
    auto scaling = Presolvers::StandardScaling().with_column_scaling(true);
    if (t_protect_production) scaling.with_protected_variables(protected_variables);
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(column_generation)
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(scaling));
    model.optimize();
    return { model.get_best_obj(), model.get_var_primal(production) };
}

int main() {
    const auto generic = solve(GLPK::ContinuousRelaxation(), false);

    const LambdaOptimizer specialized_pricing([](LambdaContext& t_context) {
        const auto& pricing = t_context.get_model();
        const auto var = *pricing.vars().begin();
        double scale = 1.;
        if (pricing.has_presolve_info<Presolvers::StandardScaling>()) {
            scale = pricing.presolve_info<Presolvers::StandardScaling>().get_column_scale(var);
        }

        const double original_lb = pricing.get_var_lb(var) * scale;
        const double original_ub = pricing.get_var_ub(var) * scale;
        const double current_original_cost = pricing.get_var_obj(var) / scale;
        const double original_value = current_original_cost < 0. ? original_ub : original_lb;
        const double pricing_value = original_value / scale;
        PrimalPoint point;
        point.set(var, pricing_value);
        const double objective = evaluate(pricing.get_obj_expr(), point);
        t_context.set_var_primal(var, pricing_value);
        t_context.set_best_obj(objective);
        t_context.set_best_bound(objective);
        t_context.set_status(Optimal);
    });

    const auto specialized = solve(specialized_pricing, false);
    const auto protected_specialized = solve(specialized_pricing, true);
    std::cout << "generic: " << generic.objective << ", x=" << generic.production << '\n'
              << "specialized: " << specialized.objective << ", x=" << specialized.production << '\n'
              << "protected: " << protected_specialized.objective << ", x=" << protected_specialized.production << '\n';
}
