#include <catch2/catch_all.hpp>
#include <random>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/Optimizers_MinMax_AugmentedLagrangian.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "../test-solver.h"

#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"

using namespace idol;
using Catch::Approx;

namespace {

double evaluate(const AffExpr<Var>& t_expr, const Model& t_solved) {
    double result = t_expr.constant();
    for (const auto& [var, coefficient] : t_expr.linear()) {
        result += coefficient * t_solved.get_var_primal(var);
    }
    return result;
}

// Enumerates all leader decisions; decisions without a feasible follower response are excluded.
std::optional<double> brute_force(const Model& t_model, const Bilevel::Description& t_description, const std::vector<Var>& t_leaders,
                                  const OptimizerFactory& t_optimizer = GLPK()) {
    std::optional<double> best;
    const unsigned int n = t_leaders.size();
    for (unsigned int mask = 0 ; mask < (1u << n) ; ++mask) {
        Model copy = t_model.copy();
        for (unsigned int j = 0 ; j < n ; ++j) {
            const double value = (mask >> j) & 1u ? 1. : 0.;
            copy.set_var_lb(t_leaders[j], value);
            copy.set_var_ub(t_leaders[j], value);
        }
        copy.set_obj_expr(t_description.lower_level_obj());
        copy.use(t_optimizer);
        copy.optimize();
        if (copy.get_status() == Infeasible) {
            continue;
        }
        REQUIRE(copy.get_status() == Optimal);
        const double value = evaluate(t_model.get_obj_expr().affine(), copy);
        if (!best || value < *best) {
            best = value;
        }
    }
    return best;
}

struct KnapsackInterdiction {
    Env env;
    Model model { env };
    Bilevel::Description description { env };
    std::vector<Var> xi, y;

    KnapsackInterdiction() {
        const std::vector<double> profit { 6., 5., 4., 3. }, weight { 3., 2., 2., 2. };
        LinExpr<Var> total_profit, negative_profit, total_weight, n_interdictions;
        for (unsigned int i = 0 ; i < 4 ; ++i) {
            xi.emplace_back(model.add_var(0., 1., Binary, 0., "xi_" + std::to_string(i)));
            y.emplace_back(model.add_var(0., 1., Binary, 0., "y_" + std::to_string(i)));
            description.make_lower_level(y.back());
            description.make_lower_level(model.add_ctr(y[i] + xi[i] <= 1., "interdiction_" + std::to_string(i)));
            total_profit += profit[i] * y[i];
            negative_profit += -profit[i] * y[i];
            total_weight += weight[i] * y[i];
            n_interdictions += xi[i];
        }
        description.make_lower_level(model.add_ctr(total_weight <= 4., "capacity"));
        model.add_ctr(n_interdictions <= 1., "budget");
        description.set_lower_level_obj(negative_profit);
        model.set_obj_expr(total_profit);
    }
};

} // namespace

TEST_CASE("Augmented Lagrangian solves knapsack interdiction with an exact penalty", "[augmented-lagrangian]") {
    KnapsackInterdiction instance;

    // Integer data and unit leader columns satisfy Theorem 1 of the correction: rho = u - l = 0 - (-18).
    instance.model.use(Bilevel::MinMax::AugmentedLagrangian(instance.description)
                               .with_master_optimizer(GLPK())
                               .with_sub_problem_optimizer(GLPK())
                               .with_exact_penalty(18.));
    instance.model.optimize();

    CHECK(instance.model.get_status() == Optimal);
    CHECK(instance.model.get_best_obj() == Approx(7.));
    CHECK(instance.model.get_best_bound() == Approx(7.));
    CHECK(instance.model.get_var_primal(instance.xi[1]) == Approx(1.));
    CHECK(*brute_force(instance.model, instance.description, instance.xi) == Approx(7.));

    // Repeated solves start from a clean state.
    instance.model.optimize();
    CHECK(instance.model.get_status() == Optimal);
    CHECK(instance.model.get_best_obj() == Approx(7.));
}

TEST_CASE("Augmented Lagrangian stops at the objective cutoff without a proof", "[augmented-lagrangian]") {
    KnapsackInterdiction instance;

    instance.model.use(Bilevel::MinMax::AugmentedLagrangian(instance.description)
                               .with_master_optimizer(GLPK())
                               .with_sub_problem_optimizer(GLPK())
                               .with_exact_penalty(18.)
                               .with_best_obj_stop(8.5));
    instance.model.optimize();

    CHECK(instance.model.get_status() == Feasible);
    CHECK(instance.model.get_reason() == ObjLimit);
    CHECK(instance.model.get_best_obj() <= 8.5);
    CHECK(instance.model.get_best_bound() <= 7.);
}

TEST_CASE("Augmented Lagrangian excludes leader decisions without a follower response", "[augmented-lagrangian]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);

    const auto xi_1 = model.add_var(0., 1., Binary, 0., "xi_1");
    const auto xi_2 = model.add_var(0., 1., Binary, 0., "xi_2");
    const auto y = model.add_var(0., 1., Binary, 0., "y");
    description.make_lower_level(y);
    description.make_lower_level(model.add_ctr(y + xi_1 <= 1., "upper"));
    description.make_lower_level(model.add_ctr(y - xi_2 >= 0., "lower"));
    description.set_lower_level_obj(-1. * y);
    model.set_obj_expr(y);

    // (1, 1) has no follower response; among the others, (1, 0) forces y = 0.
    model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                      .with_master_optimizer(GLPK())
                      .with_sub_problem_optimizer(GLPK())
                      .with_exact_penalty(1.));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(0.));
    CHECK(model.get_var_primal(xi_1) == Approx(1.));
    CHECK(model.get_var_primal(xi_2) == Approx(0.));
    CHECK(model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>().get_n_no_good_cuts() == 1);
    CHECK(*brute_force(model, description, { xi_1, xi_2 }) == Approx(0.));
}

TEST_CASE("Augmented Lagrangian proves infeasibility when no leader decision has a follower response", "[augmented-lagrangian]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);

    const auto xi = model.add_var(0., 1., Binary, 0., "xi");
    const auto y = model.add_var(0., 1., Binary, 0., "y");
    description.make_lower_level(y);
    description.make_lower_level(model.add_ctr(y + xi >= 2.5, "impossible"));
    description.set_lower_level_obj(-1. * y);
    model.set_obj_expr(y);

    model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                      .with_master_optimizer(GLPK())
                      .with_sub_problem_optimizer(GLPK())
                      .with_exact_penalty(1.));
    model.optimize();

    CHECK(model.get_status() == Infeasible);
    CHECK(model.get_reason() == Proved);
    CHECK_THROWS(model.get_var_primal(xi));
}

TEST_CASE("Augmented Lagrangian factory rejects incomplete configurations", "[augmented-lagrangian]") {
    KnapsackInterdiction instance;

    CHECK_THROWS_WITH(Bilevel::MinMax::AugmentedLagrangian().with_initial_penalty(0.),
                      "The initial penalty must be positive.");
    CHECK_THROWS_WITH(Bilevel::MinMax::AugmentedLagrangian().with_exact_penalty(1.).with_initial_penalty(1.),
                      "A penalty has already been set.");

    // Knapsack interdiction has no slack variables, so the penalty must be verified.
    instance.model.use(Bilevel::MinMax::AugmentedLagrangian(instance.description)
                               .with_master_optimizer(GLPK())
                               .with_sub_problem_optimizer(GLPK()));
    CHECK_THROWS_WITH(instance.model.optimize(),
                      "No verification optimizer has been set; call with_verification_optimizer() "
                      "or declare an exact penalty with with_exact_penalty().");
}

TEST_CASE("Augmented Lagrangian deduces an exact penalty from slack variables", "[augmented-lagrangian]") {
    std::mt19937 engine(2718);
    std::uniform_int_distribution<int> coefficient(-2, 2);
    std::uniform_int_distribution<int> cost(1, 5);

    for (unsigned int seed = 0 ; seed < 10 ; ++seed) {
        Env env;
        Model model(env);
        Bilevel::Description description(env);

        std::vector<Var> xi, y;
        LinExpr<Var> n_decisions;
        for (unsigned int j = 0 ; j < 3 ; ++j) {
            xi.emplace_back(model.add_var(0., 1., Binary, 0., "xi_" + std::to_string(j)));
            n_decisions += xi.back();
        }
        model.add_ctr(n_decisions <= 2., "budget");
        for (unsigned int i = 0 ; i < 3 ; ++i) {
            y.emplace_back(model.add_var(0., 1., i < 2 ? Binary : Continuous, 0., "y_" + std::to_string(i)));
            description.make_lower_level(y.back());
        }

        AffExpr<Var> follower_objective;
        for (const auto& var : y) { follower_objective += cost(engine) * var; }
        for (unsigned int r = 0 ; r < 3 ; ++r) {
            // A shortage variable that appears only in this row repairs it at cost 10 per unit.
            const auto shortage = model.add_var(0., Inf, Continuous, 0., "shortage_" + std::to_string(r));
            description.make_lower_level(shortage);
            follower_objective += 10. * shortage;
            LinExpr<Var> row = shortage;
            for (const auto& var : y) { row += coefficient(engine) * var; }
            for (const auto& var : xi) { row += coefficient(engine) * var; }
            description.make_lower_level(model.add_ctr(std::move(row) >= double(coefficient(engine)), "row_" + std::to_string(r)));
        }
        description.set_lower_level_obj(follower_objective);
        model.set_obj_expr(-1. * follower_objective);

        const auto expected = brute_force(model, description, xi);
        REQUIRE(expected);

        // No verification optimizer: the deduced penalty is exact.
        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(GLPK())
                          .with_sub_problem_optimizer(GLPK()));
        model.optimize();

        INFO("instance " << seed);
        CHECK(model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>().uses_exact_penalty());
        CHECK(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(*expected).margin(1e-6));
        CHECK(model.get_best_bound() == Approx(*expected).margin(1e-6));
    }
}

TEST_CASE("Augmented Lagrangian deduces an exact penalty for less-or-equal and equality constraints", "[augmented-lagrangian]") {
    std::mt19937 engine(161803);
    std::uniform_int_distribution<int> coefficient(-2, 2);
    std::uniform_int_distribution<int> cost(1, 5);

    for (unsigned int seed = 0 ; seed < 10 ; ++seed) {
        Env env;
        Model model(env);
        Bilevel::Description description(env);

        std::vector<Var> xi, y;
        for (unsigned int j = 0 ; j < 2 ; ++j) {
            xi.emplace_back(model.add_var(0., 1., Binary, 0., "xi_" + std::to_string(j)));
        }
        for (unsigned int i = 0 ; i < 3 ; ++i) {
            y.emplace_back(model.add_var(0., 2., i < 2 ? Integer : Continuous, 0., "y_" + std::to_string(i)));
            description.make_lower_level(y.back());
        }

        AffExpr<Var> follower_objective;
        for (const auto& var : y) { follower_objective += cost(engine) * var; }

        const auto add_row = [&](CtrType t_type, const std::string& t_name) {
            LinExpr<Var> row;
            for (const auto& var : y) { row += coefficient(engine) * var; }
            for (const auto& var : xi) { row += coefficient(engine) * var; }
            // Each slack variable appears in this row only and relaxes it in its direction.
            if (t_type == GreaterOrEqual || t_type == Equal) {
                const auto slack = model.add_var(0., Inf, Continuous, 0., t_name + "_up");
                description.make_lower_level(slack);
                follower_objective += 7. * slack;
                row += 2. * slack;
            }
            if (t_type == LessOrEqual || t_type == Equal) {
                const auto slack = model.add_var(0., Inf, Continuous, 0., t_name + "_down");
                description.make_lower_level(slack);
                follower_objective += 5. * slack;
                row -= slack;
            }
            description.make_lower_level(model.add_ctr(TempCtr(std::move(row), t_type, double(coefficient(engine))), t_name));
        };
        add_row(LessOrEqual, "le");
        add_row(Equal, "eq");

        description.set_lower_level_obj(follower_objective);
        model.set_obj_expr(-1. * follower_objective);

        const auto expected = brute_force(model, description, xi);
        REQUIRE(expected);

        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(GLPK())
                          .with_sub_problem_optimizer(GLPK()));
        model.optimize();

        INFO("instance " << seed);
        CHECK(model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>().uses_exact_penalty());
        CHECK(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(*expected).margin(1e-6));
    }
}

TEST_CASE("A deduced exact penalty does not imply follower feasibility", "[augmented-lagrangian]") {

    // The leader-dependent row has its own slack variable, but the leader-independent row y >= 2 has no solution.
    const auto make_model = [](Env& t_env, Model& t_model, Bilevel::Description& t_description) {
        const auto xi = t_model.add_var(0., 1., Binary, 0., "xi");
        const auto y = t_model.add_var(0., 1., Continuous, 0., "y");
        const auto s = t_model.add_var(0., Inf, Continuous, 0., "s");
        t_description.make_lower_level(y);
        t_description.make_lower_level(s);
        t_description.make_lower_level(t_model.add_ctr(y + s >= xi, "leader_dependent"));
        t_description.make_lower_level(t_model.add_ctr(y >= 2., "leader_independent"));
        t_description.set_lower_level_obj(y + 10. * s);
        t_model.set_obj_expr(-1. * y - 10. * s);
        return xi;
    };

    SECTION("the follower check proves bilevel infeasibility") {
        Env env;
        Model model(env);
        Bilevel::Description description(env);
        make_model(env, model, description);
        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(GLPK())
                          .with_sub_problem_optimizer(GLPK()));
        model.optimize();
        CHECK(model.get_status() == Infeasible);
        CHECK(model.get_reason() == Proved);
    }

    SECTION("without the check, the violated assumption is diagnosed") {
        Env env;
        Model model(env);
        Bilevel::Description description(env);
        make_model(env, model, description);
        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(GLPK())
                          .with_sub_problem_optimizer(GLPK())
                          .with_follower_feasibility_check(false));
        CHECK_THROWS(model.optimize());
    }
}

TEST_CASE("Augmented Lagrangian reports no objective stop when the exact follower solve is interrupted", "[augmented-lagrangian]") {

    // Sub-problem optimizer that solves with GLPK, but stops at a time limit when the copies of the leader variables
    // are fixed, i.e., on the exact follower problem.
    const LambdaOptimizer interrupted_exact_solver([](LambdaContext& t_context) {
        const auto& model = t_context.get_model();
        bool has_copies = false, copies_fixed = true;
        for (const auto& var : model.vars()) {
            if (var.name().rfind("__al_copy_", 0) == 0) {
                has_copies = true;
                copies_fixed &= model.get_var_lb(var) == model.get_var_ub(var);
            }
        }
        if (has_copies && copies_fixed) {
            t_context.set_status(Unknown);
            t_context.set_reason(TimeLimit);
            return;
        }
        auto copy = model.copy();
        copy.use(GLPK());
        copy.optimize();
        t_context.set_status(copy.get_status());
        t_context.set_reason(copy.get_reason());
        if (copy.get_status() != Optimal) {
            return;
        }
        t_context.set_best_obj(copy.get_best_obj());
        t_context.set_best_bound(copy.get_best_bound());
        for (const auto& var : copy.vars()) {
            t_context.set_var_primal(var, copy.get_var_primal(var));
        }
    });

    for (const bool with_cutoff : { true, false }) {
        KnapsackInterdiction instance;
        auto optimizer = Bilevel::MinMax::AugmentedLagrangian(instance.description)
                .with_master_optimizer(GLPK())
                .with_sub_problem_optimizer(interrupted_exact_solver)
                .with_exact_penalty(18.);
        if (with_cutoff) {
            optimizer.with_best_obj_stop(8.5);
        }
        instance.model.use(optimizer);
        instance.model.optimize();

        INFO("with cutoff: " << with_cutoff);
        CHECK(instance.model.get_status() == Unknown);
        CHECK(instance.model.get_reason() == TimeLimit);
        CHECK(instance.model.get_n_solutions() == 0);
    }
}

TEST_CASE("Augmented Lagrangian excludes a leader decision with a slack between the tolerances", "[augmented-lagrangian-solver]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);

    // At xi = 1, the follower needs y >= 5e-6 with y = 0: infeasible by more than the feasibility tolerance 1e-6, but
    // less than the absolute MIP gap 1e-5.
    const auto xi = model.add_var(0., 1., Binary, 0., "xi");
    const auto y = model.add_var(0., 0., Continuous, 0., "y");
    description.make_lower_level(y);
    description.make_lower_level(model.add_ctr(y - 5e-6 * xi >= 0., "row"));
    description.set_lower_level_obj(AffExpr<Var>());
    model.set_obj_expr(-1. * xi);

    model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                      .with_master_optimizer(test_solver::factory())
                      .with_sub_problem_optimizer(test_solver::factory())
                      .with_verification_optimizer(test_solver::factory()));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(0.).margin(1e-9));
    CHECK(model.get_var_primal(xi) == Approx(0.));
    CHECK(model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>().get_n_no_good_cuts() == 1);
}

TEST_CASE("Augmented Lagrangian keeps its penalty and configurations as a warm start", "[augmented-lagrangian-solver]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);

    const auto xi = model.add_var(0., 1., Binary, 0., "xi");
    const auto y = model.add_var(0., 1., Binary, 0., "y");
    description.make_lower_level(y);
    const auto row = model.add_ctr(y + xi <= 1.5, "row");
    description.make_lower_level(row);
    description.set_lower_level_obj(-1. * y);
    model.set_obj_expr(y);

    const auto factory = Bilevel::MinMax::AugmentedLagrangian(description)
            .with_master_optimizer(test_solver::factory())
            .with_sub_problem_optimizer(test_solver::factory())
            .with_verification_optimizer(test_solver::factory())
            .with_initial_penalty(1.);
    model.use(factory);
    const auto& optimizer = [&]() -> const Optimizers::Bilevel::MinMax::AugmentedLagrangian& {
        return model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>();
    };

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(optimizer().get_n_penalty_increases() >= 1);
    const double penalty = optimizer().get_last_penalty();
    CHECK(penalty > 1.);
    CHECK(optimizer().get_n_follower_configurations() > 0);

    // A repeated solve starts from the last penalty and configurations, but still verifies the penalty.
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(0.).margin(1e-6));
    CHECK(optimizer().get_n_penalty_increases() == 0);
    CHECK(optimizer().get_last_penalty() == Approx(penalty));

    // Right-hand side edits keep the warm start; edits of variables clear the configurations.
    model.set_ctr_rhs(row, 1.4);
    CHECK(optimizer().get_n_follower_configurations() > 0);
    model.set_var_ub(y, 1.);
    CHECK(optimizer().get_n_follower_configurations() == 0);
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(0.).margin(1e-6));

    // A new optimizer starts from scratch.
    model.use(factory);
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(optimizer().get_n_penalty_increases() >= 1);
}

TEST_CASE("Augmented Lagrangian verifies the penalty of the correction's counterexample", "[augmented-lagrangian-solver]") {
    // Configurations: initial penalty 1 (the paper's u - l), default penalty, and no follower check. Without the
    // check, the fixed-penalty CCG only collects y = 1, which is infeasible at xi = 1; the covering step adds y = 0.
    for (const int configuration : { 0, 1, 2 }) {
        const bool default_penalty = configuration != 0;
        Env env;
        Model model(env);
        Bilevel::Description description(env);

        // Lefebvre and Subramanyam (2025), Section 3: rho = u - l = 1 is not optimal.
        const auto xi = model.add_var(0., 1., Binary, 0., "xi");
        const auto y = model.add_var(0., 1., Binary, 0., "y");
        description.make_lower_level(y);
        description.make_lower_level(model.add_ctr(y + xi <= 1.5, "row"));
        description.set_lower_level_obj(-1. * y);
        model.set_obj_expr(y);

        auto optimizer = Bilevel::MinMax::AugmentedLagrangian(description)
                .with_master_optimizer(test_solver::factory())
                .with_sub_problem_optimizer(test_solver::factory())
                .with_verification_optimizer(test_solver::factory());
        if (!default_penalty) {
            optimizer.with_initial_penalty(1.);
        }
        if (configuration == 2) {
            optimizer.with_follower_feasibility_check(false);
        }
        model.use(optimizer);
        model.optimize();

        CHECK(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(0.).margin(1e-6));
        CHECK(model.get_best_bound() == Approx(0.).margin(1e-6));
        CHECK(model.get_var_primal(xi) == Approx(1.));
        CHECK(model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>().get_last_penalty() > 1.);
    }
}

TEST_CASE("Augmented Lagrangian matches enumeration on random instances", "[augmented-lagrangian-solver]") {
    std::mt19937 engine(20261214);
    std::uniform_int_distribution<int> coefficient(-3, 3);
    std::uniform_int_distribution<int> cost(-5, 5);
    std::uniform_int_distribution<int> coin(0, 3);

    unsigned int n_infeasible = 0, n_without_check = 0;
    for (unsigned int seed = 0 ; seed < 40 ; ++seed) {
        Env env;
        Model model(env);
        Bilevel::Description description(env);

        const unsigned int n_leaders = 2 + seed % 3;
        const unsigned int n_discrete = seed % 5 == 0 ? 0 : 2;
        std::vector<Var> xi, y;
        LinExpr<Var> n_decisions;
        for (unsigned int j = 0 ; j < n_leaders ; ++j) {
            xi.emplace_back(model.add_var(0., 1., Binary, 0., "xi_" + std::to_string(j)));
            n_decisions += xi.back();
        }
        model.add_ctr(n_decisions <= 2., "budget");
        for (unsigned int i = 0 ; i < n_discrete + 2 ; ++i) {
            const bool discrete = i < n_discrete;
            y.emplace_back(model.add_var(0., discrete ? 1. : 4., discrete ? Binary : Continuous, 0., "y_" + std::to_string(i)));
            description.make_lower_level(y.back());
        }

        for (unsigned int r = 0 ; r < 3 ; ++r) {
            LinExpr<Var> row;
            for (const auto& var : y) { row += coefficient(engine) * var; }
            for (const auto& var : xi) { row += coefficient(engine) * var; }
            const double rhs = coefficient(engine);
            const auto type = coin(engine) == 0 ? Equal : (coin(engine) < 2 ? GreaterOrEqual : LessOrEqual);
            description.make_lower_level(model.add_ctr(TempCtr(std::move(row), type, rhs), "row_" + std::to_string(r)));
        }

        AffExpr<Var> follower_objective;
        for (const auto& var : y) { follower_objective += cost(engine) * var; }
        for (const auto& var : xi) { follower_objective += cost(engine) * var; }
        AffExpr<Var> leader_terms;
        for (const auto& var : xi) { leader_terms += cost(engine) * var; }
        leader_terms += double(cost(engine));
        description.set_lower_level_obj(follower_objective);
        model.set_obj_expr(leader_terms - follower_objective);

        const auto expected = brute_force(model, description, xi);

        // Without excluded leader decisions, the follower check can be turned off safely.
        bool all_leaders_feasible = true;
        {
            for (unsigned int mask = 0 ; mask < (1u << n_leaders) && all_leaders_feasible ; ++mask) {
                Model copy = model.copy();
                double n_ones = 0.;
                for (unsigned int j = 0 ; j < n_leaders ; ++j) {
                    const double value = (mask >> j) & 1u ? 1. : 0.;
                    n_ones += value;
                    copy.set_var_lb(xi[j], value);
                    copy.set_var_ub(xi[j], value);
                }
                if (n_ones > 2.) { continue; }
                copy.use(GLPK());
                copy.optimize();
                all_leaders_feasible = copy.get_status() == Optimal;
            }
        }

        auto optimizer = Bilevel::MinMax::AugmentedLagrangian(description)
                .with_master_optimizer(test_solver::factory())
                .with_sub_problem_optimizer(test_solver::factory())
                .with_verification_optimizer(test_solver::factory());
        if (all_leaders_feasible && seed % 2 == 0) {
            optimizer.with_follower_feasibility_check(false);
            ++n_without_check;
        }
        model.use(optimizer);
        model.optimize();

        INFO("instance " << seed);
        if (!expected) {
            ++n_infeasible;
            CHECK(model.get_status() == Infeasible);
            continue;
        }
        CHECK(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(*expected).margin(1e-6));
        CHECK(model.get_best_bound() == Approx(*expected).margin(1e-6));
    }

    // The sample exercises both paths.
    CHECK(n_infeasible > 0);
    CHECK(n_without_check > 0);
}

namespace {

// Random bilevel instance with three binary leaders and a mixed-integer follower; for seed 58, the penalty obtained
// by the local adjustment of Algorithm 2 (starting from 0.05) satisfies the necessary condition but is not exact.
std::vector<Var> make_deferred_instance(Model& t_model, Bilevel::Description& t_description, unsigned int t_seed) {
    std::mt19937 engine(t_seed);
    std::uniform_int_distribution<int> coefficient(-3, 3), cost(-5, 5);
    std::vector<Var> xi, y;
    for (unsigned int j = 0 ; j < 3 ; ++j) { xi.emplace_back(t_model.add_var(0., 1., Binary, 0., "xi_" + std::to_string(j))); }
    for (unsigned int i = 0 ; i < 3 ; ++i) {
        y.emplace_back(t_model.add_var(0., i < 2 ? 1. : 3., i < 2 ? Binary : Continuous, 0., "y_" + std::to_string(i)));
        t_description.make_lower_level(y.back());
    }
    for (unsigned int r = 0 ; r < 2 ; ++r) {
        LinExpr<Var> row;
        for (const auto& var : y) { row += coefficient(engine) * var; }
        for (const auto& var : xi) { row += coefficient(engine) * var; }
        t_description.make_lower_level(t_model.add_ctr(std::move(row) >= double(coefficient(engine) - 2), "row_" + std::to_string(r)));
    }
    AffExpr<Var> follower_objective;
    for (const auto& var : y) { follower_objective += cost(engine) * var; }
    t_description.set_lower_level_obj(follower_objective);
    t_model.set_obj_expr(-1. * follower_objective);
    return xi;
}

} // namespace

TEST_CASE("Without penalty verification, the optimizer returns an estimate that is certified later", "[augmented-lagrangian-solver]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);

    // The counterexample of the correction.
    const auto xi = model.add_var(0., 1., Binary, 0., "xi");
    const auto y = model.add_var(0., 1., Binary, 0., "y");
    description.make_lower_level(y);
    description.make_lower_level(model.add_ctr(y + xi <= 1.5, "row"));
    description.set_lower_level_obj(-1. * y);
    model.set_obj_expr(y);

    model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                      .with_master_optimizer(test_solver::factory())
                      .with_sub_problem_optimizer(test_solver::factory())
                      .with_verification_optimizer(test_solver::factory())
                      .with_penalty_verification(false)
                      .with_initial_penalty(1.));
    model.optimize();

    auto& optimizer = model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>();

    // No proof and no certified bound: only the exact value of the leader decision and an estimate.
    CHECK(model.get_status() == Feasible);
    CHECK(is_neg_inf(model.get_best_bound()));
    CHECK(optimizer.get_n_verifications() == 0);
    REQUIRE(optimizer.has_estimated_bound());
    CHECK(optimizer.get_n_penalty_increases() >= 1);

    auto context = optimizer.save_certification_context();
    const auto certificate = context->certify(model.optimizer());
    CHECK(certificate.status == Optimal);
    CHECK(certificate.best_bound == Approx(0.).margin(1e-6));
    CHECK(model.get_best_obj() == Approx(0.).margin(1e-6));
}

TEST_CASE("A failed deferred certification recovers a larger penalty", "[augmented-lagrangian-solver]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto xi = make_deferred_instance(model, description, 58);
    const auto expected = brute_force(model, description, xi);
    REQUIRE(expected);

    model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                      .with_master_optimizer(test_solver::factory())
                      .with_sub_problem_optimizer(test_solver::factory())
                      .with_verification_optimizer(test_solver::factory())
                      .with_penalty_verification(false)
                      .with_initial_penalty(.05));
    auto& optimizer = [&]() -> Optimizers::Bilevel::MinMax::AugmentedLagrangian& {
        return model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>();
    }();

    model.optimize();
    REQUIRE(optimizer.has_estimated_bound());
    const double first_penalty = optimizer.get_last_penalty();

    // The bound of a certification is always valid.
    auto context = optimizer.save_certification_context();
    const auto certificate = context->certify(model.optimizer());
    CHECK(certificate.best_bound <= *expected + 1e-6);

    // The penalty reached by the solve depends on the solutions returned by the solver among optimal ones: it may
    // already be exact, in which case the certification proves the optimum.
    if (certificate.status == Optimal) {
        CHECK(certificate.best_bound == Approx(*expected).margin(1e-6));
        return;
    }

    // Otherwise, the certification shows that the penalty is not exact, and it recovers a penalty.
    CHECK(certificate.status == Feasible);
    optimizer.update_from_certification(*context);

    // The next solve starts from the recovered penalty; certification eventually proves the optimum.
    bool certified = false;
    for (unsigned int round = 0 ; round < 10 && !certified ; ++round) {
        model.optimize();
        CHECK(optimizer.get_last_penalty() >= first_penalty);
        if (!optimizer.has_estimated_bound()) {
            break;
        }
        auto next = optimizer.save_certification_context();
        const auto next_certificate = next->certify(model.optimizer());
        CHECK(next_certificate.best_bound <= *expected + 1e-6);
        certified = next_certificate.status == Optimal;
        if (certified) {
            CHECK(next_certificate.best_bound == Approx(*expected).margin(1e-6));
        }
        optimizer.update_from_certification(*next);
    }
    CHECK(certified);
}

TEST_CASE("An interrupted deferred certification reports its interruption", "[augmented-lagrangian-solver]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);

    const auto xi = model.add_var(0., 1., Binary, 0., "xi");
    const auto y = model.add_var(0., 1., Binary, 0., "y");
    description.make_lower_level(y);
    description.make_lower_level(model.add_ctr(y + xi <= 1.5, "row"));
    description.set_lower_level_obj(-1. * y);
    model.set_obj_expr(y);

    // The verification problem stops at a time limit.
    const LambdaOptimizer interrupted([](LambdaContext& t_context) {
        t_context.set_status(Unknown);
        t_context.set_reason(TimeLimit);
    });

    model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                      .with_master_optimizer(test_solver::factory())
                      .with_sub_problem_optimizer(test_solver::factory())
                      .with_verification_optimizer(interrupted)
                      .with_penalty_verification(false)
                      .with_initial_penalty(1.));
    model.optimize();

    auto& optimizer = model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>();
    REQUIRE(optimizer.has_estimated_bound());
    auto context = optimizer.save_certification_context();
    const auto certificate = context->certify(model.optimizer());
    CHECK(certificate.status != Optimal);
    CHECK(certificate.reason == TimeLimit);
}

namespace {

// Counts the optimizers created from the test solver, i.e., the problems solved (or built) with it.
class CountingOptimizer : public OptimizerFactory {
    unsigned int* m_counter;
    std::unique_ptr<OptimizerFactory> m_factory;
protected:
    Optimizer* create(const Model& t_model) const override { return (*m_factory)(t_model); }
public:
    explicit CountingOptimizer(unsigned int& t_counter) : m_counter(&t_counter), m_factory(test_solver::factory().clone()) {}
    CountingOptimizer(const CountingOptimizer& t_src) : m_counter(t_src.m_counter), m_factory(t_src.m_factory->clone()) {}
    Optimizer* operator()(const Model& t_model) const override {
        ++*m_counter;
        return (*m_factory)(t_model);
    }
    [[nodiscard]] CountingOptimizer* clone() const override { return new CountingOptimizer(*this); }
};

}

TEST_CASE("A deferred certification solves problem T without solving the fixed-penalty problem again", "[augmented-lagrangian-solver]") {

    for (const unsigned int seed : { 58u, 132u, 281u }) {
        Env env;
        Model model(env);
        Bilevel::Description description(env);
        const auto xi = make_deferred_instance(model, description, seed);
        const auto expected = brute_force(model, description, xi);
        REQUIRE(expected);

        unsigned int n_master = 0, n_sub_problem = 0, n_verification = 0;
        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(CountingOptimizer(n_master))
                          .with_sub_problem_optimizer(CountingOptimizer(n_sub_problem))
                          .with_verification_optimizer(CountingOptimizer(n_verification))
                          .with_penalty_verification(false)
                          .with_initial_penalty(.05));
        model.optimize();

        auto& optimizer = model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>();
        REQUIRE(optimizer.has_estimated_bound());
        CHECK(n_verification == 0);
        CHECK(n_master > 0);

        // The follower feasibility check of the solve established that D covers every leader decision: the
        // certification builds the master problem over D (with the master optimizer, without solving it) and solves
        // problem T, and nothing else. In particular, no follower problem and no inner CCG is solved.
        n_master = n_sub_problem = n_verification = 0;
        auto context = optimizer.save_certification_context();
        const auto certificate = context->certify(model.optimizer());

        INFO("seed " << seed);
        CHECK(n_master == 1);
        CHECK(n_sub_problem == 0);
        CHECK(n_verification == 1);
        CHECK(certificate.best_bound <= *expected + 1e-6);
        if (certificate.status == Optimal) {
            CHECK(certificate.best_bound == Approx(*expected).margin(1e-6));
        }
    }
}

TEST_CASE("The augmented Lagrangian method runs with SCIP only, including the SOS1 verification", "[augmented-lagrangian-scip]") {
    for (const unsigned int seed : { 58u, 132u, 281u }) {
        Env env;
        Model model(env);
        Bilevel::Description description(env);
        const auto xi = make_deferred_instance(model, description, seed);
        const auto expected = brute_force(model, description, xi, idol::SCIP());
        REQUIRE(expected);

        // The penalty is verified at every solve with problem T, whose SOS1 constraints SCIP handles.
        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(idol::SCIP())
                          .with_sub_problem_optimizer(idol::SCIP())
                          .with_verification_optimizer(idol::SCIP())
                          .with_initial_penalty(.05));
        model.optimize();

        INFO("seed " << seed);
        CHECK(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(*expected).margin(1e-5));
        CHECK(model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>().get_n_verifications() > 0);
    }
}
