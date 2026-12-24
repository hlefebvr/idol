//
// Created by henri on 22.12.26.
//
// Robust::KAdaptabilityBranchAndBound (Subramanyam, Gounaris and Wiesemann, 2020) on the facility problem of the
// convexification test: the leader opens facilities (x), then, knowing the costs, the follower serves at least k of
// the open ones (y_j <= x_j, sum y >= k) at cost (c + u)^T y, where u lies in a budgeted box. With K policies,
//
//   min_x  f^T x + min_{y^1, ..., y^K in Y(x)} max_{u in U} min_k (c + u)^T y^k.
//
// The reference enumerates x and the sets of K points of Y(x), and computes the max-min by the LP
// max { t : t <= (c + u)^T y^k for all k, u in U } (GLPK).
//
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <optional>
#include <random>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Optimizers_Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/k-adaptability/KAdaptabilityBranchAndBound.h"

using namespace idol;
using Catch::Approx;

namespace {

    struct Instance {
        std::vector<double> opening_costs, serving_costs, deviations;
        double uncertainty_budget;
        unsigned int min_served, max_open;
    };

    // max_{u in U} min_{y in t_points} (c + u)^T y, by an LP.
    double worst_case(const Instance& t_instance, const std::vector<unsigned int>& t_points) {
        const unsigned int n = t_instance.serving_costs.size();

        Env env;
        Model model(env);
        const auto t = model.add_var(-Inf, Inf, Continuous, -1., "t");
        std::vector<Var> u;
        LinExpr<Var> budget;
        for (unsigned int j = 0; j < n; ++j) {
            u.emplace_back(model.add_var(0., t_instance.deviations[j], Continuous, 0., "u_" + std::to_string(j)));
            budget += u.back();
        }
        model.add_ctr(std::move(budget) <= t_instance.uncertainty_budget);
        for (const auto y : t_points) {
            AffExpr<Var> cost;
            for (unsigned int j = 0; j < n; ++j) {
                if (y & (1u << j)) { cost += t_instance.serving_costs[j] + u[j]; }
            }
            model.add_ctr(t <= std::move(cost));
        }
        model.use(GLPK());
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        return -model.get_best_obj();
    }

    // The best worst case over the sets of min(K, |Y(x)|) points of Y(x); +inf if Y(x) is empty.
    double k_adaptable_recourse(const Instance& t_instance, unsigned int t_x, unsigned int t_n_policies) {
        const unsigned int n = t_instance.serving_costs.size();

        std::vector<unsigned int> points;
        for (unsigned int y = 0; y < (1u << n); ++y) {
            if ((y & ~t_x) == 0 && (unsigned int) __builtin_popcount(y) >= t_instance.min_served) { points.push_back(y); }
        }
        if (points.empty()) { return Inf; }

        const unsigned int size = std::min<unsigned int>(t_n_policies, points.size());
        double best = Inf;
        for (unsigned int subset = 0; subset < (1u << points.size()); ++subset) {
            if ((unsigned int) __builtin_popcount(subset) != size) { continue; }
            std::vector<unsigned int> policies;
            for (unsigned int i = 0; i < points.size(); ++i) {
                if (subset & (1u << i)) { policies.push_back(points[i]); }
            }
            best = std::min(best, worst_case(t_instance, policies));
        }
        return best;
    }

    double opening_cost(const Instance& t_instance, unsigned int t_x) {
        double result = 0.;
        for (unsigned int j = 0; j < t_instance.opening_costs.size(); ++j) {
            if (t_x & (1u << j)) { result += t_instance.opening_costs[j]; }
        }
        return result;
    }

    double enumerate(const Instance& t_instance, unsigned int t_n_policies) {
        const unsigned int n = t_instance.opening_costs.size();
        double best = Inf;
        for (unsigned int x = 0; x < (1u << n); ++x) {
            if ((unsigned int) __builtin_popcount(x) > t_instance.max_open) { continue; }
            best = std::min(best, opening_cost(t_instance, x) + k_adaptable_recourse(t_instance, x, t_n_policies));
        }
        return best;
    }

    struct Problem {
        Env env;
        Model model { env };
        Model uncertainty_set { env };
        Bilevel::Description stages { env };
        std::vector<Var> x, y, u;
        std::optional<Robust::Description> description;

        explicit Problem(const Instance& t_instance) {
            const unsigned int n = t_instance.opening_costs.size();
            LinExpr<Var> n_open, n_served, budget;
            for (unsigned int j = 0; j < n; ++j) {
                x.emplace_back(model.add_var(0., 1., Binary, t_instance.opening_costs[j], "x_" + std::to_string(j)));
                y.emplace_back(model.add_var(0., 1., Binary, t_instance.serving_costs[j], "y_" + std::to_string(j)));
                stages.make_lower_level(y.back());
                n_open += x.back();
                n_served += y.back();
                stages.make_lower_level(model.add_ctr(y[j] <= x[j], "link_" + std::to_string(j)));
            }
            model.add_ctr(std::move(n_open) <= t_instance.max_open, "max_open");
            stages.make_lower_level(model.add_ctr(std::move(n_served) >= t_instance.min_served, "min_served"));

            for (unsigned int j = 0; j < n; ++j) {
                u.emplace_back(uncertainty_set.add_var(0., t_instance.deviations[j], Continuous, 0., "u_" + std::to_string(j)));
                budget += u.back();
            }
            uncertainty_set.add_ctr(std::move(budget) <= t_instance.uncertainty_budget);

            description.emplace(uncertainty_set);
            for (unsigned int j = 0; j < n; ++j) {
                description->set_uncertain_obj(y[j], u[j]);
            }
        }

        [[nodiscard]] unsigned int open() const {
            unsigned int result = 0;
            for (unsigned int j = 0; j < x.size(); ++j) {
                if (model.get_var_primal(x[j]) > .5) { result |= (1u << j); }
            }
            return result;
        }
    };

    enum class Mode { BranchAndBoundOfIdol, BranchAndCutOfCplex };

    Robust::KAdaptabilityBranchAndBound k_adaptability(const Problem& t_problem, unsigned int t_n_policies, Mode t_mode, bool t_warm_start) {
        auto result = Robust::KAdaptabilityBranchAndBound(*t_problem.description, t_problem.stages, t_n_policies);
        if (t_mode == Mode::BranchAndCutOfCplex) {
            result.with_optimizer(Cplex());
            result.with_separation_optimizer(Cplex());
        } else {
            result.with_optimizer(BranchAndBound<Robust::KAdaptability::NodeInfo>()
                                          .with_node_optimizer(GLPK::ContinuousRelaxation())
                                          .with_node_selection_rule(BestBound()));
            result.with_separation_optimizer(GLPK());
        }
        result.with_static_warm_start(t_warm_start);
        result.with_time_limit(60);
        return result;
    }

    void check(const Instance& t_instance, unsigned int t_n_policies, Mode t_mode, bool t_warm_start) {
        Problem problem(t_instance);
        problem.model.use(k_adaptability(problem, t_n_policies, t_mode, t_warm_start));
        problem.model.optimize();

        const double expected = enumerate(t_instance, t_n_policies);
        REQUIRE(problem.model.get_status() == Optimal);
        CHECK(problem.model.get_best_obj() == Approx(expected).epsilon(1e-4));
        CHECK(problem.model.get_best_bound() <= problem.model.get_best_obj() + 1e-6);

        // The facilities opened are optimal for the K-adaptable problem.
        const auto x = problem.open();
        CHECK(opening_cost(t_instance, x) + k_adaptable_recourse(t_instance, x, t_n_policies) == Approx(expected).epsilon(1e-4));
    }

    // Cheap facilities and large deviations, so that more policies often give better worst cases.
    Instance random_instance(unsigned int t_seed) {
        std::mt19937 engine(t_seed);
        std::uniform_int_distribution<int> opening_cost(0, 3), serving_cost(1, 10), deviation(2, 10);
        Instance result;
        for (unsigned int j = 0; j < 4; ++j) {
            result.opening_costs.push_back(opening_cost(engine));
            result.serving_costs.push_back(serving_cost(engine));
            result.deviations.push_back(deviation(engine));
        }
        result.uncertainty_budget = std::uniform_int_distribution<int>(2, 10)(engine);
        result.min_served = std::uniform_int_distribution<unsigned int>(1, 2)(engine);
        result.max_open = 3;
        return result;
    }

}

// Free facilities, unit serving costs and a budget of 1: the adversary splits the budget over the K served
// facilities, so that the worst case is 1 + 1/K (at most three facilities are open).
const Instance splitting_instance { { 0., 0., 0., 0. }, { 1., 1., 1., 1. }, { 10., 10., 10., 10. }, 1., 1, 3 };

TEST_CASE("K-adaptability with the branch-and-bound of idol improves with K", "[robust][k-adaptability][free-solver]") {
    const unsigned int n_policies = GENERATE(1u, 2u, 3u);
    INFO("K = " << n_policies);
    CHECK(enumerate(splitting_instance, n_policies) == Approx(1. + 1. / n_policies));
    check(splitting_instance, n_policies, Mode::BranchAndBoundOfIdol, true);
}

TEST_CASE("K-adaptability with the branch-and-bound of idol agrees with enumeration", "[robust][k-adaptability][free-solver]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    const unsigned int n_policies = GENERATE(1u, 2u, 3u);
    const bool warm_start = GENERATE(true, false);
    INFO("seed " << seed << ", K = " << n_policies << ", warm start " << warm_start);
    check(random_instance(seed), n_policies, Mode::BranchAndBoundOfIdol, warm_start);
}

TEST_CASE("K-adaptability with the branch-and-cut of CPLEX improves with K", "[robust][k-adaptability][cplex]") {
    if (!Optimizers::Cplex::is_available()) {
        SKIP("CPLEX is not available.");
    }
    const unsigned int n_policies = GENERATE(1u, 2u, 3u);
    INFO("K = " << n_policies);
    check(splitting_instance, n_policies, Mode::BranchAndCutOfCplex, true);
}

TEST_CASE("K-adaptability with the branch-and-cut of CPLEX agrees with enumeration", "[robust][k-adaptability][cplex]") {
    if (!Optimizers::Cplex::is_available()) {
        SKIP("CPLEX is not available.");
    }
    const unsigned int seed = GENERATE(range(0u, 10u));
    const unsigned int n_policies = GENERATE(1u, 2u, 3u);
    const bool warm_start = GENERATE(true, false);
    INFO("seed " << seed << ", K = " << n_policies << ", warm start " << warm_start);
    check(random_instance(seed), n_policies, Mode::BranchAndCutOfCplex, warm_start);
}
