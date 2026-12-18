//
// Created by henri on 16.12.26.
//
// The KKT reformulation with its two other complementarity encodings, against the SOS1 encoding (kkt-scip.test.cpp):
// - big-M constraints, from bounds on the duals, the slacks and the variables (a BoundProvider), solved as a MILP;
// - products of slacks and duals equal to zero (no SOS1 constraints, no bounds), solved as a nonconvex NLP by SCIP.
//
#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <random>
#include <unistd.h>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"

using namespace idol;
using Catch::Approx;

namespace {

    // A big-M valid for every dual, slack and variable range of the instances below.
    constexpr double big_M = 1e3;

    Bilevel::KKT sos1_reference(const Bilevel::Description& t_description) {
        return Bilevel::KKT(t_description).with_single_level_optimizer(SCIP()).with_sos1_constraints(true);
    }

    // Solves with the reference, then with t_factory, and checks the statuses and the optimal values; with an optimum,
    // also checks that the point found has the optimal value.
    void check_against_sos1(Model& t_model, const Bilevel::Description& t_description, const OptimizerFactory& t_factory) {

        t_model.use(sos1_reference(t_description));
        t_model.optimize();
        const auto expected_status = t_model.get_status();
        const double expected_obj = t_model.get_best_obj();

        t_model.use(t_factory);
        t_model.optimize();

        REQUIRE(t_model.get_status() == expected_status);
        if (expected_status != Optimal) {
            return;
        }
        CHECK(t_model.get_best_obj() == Approx(expected_obj).margin(1e-6));

        double value = t_model.get_obj_expr().affine().constant();
        for (const auto& var : t_model.vars()) {
            value += t_model.get_obj_expr().affine().linear().get(var) * t_model.get_var_primal(var);
        }
        CHECK(value == Approx(expected_obj).margin(1e-6));
    }

    // Bard's example (Bard, Practical Bilevel Optimization, 1998), with x <= 10: the optimum is -12, at (4, 4).
    struct Bard {
        Env env;
        Model model { env };
        Bilevel::Description description { env };
        Var x = model.add_var(0., 10., Continuous, 1., "x");
        Var y = model.add_var(0., Inf, Continuous, -4., "y");
        std::vector<Ctr> rows;

        Bard() {
            rows.emplace_back(model.add_ctr(-x - y <= -3., "c1"));
            rows.emplace_back(model.add_ctr(-2 * x + y <= 0., "c2"));
            rows.emplace_back(model.add_ctr(2 * x + y <= 12., "c3"));
            rows.emplace_back(model.add_ctr(3 * x - 2 * y <= 4., "c4"));
            description.make_lower_level(y);
            for (const auto& row : rows) { description.make_lower_level(row); }
            description.set_lower_level_obj(AffExpr<Var>(y));
        }
    };

    // Every constraint type at the lower level, coupling rows, and the leader's variables in the follower's objective.
    struct EveryType {
        Env env;
        Model model { env };
        Bilevel::Description description { env };
        Var x1 = model.add_var(0., 4., Continuous, -1., "x1");
        Var x2 = model.add_var(-2., 3., Continuous, 2., "x2");
        Var y1 = model.add_var(0., 5., Continuous, -3., "y1");
        Var y2 = model.add_var(-1., 6., Continuous, 1., "y2");
        Ctr f_le = model.add_ctr(y1 + y2 <= 4. + x1, "follower_le");
        Ctr f_ge = model.add_ctr(y1 - y2 >= -2. - x2, "follower_ge");
        Ctr f_eq = model.add_ctr(y1 + 2 * y2 + x1 == 5., "follower_eq");

        EveryType() {
            model.add_ctr(x1 + x2 + y1 >= 1., "leader_ge");
            model.add_ctr(x1 - y2 <= 3., "leader_le");
            for (const auto& var : { y1, y2 }) { description.make_lower_level(var); }
            for (const auto& ctr : { f_le, f_ge, f_eq }) { description.make_lower_level(ctr); }
            description.set_lower_level_obj(-y1 + y2 + 3 * x1);
            model.set_obj_const(2.);
        }
    };

}

TEST_CASE("The bounds set on a BoundProviderMap are the bounds it returns", "[kkt-big-m]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(-1., 2., Continuous, 0., "x");
    const auto row = model.add_ctr(x <= 1., "row");

    Reformulators::KKT::BoundProviderMap bounds;
    bounds.set_ctr_dual_lb(row, -10.);
    bounds.set_ctr_slack_lb(row, -20.);
    bounds.set_var_lb_dual_ub(x, 30.);
    bounds.set_var_ub_dual_lb(x, -40.);
    bounds.set_var_lb(x, -5.);
    bounds.set_var_ub(x, 6.);

    CHECK(bounds.get_ctr_dual_lb(row) == -10.);
    CHECK(bounds.get_ctr_slack_lb(row) == -20.);
    CHECK(bounds.get_var_lb_dual_ub(x) == 30.);
    CHECK(bounds.get_var_ub_dual_lb(x) == -40.);
    CHECK(bounds.get_var_lb(x) == -5.);
    CHECK(bounds.get_var_ub(x) == 6.);

    CHECK_THROWS_AS(bounds.set_ctr_slack_ub(row, 1.), Exception);
}

TEST_CASE("KKT with big-M complementarity, bounds set in code, solves Bard's example", "[kkt-big-m]") {
    Bard bard;

    Reformulators::KKT::BoundProviderMap bounds;
    for (const auto& row : bard.rows) {
        bounds.set_ctr_dual_lb(row, -big_M);
        bounds.set_ctr_slack_lb(row, -big_M);
    }
    bounds.set_var_lb_dual_ub(bard.y, big_M);
    bounds.set_var_ub(bard.y, big_M); // the slack of y >= 0 is at most its range

    bard.model.use(Bilevel::KKT(bard.description).with_single_level_optimizer(SCIP()).with_bound_provider(bounds));
    bard.model.optimize();

    REQUIRE(bard.model.get_status() == Optimal);
    CHECK(bard.model.get_best_obj() == Approx(-12.));
    CHECK(bard.model.get_var_primal(bard.x) == Approx(4.));
    CHECK(bard.model.get_var_primal(bard.y) == Approx(4.));
}

TEST_CASE("KKT with big-M complementarity, bounds read from a file, solves Bard's example", "[kkt-big-m]") {
    Bard bard;

    const auto path = std::filesystem::temp_directory_path() / ("idol_kkt_bounds_" + std::to_string(::getpid()) + ".txt");
    {
        std::ofstream file(path);
        file << "@CTR_DUAL\n";
        for (const auto& row : bard.rows) { file << row.name() << ' ' << -big_M << '\n'; }
        file << "@CTR_PRIMAL\n";
        for (const auto& row : bard.rows) { file << row.name() << ' ' << -big_M << '\n'; }
        file << "@LB_DUAL\ny " << big_M << '\n';
        file << "@UB_PRIMAL\ny " << big_M << '\n';
    }
    const auto bounds = Reformulators::KKT::BoundProviderMap::from_file(path.string());
    std::filesystem::remove(path);

    bard.model.use(Bilevel::KKT(bard.description).with_single_level_optimizer(SCIP()).with_bound_provider(bounds));
    bard.model.optimize();

    REQUIRE(bard.model.get_status() == Optimal);
    CHECK(bard.model.get_best_obj() == Approx(-12.));
    CHECK(bard.model.get_var_primal(bard.x) == Approx(4.));
    CHECK(bard.model.get_var_primal(bard.y) == Approx(4.));
}

TEST_CASE("Bound provider file accepts separate bounds for an equality-row dual", "[kkt-big-m]") {
    EveryType instance;
    const auto path = std::filesystem::temp_directory_path() / ("idol_kkt_equality_bounds_" + std::to_string(::getpid()) + ".txt");
    {
        std::ofstream file(path);
        file << "@CTR_DUAL_LB\n" << instance.f_eq.name() << " -12\n";
        file << "@CTR_DUAL_UB\n" << instance.f_eq.name() << " 17\n";
    }
    auto bounds = Reformulators::KKT::BoundProviderMap::from_file(path.string());
    std::filesystem::remove(path);

    CHECK(bounds.get_ctr_dual_lb(instance.f_eq) == Approx(-12.));
    CHECK(bounds.get_ctr_dual_ub(instance.f_eq) == Approx(17.));
}

TEST_CASE("KKT with big-M complementarity agrees with SOS1 on every constraint type", "[kkt-big-m]") {
    EveryType instance;

    // The equality row has no complementarity; the other rows need a bound on their dual and their slack, of the sign
    // of the dual (<=: nonpositive, >=: nonnegative).
    Reformulators::KKT::BoundProviderMap bounds;
    bounds.set_ctr_dual_lb(instance.f_le, -big_M);
    bounds.set_ctr_slack_lb(instance.f_le, -big_M);
    bounds.set_ctr_dual_ub(instance.f_ge, big_M);
    bounds.set_ctr_slack_ub(instance.f_ge, big_M);
    for (const auto& var : { instance.y1, instance.y2 }) {
        bounds.set_var_lb_dual_ub(var, big_M);
        bounds.set_var_ub_dual_lb(var, -big_M);
    }

    const auto big_m = Bilevel::KKT(instance.description).with_single_level_optimizer(SCIP()).with_bound_provider(bounds);
    check_against_sos1(instance.model, instance.description, big_m);
}

TEST_CASE("KKT with big-M complementarity rejects a variable without a finite bound", "[kkt-big-m]") {
    Bard bard;

    Reformulators::KKT::BoundProviderMap bounds;
    for (const auto& row : bard.rows) {
        bounds.set_ctr_dual_lb(row, -big_M);
        bounds.set_ctr_slack_lb(row, -big_M);
    }
    bounds.set_var_lb_dual_ub(bard.y, big_M);

    bard.model.use(Bilevel::KKT(bard.description).with_single_level_optimizer(SCIP()).with_bound_provider(bounds));
    CHECK_THROWS_AS(bard.model.optimize(), Exception);
}

TEST_CASE("KKT with complementarity products, solved as an NLP, solves Bard's example", "[kkt-nlp]") {
    Bard bard;

    bard.model.use(Bilevel::KKT(bard.description).with_single_level_optimizer(SCIP()).with_sos1_constraints(false));
    bard.model.optimize();

    REQUIRE(bard.model.get_status() == Optimal);
    CHECK(bard.model.get_best_obj() == Approx(-12.));
    CHECK(bard.model.get_var_primal(bard.x) == Approx(4.));
    CHECK(bard.model.get_var_primal(bard.y) == Approx(4.));
}

TEST_CASE("KKT with complementarity products agrees with SOS1 on every constraint type", "[kkt-nlp]") {
    EveryType instance;
    const auto nlp = Bilevel::KKT(instance.description).with_single_level_optimizer(SCIP()).with_sos1_constraints(false);
    check_against_sos1(instance.model, instance.description, nlp);
}

TEST_CASE("KKT with complementarity products agrees with SOS1 on random LP-LP problems", "[kkt-nlp]") {

    // Bounded variables and rows satisfied by the origin: every problem has a bilevel feasible point and an optimum.
    const unsigned int seed = GENERATE(range(0u, 20u));
    std::mt19937 engine(seed);
    std::uniform_real_distribution<double> coefficient(-5., 5.);
    std::uniform_real_distribution<double> rhs(0., 10.);
    std::uniform_int_distribution<int> size(1, 3);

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

    const int n_follower_rows = size(engine) + 1;
    for (int i = 0; i < n_follower_rows; ++i) {
        const auto ctr = model.add_ctr(random_row() <= rhs(engine));
        description.make_lower_level(ctr);
    }

    AffExpr<Var> follower_objective;
    for (const auto& var : follower) { follower_objective += coefficient(engine) * var; }
    description.set_lower_level_obj(std::move(follower_objective));

    INFO("seed " << seed);
    const auto nlp = Bilevel::KKT(description).with_single_level_optimizer(SCIP()).with_sos1_constraints(false);
    check_against_sos1(model, description, nlp);
}
