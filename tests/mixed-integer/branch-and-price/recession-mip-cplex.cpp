#include <catch2/catch_all.hpp>
#include <cmath>
#include <memory>

#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/Optimizers_DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/FarkasPricing.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/ArtificialCosts.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"

using namespace idol;
using namespace Catch::literals;

TEST_CASE("CPLEX mixed-integer pricing constructs a recession ray", "[ray][milp-ray]") {
    // min x, x >= 1, x in X = {x integer, x >= 0} has optimum 1.
    // For a sufficiently large linking dual, pricing is unbounded along d = 1.
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Model model(env);
    const auto x = model.add_var(0., Inf, Integer, 1., "x");
    const auto y = model.add_var(0., 1., Binary, 0., "y");
    x.set(decomposition, 0);
    y.set(decomposition, 0);
    const auto local = model.add_ctr(y == 1., "local");
    local.set(decomposition, 0);
    const auto linking = model.add_ctr(x >= 1., "linking");

    model.use(DantzigWolfeDecomposition(decomposition)
                  .with_master_optimizer(Cplex::ContinuousRelaxation())
                  .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(Cplex()))
                  .with_infeasibility_strategy(DantzigWolfe::FarkasPricing()));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 1._a);
    CHECK(model.get_var_primal(x) == 1._a);
    CHECK(model.get_var_primal(y) == 1._a);

    const auto& formulation = model.optimizer().as<Optimizers::DantzigWolfeDecomposition>().formulation();
    bool found_ray = false;
    for (const auto& [alpha, generator] : formulation.present_generators(0)) {
        if (generator.status() != Unbounded) { continue; }
        found_ray = true;
        CHECK(generator.get(x) >= 1._a);
        CHECK(generator.get(y) == 0._a);
        CHECK(formulation.master().get_mat_coeff(linking, alpha) == generator.get(x));
        for (const auto& ctr : formulation.master().ctrs()) {
            if (ctr.id() != linking.id()) {
                CHECK(formulation.master().get_mat_coeff(ctr, alpha) == 0._a);
            }
        }
    }
    CHECK(found_ray);

    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 1._a);
    CHECK(model.get_var_primal(x) == 1._a);
}

TEST_CASE("CPLEX mixed-integer pricing reconstructs an unbounded original ray", "[ray][milp-ray]") {
    // min -x, x in X = {x integer, x >= 0} is unbounded along d = 1.
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Model model(env);
    const auto x = model.add_var(0., Inf, Integer, -1., "x");
    x.set(decomposition, 0);

    model.use(DantzigWolfeDecomposition(decomposition)
                  .with_master_optimizer(Cplex::ContinuousRelaxation())
                  .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(Cplex()))
                  .with_infeasibility_strategy(DantzigWolfe::FarkasPricing()));
    model.optimize();

    REQUIRE(model.get_status() == Unbounded);
    CHECK(model.get_var_ray(x) > 0.);
    CHECK(-model.get_var_ray(x) < 0.);
}

TEST_CASE("CPLEX mixed-integer recession pricing works with artificial costs", "[ray][milp-ray]") {
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Model model(env);
    const auto x = model.add_var(0., Inf, Integer, 1., "x");
    x.set(decomposition, 0);
    model.add_ctr(x >= 1.);

    model.use(DantzigWolfeDecomposition(decomposition)
                  .with_master_optimizer(Cplex::ContinuousRelaxation())
                  .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(Cplex()))
                  .with_infeasibility_strategy(DantzigWolfe::ArtificialCosts()));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 1._a);
    CHECK(model.get_var_primal(x) == 1._a);

    const auto& formulation = model.optimizer().as<Optimizers::DantzigWolfeDecomposition>().formulation();
    bool found_ray = false;
    for (const auto& [alpha, generator] : formulation.present_generators(0)) {
        found_ray |= generator.status() == Unbounded;
    }
    CHECK(found_ray);
}

TEST_CASE("CPLEX constructs a negative integer recession direction", "[ray][milp-ray]") {
    // min x, x in X = {x integer, x <= 0} is unbounded along d = -1.
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Model model(env);
    const auto x = model.add_var(-Inf, 0., Integer, 1., "x");
    x.set(decomposition, 0);

    model.use(DantzigWolfeDecomposition(decomposition)
                  .with_master_optimizer(Cplex::ContinuousRelaxation())
                  .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(Cplex()))
                  .with_infeasibility_strategy(DantzigWolfe::FarkasPricing()));
    model.optimize();

    REQUIRE(model.get_status() == Unbounded);
    CHECK(model.get_var_ray(x) < 0.);
}

TEST_CASE("A dedicated ray optimizer overrides the pricing optimizer", "[ray][milp-ray]") {
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Model model(env);
    const auto x = model.add_var(0., Inf, Integer, 1., "x");
    x.set(decomposition, 0);
    model.add_ctr(x >= 1.);

    auto ray_calls = std::make_shared<unsigned int>(0);
    const LambdaOptimizer ray_optimizer([ray_calls, x](LambdaContext& context) {
        const auto& recession = context.get_model();
        if (recession.ctrs().size() != 1) {
            throw Exception("Expected the directional improvement constraint.");
        }
        ++*ray_calls;

        const auto constraint = *recession.ctrs().begin();
        const double coefficient = recession.get_mat_coeff(constraint, x);
        if (coefficient >= 0.) {
            throw Exception("Expected a negative directional pricing coefficient.");
        }
        context.set_var_primal(x, std::ceil(1. / -coefficient));
        context.set_best_obj(0.);
        context.set_best_bound(0.);
        context.set_status(Optimal);
        context.set_reason(Proved);
    });

    auto specification = DantzigWolfe::SubProblem();
    specification.add_optimizer(Cplex()).with_ray_optimizer(ray_optimizer);
    CHECK_THROWS(specification.with_ray_optimizer(Cplex()));
    const auto copied_specification = specification;
    CHECK(copied_specification.ray_optimizer() != specification.ray_optimizer());

    model.use(DantzigWolfeDecomposition(decomposition)
                  .with_master_optimizer(Cplex::ContinuousRelaxation())
                  .with_default_sub_problem_spec(std::move(specification))
                  .with_infeasibility_strategy(DantzigWolfe::FarkasPricing()));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 1._a);
    CHECK(model.get_var_primal(x) == 1._a);
    CHECK(*ray_calls > 0);
}
