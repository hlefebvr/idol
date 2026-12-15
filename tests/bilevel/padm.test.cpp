#include <catch2/catch_all.hpp>
#include <array>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/PADM/PADM.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/mixed-integer/optimizers/padm/Formulation.h"
#include "idol/mixed-integer/optimizers/padm/PADM.h"
#include "idol/mixed-integer/optimizers/padm/Optimizers_PADM.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h"

using namespace idol;

TEST_CASE("Equality penalties handle both signs of violation", "[padm-formulation]") {
    for (const double fixed_y : { 0., 2. }) {
        Env env;
        Model model(env);
        const auto x = model.add_var(0., 0., Continuous, 0.);
        const auto y = model.add_var(fixed_y, fixed_y, Continuous, 0.);
        model.add_ctr(x + y == 1.);

        Annotation<unsigned int> decomposition(env, "block", 0);
        y.set(decomposition, 1);
        Annotation<double> penalties(env, "penalty", 1.);
        ADM::Formulation formulation(model, decomposition, penalties, -1.);
        formulation.initialize_penalty_parameters(false);

        std::vector<PrimalPoint> points(2);
        points[1].set(y, fixed_y);
        formulation.update(0, points);

        auto& sub_problem = formulation.sub_problem(0);
        sub_problem.model.use(GLPK());
        sub_problem.model.optimize();

        REQUIRE(sub_problem.model.get_status() == Optimal);
        REQUIRE(sub_problem.l1_epigraph_vars.size() == 1);
        CHECK(sub_problem.model.get_var_primal(sub_problem.l1_epigraph_vars.front()) == Catch::Approx(1.));
    }
}

TEST_CASE("Quadratic PADM formulation does not require a penalty annotation", "[padm-formulation]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, 0.);
    model.add_qctr(x * x - 1., LessOrEqual);
    Annotation<unsigned int> decomposition(env, "block", 0);

    ADM::Formulation formulation(model, decomposition, std::nullopt, -1.);
    CHECK(formulation.sub_problem(0).model.qctrs().size() == 1);
}

TEST_CASE("PADM rejects SOS constraints that it cannot dispatch", "[padm-formulation]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0.);
    const auto y = model.add_var(0., 1., Binary, 0.);
    model.add_sosctr(true, { x, y }, { 1., 2. });
    Annotation<unsigned int> decomposition(env, "block", 0);

    CHECK_THROWS_WITH(ADM::Formulation(model, decomposition, std::nullopt, -1.),
                      "PADM does not support SOS constraints.");
}

TEST_CASE("Single-block PADM recognizes feasibility and can repeat", "[padm-single-block]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, 1.);
    model.add_ctr(x >= .5);
    Annotation<unsigned int> decomposition(env, "block", 0);
    auto padm = PADM(decomposition).with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(GLPK()));
    model.use(padm);

    for (int solve = 0; solve < 2; ++solve) {
        model.optimize();
        REQUIRE(model.get_status() == Feasible);
        CHECK(model.get_n_solutions() == 1);
        CHECK(model.get_var_primal(x) == Catch::Approx(.5));
        CHECK(model.get_best_obj() == Catch::Approx(.5));
    }

    model.unuse();
    model.use(PADM(decomposition)
                      .with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(GLPK()))
                      .with_feasible_solution_status(Optimal));
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_n_solutions() == 1);
    CHECK(model.get_best_bound() == Catch::Approx(.5));
}

TEST_CASE("PADM updates every copy of a shared variable", "[padm-shared]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 0., Continuous, 0.);
    const auto y = model.add_var(0., 0., Continuous, 0.);
    const auto shared = model.add_var(0., 2., Continuous, 1.);
    Annotation<unsigned int> decomposition(env, "block", 0);
    y.set(decomposition, 1);
    shared.set(decomposition, unsigned(-1));

    model.use(PADM(decomposition).with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(GLPK())));
    model.set_var_lb(shared, 1.);
    model.set_var_ub(shared, 1.);
    model.set_var_type(shared, Integer);
    model.optimize();

    REQUIRE(model.get_status() == Feasible);
    CHECK(model.get_var_primal(shared) == Catch::Approx(1.));
    CHECK(model.get_best_obj() == Catch::Approx(1.));
}

TEST_CASE("PADM does not publish an invalid assembled point", "[padm-validation]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, 0.);
    model.add_ctr(x <= 0.);
    Annotation<unsigned int> decomposition(env, "block", 0);

    auto invalid_child = LambdaOptimizer([x](LambdaContext& context) {
        context.set_var_primal(x, 1.);
        context.set_status(Optimal);
        context.set_best_obj(0.);
        context.set_best_bound(0.);
    });
    model.use(PADM(decomposition)
                      .with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(invalid_child))
                      .with_iteration_limit(1));
    model.optimize();

    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == IterLimit);
    CHECK(model.get_n_solutions() == 0);
}

TEST_CASE("PADM update styles use sequential or frozen block values", "[padm-styles]") {
    const std::array<std::pair<std::optional<ADM::Style>, double>, 3> cases = {{
        { std::nullopt, 1. },
        { ADM::GaussSeidel, 1. },
        { ADM::Jacobi, .75 }
    }};
    for (const auto& [style, expected_rhs] : cases) {
        Env env;
        Model model(env);
        const auto x = model.add_var(0., 1., Continuous, 0.);
        const auto y = model.add_var(0., 1., Continuous, 0.);
        const auto linking = model.add_ctr(x + y <= 1.);
        Annotation<unsigned int> decomposition(env, "block", 0);
        y.set(decomposition, 1);

        PrimalPoint initial;
        initial.set(x, .25);
        initial.set(y, .25);
        const auto observed_rhs = std::make_shared<std::vector<double>>();
        auto child = LambdaOptimizer([x, y, linking, observed_rhs](LambdaContext& context) {
            const auto& sub_model = context.get_model();
            if (sub_model.has(y) && !sub_model.has(x)) {
                observed_rhs->push_back(sub_model.get_ctr_rhs(linking));
            }
            for (const auto& var : sub_model.vars()) {
                context.set_var_primal(var, 0.);
            }
            context.set_status(Optimal);
            context.set_reason(Proved);
            context.set_best_obj(0.);
            context.set_best_bound(0.);
        });
        auto spec = ADM::SubProblem().with_optimizer(child).with_initial_point(initial);
        auto padm = PADM(decomposition).with_default_sub_problem_spec(spec);
        if (style) {
            padm.with_style(*style);
        }
        model.use(padm);
        model.optimize();

        REQUIRE(model.get_status() == Feasible);
        REQUIRE_FALSE(observed_rhs->empty());
        CHECK(observed_rhs->front() == Catch::Approx(expected_rhs));
    }
}

static void check_bilevel_padm(bool direct, ADM::Style style) {
    if (!Optimizers::Gurobi::is_available()) {
        SKIP("Gurobi is unavailable");
    }

    Env env;
    Model model(env);
    const auto x = model.add_var(0., Inf, Continuous, 0., "x");
    const auto y = model.add_var(0., Inf, Continuous, 0., "y");
    const auto delta = model.add_var(-Inf, Inf, Continuous, 0., "delta");
    model.set_obj_expr(delta * delta);
    const auto lower_row = model.add_qctr((1. + delta) * x + y - 1., LessOrEqual);
    model.add_ctr(y == 1.);

    Bilevel::Description description(env);
    description.make_lower_level(x);
    description.make_lower_level(y);
    description.make_lower_level(lower_row);
    description.set_lower_level_obj(-2. * x - y);

    if (direct) {
        model.use(Bilevel::PADM(description).with_single_level_optimizer(Gurobi()).with_style(style));
    } else {
        Annotation<unsigned int> decomposition(env, "block", 0);
        delta.set(decomposition, 1);
        Annotation<double> penalties(env, "penalty", 100.);
        auto padm = PADM(decomposition, penalties)
                        .with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(Gurobi()))
                        .with_style(style);
        model.use(Bilevel::StrongDuality(description) + padm);
    }

    model.set_var_ub(delta, 2.);

    for (int solve = 0; solve < 2; ++solve) {
        model.optimize();
        REQUIRE(model.get_status() == Feasible);
        REQUIRE(model.get_n_solutions() == 1);
        CHECK(model.get_var_primal(x) == Catch::Approx(0.).margin(1e-5));
        CHECK(model.get_var_primal(y) == Catch::Approx(1.).margin(1e-5));
        CHECK(model.get_var_primal(delta) == Catch::Approx(1.).margin(1e-5));
        CHECK(model.get_best_obj() == Catch::Approx(1.).margin(1e-5));
    }
}

TEST_CASE("StrongDuality composed with PADM finds the bilevel solution", "[padm-strong-duality]") {
    check_bilevel_padm(false, GENERATE(ADM::GaussSeidel, ADM::Jacobi));
}

TEST_CASE("Bilevel PADM finds the bilevel solution", "[padm-bilevel]") {
    check_bilevel_padm(true, ADM::GaussSeidel);
}

TEST_CASE("Bilevel PADM accepts Jacobi style", "[padm-bilevel]") {
    if (!Optimizers::Gurobi::is_available()) {
        SKIP("Gurobi is unavailable");
    }

    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, -1.);
    const auto y = model.add_var(0., 1., Continuous, 1.);
    Bilevel::Description description(env);
    description.make_lower_level(y);
    description.set_lower_level_obj(y);

    model.use(Bilevel::PADM(description).with_single_level_optimizer(Gurobi()).with_style(ADM::Jacobi));
    model.optimize();

    REQUIRE(model.get_status() == Feasible);
    CHECK(model.get_var_primal(x) == Catch::Approx(1.));
    CHECK(model.get_var_primal(y) == Catch::Approx(0.));
    CHECK(model.get_best_obj() == Catch::Approx(-1.));
}

TEST_CASE("Both bilevel PADM paths rebuild after a follower bound edit", "[padm-bilevel-edits]") {
    if (!Optimizers::Gurobi::is_available()) {
        SKIP("Gurobi is unavailable");
    }

    for (const bool direct : { false, true }) {
        Env env;
        Model model(env);
        const auto y = model.add_var(0., 1., Continuous, -1.);
        Bilevel::Description description(env);
        description.make_lower_level(y);
        description.set_lower_level_obj(y);

        if (direct) {
            model.use(Bilevel::PADM(description).with_single_level_optimizer(Gurobi()));
        } else {
            Annotation<unsigned int> decomposition(env, "block", 0);
            Annotation<double> penalties(env, "penalty", 100.);
            model.use(Bilevel::StrongDuality(description) +
                      PADM(decomposition, penalties)
                          .with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(Gurobi())));
        }

        model.optimize();
        REQUIRE(model.get_status() == Feasible);
        CHECK(model.get_var_primal(y) == Catch::Approx(0.));

        model.set_var_lb(y, 1.);
        CHECK(model.get_status() == Loaded);
        CHECK_THROWS(model.get_var_primal(y));
        model.optimize();
        REQUIRE(model.get_status() == Feasible);
        CHECK(model.get_var_primal(y) == Catch::Approx(1.));
        CHECK(model.get_best_obj() == Catch::Approx(-1.));
    }
}

TEST_CASE("The PADM iteration callback observes every sweep", "[padm-styles]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, -1.);
    const auto y = model.add_var(0., 1., Continuous, -1.);
    model.add_ctr(x + y <= 1.);
    Annotation<unsigned int> decomposition(env, "block", 0);
    y.set(decomposition, 1);

    PrimalPoint initial;
    initial.set(x, 0.);
    initial.set(y, 0.);

    // From (0, 0): the first block moves to x = 1, then y stays at 0; the second sweep changes nothing.
    std::vector<std::vector<PrimalPoint>> iterates;
    model.use(PADM(decomposition)
                      .with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(GLPK()).with_initial_point(initial))
                      .with_iteration_callback([&](const std::vector<PrimalPoint>& t_solutions) { iterates.push_back(t_solutions); return true; }));
    model.optimize();

    REQUIRE(model.get_status() == Feasible);
    REQUIRE(iterates.size() == 2);
    for (const auto& solutions : iterates) {
        REQUIRE(solutions.size() == 2);
    }
    CHECK(iterates.front()[0].get(x) == Catch::Approx(1.));
    CHECK(iterates.front()[1].get(y) == Catch::Approx(0.));
    CHECK(model.get_var_primal(x) == Catch::Approx(1.));
}

TEST_CASE("The PADM iteration callback can stop the run", "[padm-styles]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, -1.);
    const auto y = model.add_var(0., 1., Continuous, -1.);
    model.add_ctr(x + y <= 1.);
    Annotation<unsigned int> decomposition(env, "block", 0);
    y.set(decomposition, 1);

    PrimalPoint initial;
    initial.set(x, 0.);
    initial.set(y, 0.);

    unsigned int n_sweeps = 0;
    model.use(PADM(decomposition)
                      .with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(GLPK()).with_initial_point(initial))
                      .with_iteration_callback([&](const std::vector<PrimalPoint>&) { ++n_sweeps; return false; }));
    model.optimize();

    CHECK(n_sweeps == 1);
    CHECK(model.get_status() == Feasible);
    CHECK(model.get_reason() == Interrupted);
}

TEST_CASE("PADM follows objective edits between solves", "[padm-styles]") {
    // min c_x x + c_y y + d x y over x, y in [0, 1] with blocks {x} and {y}, from (0, 0).
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, -1.);
    const auto y = model.add_var(0., 1., Continuous, 1.);
    Annotation<unsigned int> decomposition(env, "block", 0);
    y.set(decomposition, 1);

    PrimalPoint initial;
    initial.set(x, 0.);
    initial.set(y, 0.);
    model.use(PADM(decomposition).with_default_sub_problem_spec(ADM::SubProblem().with_optimizer(GLPK()).with_initial_point(initial)));

    // -x + y: x = 1, y = 0.
    model.optimize();
    REQUIRE(model.get_status() == Feasible);
    CHECK(model.get_var_primal(x) == Catch::Approx(1.));
    CHECK(model.get_var_primal(y) == Catch::Approx(0.));

    // A coefficient edit: x - y gives x = 0, y = 1.
    model.set_var_obj(x, 1.);
    model.set_var_obj(y, -1.);
    model.optimize();
    REQUIRE(model.get_status() == Feasible);
    CHECK(model.get_var_primal(x) == Catch::Approx(0.));
    CHECK(model.get_var_primal(y) == Catch::Approx(1.));

    // A new bilinear objective: -2 x y + x + 0.5 y. From (0, 0), x stays at 0 (cost 1), then y stays at 0.
    model.set_obj_expr(-2. * (x * y) + x + .5 * y);
    model.optimize();
    REQUIRE(model.get_status() == Feasible);
    CHECK(model.get_var_primal(x) == Catch::Approx(0.));
    CHECK(model.get_var_primal(y) == Catch::Approx(0.));

    // From (0, 1) instead, x moves to 1 (cost 1 - 2 = -1), then y stays at 1 (cost 0.5 - 2 < 0).
    PrimalPoint start;
    start.set(x, 0.);
    start.set(y, 1.);
    auto& optimizer = model.optimizer().as<Optimizers::PADM>();
    optimizer.sub_problem_spec(0).with_initial_point(start, true);
    optimizer.sub_problem_spec(1).with_initial_point(start, true);
    model.optimize();
    REQUIRE(model.get_status() == Feasible);
    CHECK(model.get_var_primal(x) == Catch::Approx(1.));
    CHECK(model.get_var_primal(y) == Catch::Approx(1.));
    CHECK(model.get_best_obj() == Catch::Approx(-.5));
}
