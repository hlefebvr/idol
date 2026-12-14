#include <catch2/catch_all.hpp>
#include <algorithm>
#include <memory>
#include <vector>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"

using namespace idol;

namespace {

struct TwoFollowerProblem {
    Model model;
    Bilevel::Description description;
    Var leader;
    Var first_follower;
    Var second_follower;
    std::vector<Ctr> constraints;

    explicit TwoFollowerProblem(Env& t_env)
            : model(t_env),
              description(t_env),
              leader(model.add_var(0., 1., Continuous, 0., "leader")),
              first_follower(model.add_var(0., 2., Continuous, 0., "first_follower")),
              second_follower(model.add_var(0., 2., Continuous, 0., "second_follower")) {
        description.make_upper_level(leader);
        first_follower.set(description.lower_level(), 3U);
        second_follower.set(description.lower_level(), 7U);

        const auto leader_constraint = model.add_ctr(leader + first_follower + second_follower <= 3.,
                                                     "leader_constraint");
        const auto first_constraint = model.add_ctr(first_follower >= 0., "first_follower_constraint");
        const auto second_constraint = model.add_ctr(second_follower >= 0., "second_follower_constraint");

        description.make_upper_level(leader_constraint);
        first_constraint.set(description.lower_level(), 3U);
        second_constraint.set(description.lower_level(), 7U);
        constraints = { leader_constraint, first_constraint, second_constraint };

        model.set_obj_expr(-leader + 4.);
        description.set_lower_level_obj(first_follower + 2. * second_follower + leader + 7.);
    }
};

std::size_t count_strong_duality_constraints(const Model& t_model) {
    const auto is_strong_duality = [](const auto& t_constraint) {
        return t_constraint.name().find("__strong_duality") == 0;
    };
    return static_cast<std::size_t>(std::count_if(t_model.ctrs().begin(),
                                                   t_model.ctrs().end(),
                                                   is_strong_duality))
           + static_cast<std::size_t>(std::count_if(t_model.qctrs().begin(),
                                                    t_model.qctrs().end(),
                                                    is_strong_duality));
}

void check_solution(Model& t_model, const TwoFollowerProblem& t_problem) {
    t_model.use(GLPK());
    t_model.optimize();

    REQUIRE(t_model.get_status() == Optimal);
    CHECK(t_model.get_best_obj() == Catch::Approx(3.));
    CHECK(t_model.get_var_primal(t_problem.leader) == Catch::Approx(1.));
    CHECK(t_model.get_var_primal(t_problem.first_follower) == Catch::Approx(0.));
    CHECK(t_model.get_var_primal(t_problem.second_follower) == Catch::Approx(0.));
}

}

TEST_CASE("StrongDuality disaggregates independent followers and preserves legacy behavior",
          "[strong-duality-multi-follower]") {
    Env env;
    TwoFollowerProblem problem(env);

    auto aggregated = Bilevel::StrongDuality::make_model(problem.model, problem.description);
    auto disaggregated = Bilevel::StrongDuality::make_model(problem.model, problem.description, true);

    CHECK(count_strong_duality_constraints(aggregated) == 1);
    CHECK(count_strong_duality_constraints(disaggregated) == 2);

    for (const auto& var : { problem.leader, problem.first_follower, problem.second_follower }) {
        const auto count = std::count_if(disaggregated.vars().begin(),
                                         disaggregated.vars().end(),
                                         [&](const Var& t_var) { return t_var.id() == var.id(); });
        CHECK(count == 1);
    }
    for (const auto& ctr : problem.constraints) {
        const auto count = std::count_if(disaggregated.ctrs().begin(),
                                         disaggregated.ctrs().end(),
                                         [&](const Ctr& t_ctr) { return t_ctr.id() == ctr.id(); });
        CHECK(count == 1);
    }

    check_solution(aggregated, problem);
    check_solution(disaggregated, problem);
}

TEST_CASE("StrongDuality rejects constraints that couple follower feasible sets",
          "[strong-duality-dependent-followers]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto first_follower = model.add_var(0., 1., Continuous, 0.);
    const auto second_follower = model.add_var(0., 1., Continuous, 0.);
    first_follower.set(description.lower_level(), 1U);
    second_follower.set(description.lower_level(), 2U);
    const auto coupled_constraint = model.add_ctr(first_follower + second_follower <= 1.);
    coupled_constraint.set(description.lower_level(), 1U);
    description.set_lower_level_obj(first_follower + second_follower);

    CHECK_THROWS_WITH(Bilevel::StrongDuality::make_model(model, description, true),
                      "Single-leader multi-follower strong duality does not support lower-level constraints coupling followers.");

    auto factory = Bilevel::StrongDuality(description);
    factory.with_single_level_optimizer(GLPK()).with_single_leader_multi_follower();
    std::unique_ptr<OptimizerFactory> cloned_factory(factory.clone());
    model.use(*cloned_factory);
    CHECK_THROWS_WITH(model.optimize(),
                      "Single-leader multi-follower strong duality does not support lower-level constraints coupling followers.");
}

TEST_CASE("StrongDuality rejects follower objectives coupled across followers",
          "[strong-duality-dependent-followers]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto first_follower = model.add_var(0., 1., Continuous, 0.);
    const auto second_follower = model.add_var(0., 1., Continuous, 0.);
    first_follower.set(description.lower_level(), 1U);
    second_follower.set(description.lower_level(), 2U);
    description.set_lower_level_obj(first_follower * second_follower);

    CHECK_THROWS_WITH(Bilevel::StrongDuality::make_model(model, description, true),
                      "The lower-level objective is not separable across followers.");
}
