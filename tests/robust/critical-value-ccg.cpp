//
// Created by henri on 16.12.26.
//
// Critical-value column-and-constraint generation (Lozano and Borrero, 2025) on decision-dependent robust knapsacks
// (examples/robust/ddro-kp.example.cpp): the leader packs items (x) and protects some of them (y, within a budget); an
// adversary then raises the weight of up to Gamma unprotected items, item j by ceil(w_j / 2). The capacity must hold
// for every such raise. The reference enumerates (x, y): the worst raise takes the Gamma largest raises among the
// packed, unprotected items.
//
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <random>

#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/critical-value-column-and-constraint-generation/CriticalValueColumnAndConstraintGeneration.h"

using namespace idol;
using Catch::Approx;

namespace {

    struct Knapsack {
        std::vector<double> weights, profits;
        double capacity;
        unsigned int protection_budget, uncertainty_budget;
    };

    double raise(double t_weight) { return std::ceil(.5 * t_weight); }

    // The largest weight of the packed items x under the worst raise of the unprotected ones (y protects).
    double worst_weight(const Knapsack& t_instance, unsigned int t_x, unsigned int t_y) {
        double weight = 0.;
        std::vector<double> raises;
        for (unsigned int j = 0; j < t_instance.weights.size(); ++j) {
            if (!(t_x & (1u << j))) { continue; }
            weight += t_instance.weights[j];
            if (!(t_y & (1u << j))) { raises.push_back(raise(t_instance.weights[j])); }
        }
        std::sort(raises.begin(), raises.end(), std::greater<>());
        for (unsigned int k = 0; k < std::min<std::size_t>(t_instance.uncertainty_budget, raises.size()); ++k) {
            weight += raises[k];
        }
        return weight;
    }

    // The optimal value: min -profit over the robust feasible (x, y).
    double enumerate(const Knapsack& t_instance) {
        const unsigned int n = t_instance.weights.size();
        double best = 0.; // packing nothing is feasible
        for (unsigned int x = 0; x < (1u << n); ++x) {
            double profit = 0.;
            for (unsigned int j = 0; j < n; ++j) { if (x & (1u << j)) { profit += t_instance.profits[j]; } }
            for (unsigned int y = 0; y < (1u << n); ++y) {
                if ((unsigned int) __builtin_popcount(y) > t_instance.protection_budget) { continue; }
                if (worst_weight(t_instance, x, y) <= t_instance.capacity + 1e-9) {
                    best = std::min(best, -profit);
                }
            }
        }
        return best;
    }

    struct Problem {
        Env env;
        Model model { env };
        Model uncertainty_set { env };
        std::vector<Var> x, y, u;
        std::optional<Robust::Description> description;

        explicit Problem(const Knapsack& t_instance) {
            const unsigned int n = t_instance.weights.size();
            LinExpr<Var> weight, profit, protection, raised;
            for (unsigned int j = 0; j < n; ++j) {
                x.emplace_back(model.add_var(0., 1., Binary, 0., "x_" + std::to_string(j)));
                y.emplace_back(model.add_var(0., 1., Binary, 0., "y_" + std::to_string(j)));
                weight += t_instance.weights[j] * x.back();
                profit += t_instance.profits[j] * x.back();
                protection += y.back();
            }
            const auto capacity = model.add_ctr(std::move(weight) <= t_instance.capacity, "capacity");
            model.add_ctr(std::move(protection) <= t_instance.protection_budget, "protection");
            model.set_obj_expr(-1. * profit);

            // U(y) = { u binary : sum u <= Gamma, u_j <= 1 - y_j }, with y in the uncertainty set (decision-dependent).
            for (const auto& y_j : y) { uncertainty_set.add(y_j); }
            for (unsigned int j = 0; j < n; ++j) {
                u.emplace_back(uncertainty_set.add_var(0., 1., Binary, 0., "u_" + std::to_string(j)));
                raised += u.back();
                uncertainty_set.add_ctr(u[j] <= 1 - y[j]);
            }
            uncertainty_set.add_ctr(std::move(raised) <= t_instance.uncertainty_budget);

            description.emplace(uncertainty_set);
            for (unsigned int j = 0; j < n; ++j) {
                description->set_uncertain_mat_coeff(capacity, x[j], raise(t_instance.weights[j]) * u[j]);
            }
        }

        [[nodiscard]] unsigned int mask(const std::vector<Var>& t_vars) const {
            unsigned int result = 0;
            for (unsigned int j = 0; j < t_vars.size(); ++j) {
                if (model.get_var_primal(t_vars[j]) > .5) { result |= (1u << j); }
            }
            return result;
        }
    };

    const Knapsack small_instance { { 4., 7., 2., 9., 5. }, { 20., 35., 15., 40., 25. }, 15., 1, 2 };

    Knapsack random_instance(unsigned int t_seed) {
        std::mt19937 engine(t_seed);
        std::uniform_int_distribution<int> weight(1, 9), profit(5, 40);
        Knapsack result;
        double total = 0.;
        for (unsigned int j = 0; j < 5; ++j) {
            result.weights.push_back(weight(engine));
            result.profits.push_back(profit(engine));
            total += result.weights.back();
        }
        result.capacity = std::floor(total / 2.);
        result.protection_budget = std::uniform_int_distribution<unsigned int>(0, 2)(engine);
        result.uncertainty_budget = std::uniform_int_distribution<unsigned int>(1, 3)(engine);
        return result;
    }

    // Solves, then checks the optimal value against the enumeration, and that the point is robust feasible.
    void check(const Knapsack& t_instance, bool t_use_indicator) {
        Problem problem(t_instance);
        Robust::CriticalValueColumnAndConstraintGeneration ccg(*problem.description);
        ccg.with_master_optimizer(GLPK());
        ccg.with_deterministic_optimizer(GLPK());
        if (t_use_indicator) { ccg.with_indicator(true); }
        problem.model.use(ccg);
        problem.model.optimize();

        REQUIRE(problem.model.get_status() == Optimal);
        CHECK(problem.model.get_n_solutions() == 1);
        CHECK(problem.model.get_best_obj() == Approx(enumerate(t_instance)));
        CHECK(problem.model.get_best_bound() <= problem.model.get_best_obj() + 1e-6);

        const auto x = problem.mask(problem.x), y = problem.mask(problem.y);
        CHECK((unsigned int) __builtin_popcount(y) <= t_instance.protection_budget);
        CHECK(worst_weight(t_instance, x, y) <= t_instance.capacity + 1e-6);
    }

}

TEST_CASE("CVCCG solves a decision-dependent robust knapsack with critical-value variables", "[robust][cvccg]") {
    check(small_instance, false);
}

TEST_CASE("CVCCG solves a decision-dependent robust knapsack with indicator cuts", "[robust][cvccg]") {
    check(small_instance, true);
}

TEST_CASE("CVCCG agrees with enumeration on random decision-dependent robust knapsacks", "[robust][cvccg]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO("seed " << seed);
    const auto instance = random_instance(seed);

    SECTION("with critical-value variables") { check(instance, false); }
    SECTION("with indicator cuts") { check(instance, true); }
}

TEST_CASE("CVCCG rejects continuous linking variables", "[robust][cvccg]") {
    Problem problem(small_instance);
    for (const auto& y_j : problem.y) { problem.model.set_var_type(y_j, Continuous); }

    problem.model.use(Robust::CriticalValueColumnAndConstraintGeneration(*problem.description)
                              .with_master_optimizer(GLPK())
                              .with_deterministic_optimizer(GLPK()));
    CHECK_THROWS_AS(problem.model.optimize(), Exception);
}
