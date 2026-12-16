//
// Created by henri on 16.12.26.
//
// Beers, loaded at run time through its C interface, against an independent formulation of the same LP-LP problems:
// the KKT reformulation with SOS1 complementarity, solved by SCIP, which is exact for LP-LP problems with bounded
// variables.
//
#include <catch2/catch_all.hpp>
#include <random>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/bilevel/optimizers/wrappers/Beers/Beers.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"

using namespace idol;
using Catch::Approx;

namespace {

    Bilevel::KKT reference(const Bilevel::Description& t_description) {
        return Bilevel::KKT(t_description).with_single_level_optimizer(idol::SCIP()).with_sos1_constraints(true);
    }

    // Solves with Beers and with the reference, and checks the statuses and the optimal values; with an optimum, also
    // checks that the point of Beers has the optimal value.
    void check_against_reference(Model& t_model, const Bilevel::Description& t_description) {

        t_model.use(reference(t_description));
        t_model.optimize();
        const auto expected_status = t_model.get_status();
        const double expected_obj = t_model.get_best_obj();

        t_model.use(Bilevel::Beers(t_description));
        t_model.optimize();

        REQUIRE(t_model.get_status() == expected_status);
        if (expected_status != Optimal) {
            return;
        }
        CHECK(t_model.get_best_obj() == Approx(expected_obj).margin(1e-6));
        CHECK(t_model.get_best_bound() <= t_model.get_best_obj() + 1e-6);

        double value = t_model.get_obj_expr().affine().constant();
        for (const auto& var : t_model.vars()) {
            value += t_model.get_obj_expr().affine().linear().get(var) * t_model.get_var_primal(var);
        }
        CHECK(value == Approx(expected_obj).margin(1e-6));
    }

}

TEST_CASE("Beers is available", "[beers]") {
    REQUIRE(Bilevel::Beers::is_available());
    CHECK(!Bilevel::Beers::get_version().empty());
}

// Bard's example (Bard, Practical Bilevel Optimization, 1998): the optimum is -12, at (4, 4).
TEST_CASE("Beers solves Bard's example", "[beers]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto x = model.add_var(0., Inf, Continuous, 1., "x");
    const auto y = model.add_var(0., Inf, Continuous, -4., "y");
    const auto c1 = model.add_ctr(-x - y <= -3.);
    const auto c2 = model.add_ctr(-2 * x + y <= 0.);
    const auto c3 = model.add_ctr(2 * x + y <= 12.);
    const auto c4 = model.add_ctr(3 * x - 2 * y <= 4.);
    description.make_lower_level(y);
    for (const auto& ctr : { c1, c2, c3, c4 }) {
        description.make_lower_level(ctr);
    }
    description.set_lower_level_obj(AffExpr<Var>(y));

    model.use(Bilevel::Beers(description));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_reason() == Proved);
    CHECK(model.get_best_obj() == Approx(-12.));
    CHECK(model.get_best_bound() == Approx(-12.));
    CHECK(model.get_var_primal(x) == Approx(4.));
    CHECK(model.get_var_primal(y) == Approx(4.));

    SECTION("an edit discards the results, and a new solve sees it") {
        // With the leader's constraint x <= 3.5 and the constant 1, the optimum is 1 + 3.5 - 4 * 3.25 = -8.5.
        model.add_ctr(x <= 3.5);
        model.set_obj_const(1.);
        CHECK_THROWS(model.get_var_primal(x));
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(-8.5));
        CHECK(model.get_var_primal(x) == Approx(3.5));
        CHECK(model.get_var_primal(y) == Approx(3.25));
    }

    SECTION("an infeasible problem") {
        // For x >= 5, the follower has no feasible point.
        model.set_var_lb(x, 5.);
        model.optimize();
        CHECK(model.get_status() == Infeasible);
        CHECK(model.get_reason() == Proved);
        CHECK(is_pos_inf(model.get_best_obj()));
        CHECK_THROWS(model.get_var_primal(x));
    }
}

TEST_CASE("Beers handles every constraint type at both levels", "[beers]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto x1 = model.add_var(0., 4., Continuous, -1., "x1");
    const auto x2 = model.add_var(-2., 3., Continuous, 2., "x2");
    const auto y1 = model.add_var(0., 5., Continuous, -3., "y1");
    const auto y2 = model.add_var(-1., 6., Continuous, 1., "y2");
    model.add_ctr(x1 + x2 + y1 >= 1., "leader_ge");
    model.add_ctr(x1 - y2 <= 3., "leader_le");
    const auto f1 = model.add_ctr(y1 + y2 <= 4. + x1, "follower_le");
    const auto f2 = model.add_ctr(y1 - y2 >= -2. - x2, "follower_ge");
    const auto f3 = model.add_ctr(y1 + 2 * y2 + x1 == 5., "follower_eq");
    for (const auto& var : { y1, y2 }) { description.make_lower_level(var); }
    for (const auto& ctr : { f1, f2, f3 }) { description.make_lower_level(ctr); }
    // The leader's variables in the follower's objective are constant for the follower.
    description.set_lower_level_obj(-y1 + y2 + 3 * x1);
    model.set_obj_const(2.);

    check_against_reference(model, description);
}

TEST_CASE("Beers solves a problem without follower variables", "[beers]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto x = model.add_var(0., 10., Continuous, -1., "x");
    model.add_ctr(2 * x <= 7.);

    model.use(Bilevel::Beers(description));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(-3.5));
    CHECK(model.get_var_primal(x) == Approx(3.5));
}

TEST_CASE("Beers rejects problems which are not LP-LP", "[beers]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto x = model.add_var(0., 1., Binary, -1., "x");
    const auto y = model.add_var(0., 1., Continuous, 1., "y");
    const auto row = model.add_ctr(y >= x);
    description.make_lower_level(y);
    description.make_lower_level(row);
    description.set_lower_level_obj(AffExpr<Var>(y));

    model.use(Bilevel::Beers(description));
    CHECK_THROWS_AS(model.optimize(), Exception);

    model.set_var_type(x, Continuous);
    model.set_var_type(y, Integer);
    CHECK_THROWS_AS(model.optimize(), Exception);

    model.set_var_type(y, Continuous);
    model.optimize();
    CHECK(model.get_status() == Optimal);
}

TEST_CASE("Beers rejects a parameter set twice", "[beers]") {
    Env env;
    Bilevel::Description description(env);
    auto beers = Bilevel::Beers(description);
    beers.with_external_param("bilevel_greedy", "off");
    CHECK_THROWS_AS(beers.with_external_param("bilevel_greedy", "on"), Exception);
}

TEST_CASE("Beers reports an unknown option of Beers", "[beers]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    model.add_var(0., 1., Continuous, -1., "x");
    model.use(Bilevel::Beers(description).with_external_param("not_an_option", "1"));
    CHECK_THROWS_AS(model.optimize(), Exception);
}

TEST_CASE("Beers agrees with the KKT reformulation on random LP-LP problems", "[beers]") {

    // Bounded variables and rows satisfied by the origin: every problem has a bilevel feasible point and an optimum.
    const unsigned int seed = GENERATE(range(0u, 20u));
    std::mt19937 engine(seed);
    std::uniform_real_distribution<double> coefficient(-5., 5.);
    std::uniform_real_distribution<double> rhs(0., 10.);
    std::uniform_int_distribution<int> size(1, 4);

    Env env;
    Model model(env);
    Bilevel::Description description(env);

    const int n_leader = size(engine), n_follower = size(engine);
    std::vector<Var> leader, follower;
    for (int j = 0; j < n_leader; ++j) {
        leader.emplace_back(model.add_var(0., 5., Continuous, coefficient(engine), "x" + std::to_string(j)));
    }
    for (int j = 0; j < n_follower; ++j) {
        follower.emplace_back(model.add_var(0., 5., Continuous, coefficient(engine), "y" + std::to_string(j)));
        description.make_lower_level(follower.back());
    }

    const auto random_row = [&]() {
        LinExpr<Var> row;
        for (const auto& var : leader) { row += coefficient(engine) * var; }
        for (const auto& var : follower) { row += coefficient(engine) * var; }
        return row;
    };

    const int n_leader_rows = size(engine) - 1, n_follower_rows = size(engine) + 1;
    for (int i = 0; i < n_leader_rows; ++i) {
        model.add_ctr(random_row() <= rhs(engine));
    }
    for (int i = 0; i < n_follower_rows; ++i) {
        const auto ctr = model.add_ctr(random_row() <= rhs(engine));
        description.make_lower_level(ctr);
    }

    AffExpr<Var> follower_objective;
    for (const auto& var : follower) { follower_objective += coefficient(engine) * var; }
    description.set_lower_level_obj(std::move(follower_objective));

    INFO("seed " << seed);
    check_against_reference(model, description);
}
