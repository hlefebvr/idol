#include <catch2/catch_all.hpp>
#include <random>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/Optimizers_MinMax_AugmentedLagrangian.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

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
std::optional<double> brute_force(const Model& t_model, const Bilevel::Description& t_description, const std::vector<Var>& t_leaders) {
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
        copy.use(GLPK());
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

TEST_CASE("Augmented Lagrangian verifies the penalty of the correction's counterexample", "[augmented-lagrangian-gurobi]") {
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
                .with_master_optimizer(Gurobi())
                .with_sub_problem_optimizer(Gurobi())
                .with_verification_optimizer(Gurobi());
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

TEST_CASE("Augmented Lagrangian matches enumeration on random instances", "[augmented-lagrangian-gurobi]") {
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
                .with_master_optimizer(Gurobi())
                .with_sub_problem_optimizer(Gurobi())
                .with_verification_optimizer(Gurobi());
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
