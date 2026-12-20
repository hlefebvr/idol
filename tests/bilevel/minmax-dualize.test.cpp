//
// Created by henri on 16.12.26.
//
// Bilevel::MinMax::Dualize on LP interdiction games: the leader removes items (x binary, a budget of removals), the
// follower then solves the fractional knapsack over the remaining items, and the leader minimizes the follower's profit.
// The follower's LP is replaced by its dual:
// - without linearization, the products of the leader's variables and the duals stay in the objective (an NLP, solved by
//   SCIP); the duals are unbounded unless bounds are given, and then SCIP's tolerances on the leader's variables (within
//   1e-8 of 0 or 1) times large duals can shift the value, so the random games bound the duals;
// - with bounds on the duals, the products of binary variables and duals can be linearized (a MILP, solved by GLPK and
//   by SCIP).
// The reference enumerates the leader's decisions and solves each fractional knapsack greedily.
//
#include <catch2/catch_all.hpp>
#include <algorithm>
#include <numeric>
#include <random>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/bilevel/optimizers/wrappers/Beers/Beers.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"

using namespace idol;
using Catch::Approx;

namespace {

    struct Interdiction {
        std::vector<double> profits, weights;
        double capacity;
        unsigned int budget;
    };

    // The fractional knapsack over the items that are not removed: the greedy order by profit per weight is optimal.
    double fractional_knapsack(const Interdiction& t_instance, const std::vector<bool>& t_removed) {
        std::vector<unsigned int> order(t_instance.profits.size());
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](unsigned int a, unsigned int b) {
            return t_instance.profits[a] * t_instance.weights[b] > t_instance.profits[b] * t_instance.weights[a];
        });
        double capacity = t_instance.capacity, profit = 0.;
        for (const auto j : order) {
            if (t_removed[j] || capacity <= 0.) { continue; }
            const double fraction = std::min(1., capacity / t_instance.weights[j]);
            profit += fraction * t_instance.profits[j];
            capacity -= fraction * t_instance.weights[j];
        }
        return profit;
    }

    // min over the removals within the budget of the follower's optimal profit.
    double enumerate(const Interdiction& t_instance) {
        const unsigned int n = t_instance.profits.size();
        double best = Inf;
        for (unsigned int mask = 0; mask < (1u << n); ++mask) {
            std::vector<bool> removed(n);
            unsigned int n_removed = 0;
            for (unsigned int j = 0; j < n; ++j) {
                removed[j] = mask & (1u << j);
                n_removed += removed[j];
            }
            if (n_removed <= t_instance.budget) {
                best = std::min(best, fractional_knapsack(t_instance, removed));
            }
        }
        return best;
    }

    struct Game {
        Env env;
        Model model { env };
        Bilevel::Description description { env };
        std::vector<Var> x, y;
        std::vector<Ctr> follower_rows;

        explicit Game(const Interdiction& t_instance) {
            const unsigned int n = t_instance.profits.size();
            LinExpr<Var> n_removed, weight, profit;
            for (unsigned int j = 0; j < n; ++j) {
                x.emplace_back(model.add_var(0., 1., Binary, 0., "x_" + std::to_string(j)));
                y.emplace_back(model.add_var(0., 1., Continuous, 0., "y_" + std::to_string(j)));
                description.make_lower_level(y.back());
                n_removed += x.back();
                weight += t_instance.weights[j] * y.back();
                profit += t_instance.profits[j] * y.back();
            }
            model.add_ctr(std::move(n_removed) <= t_instance.budget, "budget");
            follower_rows.emplace_back(model.add_ctr(std::move(weight) <= t_instance.capacity, "knapsack"));
            for (unsigned int j = 0; j < n; ++j) {
                follower_rows.emplace_back(model.add_ctr(y[j] + x[j] <= 1., "interdiction_" + std::to_string(j)));
            }
            for (const auto& row : follower_rows) { description.make_lower_level(row); }

            // A zero-sum game: the leader minimizes the profit that the follower maximizes.
            model.set_obj_expr(profit);
            description.set_lower_level_obj(-1. * profit);
        }

        // Valid bounds on the duals of the follower's rows (nonpositive, the rows being <=): an optimal dual of the
        // capacity is a profit per weight, and one of an item's row a profit, so their magnitude is at most the largest
        // profit (every weight is at least 1); ten times that leaves room.
        Reformulators::KKT::BoundProviderMap dual_bounds(const Interdiction& t_instance) const {
            const double max_profit = *std::max_element(t_instance.profits.begin(), t_instance.profits.end());
            Reformulators::KKT::BoundProviderMap result;
            for (const auto& row : follower_rows) {
                result.set_ctr_dual_lb(row, -10. * max_profit);
            }
            return result;
        }
    };

    const Interdiction small_instance { { 6., 5., 4., 3. }, { 3., 2., 2., 1. }, 4., 1 };

    Interdiction random_instance(unsigned int t_seed) {
        std::mt19937 engine(t_seed);
        std::uniform_int_distribution<int> profit(1, 10), weight(1, 6), n_items(3, 5);
        Interdiction result;
        const int n = n_items(engine);
        double total_weight = 0.;
        for (int j = 0; j < n; ++j) {
            result.profits.push_back(profit(engine));
            result.weights.push_back(weight(engine));
            total_weight += result.weights.back();
        }
        result.capacity = std::floor(total_weight / 2.);
        result.budget = std::uniform_int_distribution<unsigned int>(1, 2)(engine);
        return result;
    }

}

TEST_CASE("MinMax::Dualize solves an LP interdiction game as an NLP", "[minmax-dualize]") {
    Game game(small_instance);
    const double expected = enumerate(small_instance);

    game.model.use(Bilevel::MinMax::Dualize(game.description).with_single_level_optimizer(SCIP()));
    game.model.optimize();

    REQUIRE(game.model.get_status() == Optimal);
    CHECK(game.model.get_best_obj() == Approx(expected));

    std::vector<bool> removed;
    for (const auto& x_j : game.x) { removed.push_back(game.model.get_var_primal(x_j) > .5); }
    CHECK(fractional_knapsack(small_instance, removed) == Approx(expected));
}

TEST_CASE("MinMax::Dualize KKT of continuous uncertainty recovers a worst-case point", "[minmax-dualize]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto u1 = model.add_var(0., 1., Continuous, 0., "u1");
    const auto u2 = model.add_var(0., 1., Continuous, 0., "u2");
    const auto y = model.add_var(0., 2., Continuous, 0., "y");
    model.add_ctr(u1 + u2 <= 1., "budget");
    const auto recourse = model.add_ctr(y - 2. * u1 - u2 >= 0., "recourse");
    description.make_lower_level(y);
    description.make_lower_level(recourse);
    model.set_obj_expr(.3 * u1 - y);
    description.set_lower_level_obj(y);

    auto dualize = Bilevel::MinMax::Dualize(description);
    dualize.with_single_level_optimizer(GLPK());
    dualize.with_bound_provider(Reformulators::KKT::BoundProviderConstant(10.));
    dualize.with_linearization(false);
    dualize.with_uncertainty_reformulation(Bilevel::MinMax::Dualize::UncertaintyReformulation::KKT_BigM);
    model.use(dualize);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(-1.7));
    CHECK(model.get_best_bound() == Approx(-1.7));
    CHECK(model.get_var_primal(u1) == Approx(1.));
    CHECK(model.get_var_primal(u2) == Approx(0.));
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(-1.7));
}

TEST_CASE("MinMax::Dualize builds the D-BEERS uncertainty bilevel model", "[minmax-dualize]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto u = model.add_var(0., 1., Continuous, 0., "u");
    const auto y = model.add_var(0., 2., Continuous, 0., "y");
    const auto recourse = model.add_ctr(y - u >= 0., "recourse");
    description.make_lower_level(y);
    description.make_lower_level(recourse);
    model.set_obj_expr(-y);
    description.set_lower_level_obj(y);

    auto [dual_bilevel, dual_description] =
        Bilevel::MinMax::Dualize::make_uncertainty_bilevel_model(model, description);
    dual_bilevel.use(Bilevel::KKT(dual_description)
        .with_sos1_constraints(true)
        .with_single_level_optimizer(SCIP()));
    dual_bilevel.optimize();
    REQUIRE(dual_bilevel.get_status() == Optimal);
    CHECK(dual_bilevel.get_best_obj() == Approx(-1.));
    CHECK(dual_bilevel.get_best_bound() == Approx(-1.));
}

TEST_CASE("MinMax::Dualize solves D-BEERS and recovers the original uncertainty", "[minmax-dualize]") {
    if (!Bilevel::Beers::is_available()) { SKIP("Beers C API is unavailable"); }
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto u = model.add_var(0., 1., Continuous, 0., "u");
    const auto y = model.add_var(0., 2., Continuous, 0., "y");
    const auto recourse = model.add_ctr(y - u >= 0., "recourse");
    description.make_lower_level(y);
    description.make_lower_level(recourse);
    model.set_obj_expr(-y);
    description.set_lower_level_obj(y);

    auto dualize = Bilevel::MinMax::Dualize(description);
    dualize.with_single_level_optimizer(SCIP());
    dualize.with_uncertainty_optimizer(Bilevel::Beers());
    dualize.with_uncertainty_reformulation(Bilevel::MinMax::Dualize::UncertaintyReformulation::Bilevel_BEERS);
    model.use(dualize);
    for (unsigned int solve = 0; solve < 2; ++solve) {
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(-1.));
        CHECK(model.get_best_bound() == Approx(-1.));
        CHECK(model.get_var_primal(u) == Approx(1.));
        CHECK(model.get_var_primal(y) == Approx(1.));
    }
}

TEST_CASE("MinMax::Dualize preserves affine leader-only objective uncertainty", "[minmax-dualize]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto u = model.add_var(0., 1., Binary, 0., "u");
    const auto y = model.add_var(0., 2., Continuous, 0., "y");
    const auto recourse = model.add_ctr(y - u >= 0., "recourse");
    description.make_lower_level(y);
    description.make_lower_level(recourse);
    model.set_obj_expr(.3 * u - y);
    description.set_lower_level_obj(y);

    auto dualize = Bilevel::MinMax::Dualize(description);
    dualize.with_single_level_optimizer(GLPK());
    dualize.with_bound_provider(Reformulators::KKT::BoundProviderConstant(10.));
    model.use(dualize);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(-.7));
    CHECK(model.get_best_bound() == Approx(-.7));
    CHECK(model.get_var_primal(u) == Approx(1.));
}

TEST_CASE("MinMax::Dualize solves an LP interdiction game as an NLP with bounds on the duals", "[minmax-dualize]") {
    Game game(small_instance);
    const double expected = enumerate(small_instance);

    game.model.use(Bilevel::MinMax::Dualize(game.description)
                           .with_single_level_optimizer(SCIP())
                           .with_bound_provider(game.dual_bounds(small_instance))
                           .with_linearization(false));
    game.model.optimize();

    REQUIRE(game.model.get_status() == Optimal);
    CHECK(game.model.get_best_obj() == Approx(expected));

    std::vector<bool> removed;
    for (const auto& x_j : game.x) { removed.push_back(game.model.get_var_primal(x_j) > .5); }
    CHECK(fractional_knapsack(small_instance, removed) == Approx(expected));
}

TEST_CASE("MinMax::Dualize solves an LP interdiction game as a linearized MILP", "[minmax-dualize]") {
    Game game(small_instance);
    const double expected = enumerate(small_instance);

    game.model.use(Bilevel::MinMax::Dualize(game.description)
                           .with_single_level_optimizer(GLPK())
                           .with_bound_provider(game.dual_bounds(small_instance)));
    game.model.optimize();

    REQUIRE(game.model.get_status() == Optimal);
    CHECK(game.model.get_best_obj() == Approx(expected));

    std::vector<bool> removed;
    for (const auto& x_j : game.x) { removed.push_back(game.model.get_var_primal(x_j) > .5); }
    CHECK(fractional_knapsack(small_instance, removed) == Approx(expected));
}

TEST_CASE("MinMax::Dualize translates objective constants", "[minmax-dualize]") {
    Game game(small_instance);
    game.model.set_obj_expr(game.model.get_obj_expr() + 7.);
    game.description.set_lower_level_obj(game.description.lower_level_obj() + 11.);

    const double expected = enumerate(small_instance) + 7.;

    SECTION("linearized") {
        game.model.use(Bilevel::MinMax::Dualize(game.description)
                               .with_single_level_optimizer(GLPK())
                               .with_bound_provider(game.dual_bounds(small_instance)));
    }
    SECTION("bilinear") {
        game.model.use(Bilevel::MinMax::Dualize(game.description)
                               .with_single_level_optimizer(SCIP()));
    }

    game.model.optimize();
    REQUIRE(game.model.get_status() == Optimal);
    CHECK(game.model.get_best_obj() == Approx(expected));
}

TEST_CASE("MinMax::Dualize agrees with enumeration on random LP interdiction games", "[minmax-dualize]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    const auto instance = random_instance(seed);
    const double expected = enumerate(instance);
    INFO("seed " << seed);

    SECTION("as an NLP with bounds on the duals") {
        Game game(instance);
        game.model.use(Bilevel::MinMax::Dualize(game.description)
                               .with_single_level_optimizer(SCIP())
                               .with_bound_provider(game.dual_bounds(instance))
                               .with_linearization(false));
        game.model.optimize();
        REQUIRE(game.model.get_status() == Optimal);
        CHECK(game.model.get_best_obj() == Approx(expected));
        CHECK(game.model.get_best_bound() <= expected + 1e-6);
    }

    SECTION("as a linearized MILP, solved by SCIP") {
        Game game(instance);
        game.model.use(Bilevel::MinMax::Dualize(game.description)
                               .with_single_level_optimizer(SCIP())
                               .with_bound_provider(game.dual_bounds(instance)));
        game.model.optimize();
        REQUIRE(game.model.get_status() == Optimal);
        CHECK(game.model.get_best_obj() == Approx(expected));
    }

    SECTION("as a linearized MILP, solved by GLPK") {
        Game game(instance);
        game.model.use(Bilevel::MinMax::Dualize(game.description)
                               .with_single_level_optimizer(GLPK())
                               .with_bound_provider(game.dual_bounds(instance)));
        game.model.optimize();
        REQUIRE(game.model.get_status() == Optimal);
        CHECK(game.model.get_best_obj() == Approx(expected));
    }
}

TEST_CASE("MinMax::Dualize rejects products of the duals with non-binary leader variables", "[minmax-dualize]") {
    Game game(small_instance);
    for (const auto& x_j : game.x) { game.model.set_var_type(x_j, Continuous); }

    game.model.use(Bilevel::MinMax::Dualize(game.description)
                           .with_single_level_optimizer(GLPK())
                           .with_bound_provider(game.dual_bounds(small_instance)));
    CHECK_THROWS_AS(game.model.optimize(), Exception);
}

TEST_CASE("MinMax::Dualize rejects a linearization without bounds on the duals", "[minmax-dualize]") {
    Game game(small_instance);
    CHECK_THROWS_AS(game.model.use(Bilevel::MinMax::Dualize(game.description)
                                           .with_single_level_optimizer(GLPK())
                                           .with_linearization(true)), Exception);
}

TEST_CASE("MinMax::Dualize rejects a linearization configured twice", "[minmax-dualize]") {
    Env env;
    Bilevel::Description description(env);
    auto dualize = Bilevel::MinMax::Dualize(description);
    dualize.with_linearization(false);
    CHECK_THROWS_AS(dualize.with_linearization(true), Exception);
}
