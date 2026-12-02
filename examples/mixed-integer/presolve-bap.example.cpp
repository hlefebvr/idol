#include <iostream>
#include <unordered_map>

#include "idol/modeling.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/ArtificialCosts.h"
#include "idol/mixed-integer/optimizers/presolve/StandardScaling.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"

using namespace idol;

int main() {

    /********/
    /* Data */
    /********/

    // The model minimizes -8 x subject to 0 <= x <= 4 and x <= 2.
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);

    /****************/
    /* Build model  */
    /****************/

    Model model(env);

    // The production variable and its capacity row form one Dantzig-Wolfe block.
    const auto production = model.add_var(0., 4., Continuous, -8., "production");
    const auto capacity = model.add_ctr(production <= 2., "capacity");
    production.set(decomposition, 0);
    capacity.set(decomposition, 0);

    /****************************************************/
    /* Define a presolve-aware custom pricing optimizer */
    /****************************************************/

    // Presolve scales continuous variables before branch-and-price invokes this pricer. Use its
    // typed metadata to rebuild the current pricing problem in original coordinates for CPLEX,
    // then return primal values in the scaled coordinates expected by column generation.
    const LambdaOptimizer cplex_pricing([](LambdaContext& t_context) {
        const auto& pricing = t_context.get_model();
        Model original_pricing(pricing.env());
        std::unordered_map<Var, Var> original_variables;

        const auto column_scale = [&pricing](const Var& t_var) {
            if (!pricing.has_presolve_info<Presolvers::StandardScaling>()) return 1.;
            return pricing.presolve_info<Presolvers::StandardScaling>().get_column_scale(t_var);
        };

        // Undo x = D z: original bounds are D times scaled bounds, and original costs are
        // scaled costs divided by D. Missing factors mean that the variable was not scaled.
        for (const auto& var : pricing.vars()) {
            const double scale = column_scale(var);
            original_variables.emplace(var, original_pricing.add_var(
                is_neg_inf(pricing.get_var_lb(var)) ? -Inf : pricing.get_var_lb(var) * scale,
                is_pos_inf(pricing.get_var_ub(var)) ? Inf : pricing.get_var_ub(var) * scale,
                pricing.get_var_type(var),
                pricing.get_var_obj(var) / scale,
                var.name()));
        }

        // Recover the original matrix coefficients while retaining current pricing rows and RHSs.
        for (const auto& ctr : pricing.ctrs()) {
            LinExpr<Var> row;
            for (const auto& [var, coefficient] : pricing.get_ctr_row(ctr)) {
                const double scale = column_scale(var);
                row += (coefficient / scale) * original_variables.at(var);
            }
            original_pricing.add_ctr(std::move(row), pricing.get_ctr_type(ctr),
                                     pricing.get_ctr_rhs(ctr), ctr.name());
        }

        original_pricing.use(Cplex::ContinuousRelaxation());
        original_pricing.optimize();
        if (original_pricing.get_status() != Optimal)
            throw Exception("Custom pricing requires an optimal CPLEX LP solution.");

        // CPLEX returns x; the pricing optimizer must submit z = D^{-1} x.
        PrimalPoint pricing_solution;
        for (const auto& var : pricing.vars()) {
            const double scale = column_scale(var);
            const double value = original_pricing.get_var_primal(original_variables.at(var)) / scale;
            pricing_solution.set(var, value);
            t_context.set_var_primal(var, value);
        }

        const double objective = evaluate(pricing.get_obj_expr(), pricing_solution);
        t_context.set_best_obj(objective);
        t_context.set_best_bound(objective);
        t_context.set_status(Optimal);
    });

    /****************************************/
    /* Configure branch-and-price and solve */
    /****************************************/

    // Use GLPK for the restricted master and the custom CPLEX-backed optimizer for pricing.
    auto column_generation = DantzigWolfeDecomposition(decomposition);
    column_generation.with_master_optimizer(GLPK::ContinuousRelaxation());
    column_generation.with_default_sub_problem_spec(
        DantzigWolfe::SubProblem().add_optimizer(cplex_pricing));
    column_generation.with_infeasibility_strategy(DantzigWolfe::ArtificialCosts());

    // Continuous-column scaling creates the coordinate conversion exercised by the custom pricer.
    auto branch_and_bound = BranchAndBound<DefaultNodeInfo>();
    branch_and_bound.with_node_optimizer(column_generation);
    branch_and_bound.with_node_selection_rule(BestBound());
    branch_and_bound.with_branching_rule(MostInfeasible());
    branch_and_bound.add_presolver(Presolvers::StandardScaling()
                                       .with_row_scaling(false)
                                       .with_column_scaling(true));

    model.use(branch_and_bound);
    model.optimize();
    if (model.get_status() != Optimal)
        throw Exception("Branch-and-price did not solve the production model to optimality.");

    std::cout << "Optimal objective: " << model.get_best_obj() << '\n'
              << "Production: " << model.get_var_primal(production) << '\n';

    return 0;
}
