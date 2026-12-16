//
// Created by henri on 16.12.26.
//
// Robust::Convexification (Arslan, Detienne and Poss, 2021) on two-stage robust problems with objective uncertainty and
// a binary recourse: the leader opens facilities (x), then, knowing the costs, the follower serves at least k of the
// open ones (y_j <= x_j, sum y >= k) at cost (c + u)^T y, where u lies in a budgeted box.
//
//   min_x  f^T x + max_{u in U} min_{y in Y(x)} (c + u)^T y.
//
// The reference enumerates x, and computes the inner max-min over the (finitely many) points y^1, ..., y^K of Y(x) by
// the LP  max { t : t <= (c + u)^T y^k for all k, u in U }  (GLPK).
//
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <optional>
#include <random>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/convexification/Convexification.h"

using namespace idol;
using Catch::Approx;

namespace {

    struct Instance {
        std::vector<double> opening_costs, serving_costs, deviations;
        double uncertainty_budget;
        unsigned int min_served, max_open;
    };

    // max_{u in U} min_{y in Y(x)} (c + u)^T y, by an LP over the points of Y(x); +inf if Y(x) is empty.
    double worst_case_recourse(const Instance& t_instance, unsigned int t_x) {
        const unsigned int n = t_instance.serving_costs.size();

        std::vector<unsigned int> points;
        for (unsigned int y = 0; y < (1u << n); ++y) {
            if ((y & ~t_x) == 0 && (unsigned int) __builtin_popcount(y) >= t_instance.min_served) { points.push_back(y); }
        }
        if (points.empty()) { return Inf; }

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
        for (const auto y : points) {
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

    double opening_cost(const Instance& t_instance, unsigned int t_x) {
        double result = 0.;
        for (unsigned int j = 0; j < t_instance.opening_costs.size(); ++j) {
            if (t_x & (1u << j)) { result += t_instance.opening_costs[j]; }
        }
        return result;
    }

    double enumerate(const Instance& t_instance) {
        const unsigned int n = t_instance.opening_costs.size();
        double best = Inf;
        for (unsigned int x = 0; x < (1u << n); ++x) {
            if ((unsigned int) __builtin_popcount(x) > t_instance.max_open) { continue; }
            best = std::min(best, opening_cost(t_instance, x) + worst_case_recourse(t_instance, x));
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

    Robust::Convexification convexification(const Problem& t_problem) {
        auto result = Robust::Convexification(*t_problem.description, t_problem.stages);
        result.with_master_optimizer(GLPK::ContinuousRelaxation());
        result.with_sub_problem_optimizer(GLPK());
        result.with_integer_master_heuristic_optimizer(GLPK());
        return result;
    }

    void check(const Instance& t_instance) {
        Problem problem(t_instance);
        problem.model.use(convexification(problem));
        problem.model.optimize();

        const double expected = enumerate(t_instance);
        REQUIRE(problem.model.get_status() == Optimal);
        CHECK(problem.model.get_best_obj() == Approx(expected));
        CHECK(problem.model.get_best_bound() <= problem.model.get_best_obj() + 1e-6);

        // The facilities opened are optimal for the robust problem.
        const auto x = problem.open();
        CHECK(opening_cost(t_instance, x) + worst_case_recourse(t_instance, x) == Approx(expected));
    }

    Instance random_instance(unsigned int t_seed) {
        std::mt19937 engine(t_seed);
        std::uniform_int_distribution<int> cost(1, 10), deviation(0, 8);
        Instance result;
        for (unsigned int j = 0; j < 4; ++j) {
            result.opening_costs.push_back(cost(engine));
            result.serving_costs.push_back(cost(engine));
            result.deviations.push_back(deviation(engine));
        }
        result.uncertainty_budget = std::uniform_int_distribution<int>(0, 10)(engine);
        result.min_served = std::uniform_int_distribution<unsigned int>(1, 2)(engine);
        result.max_open = 3;
        return result;
    }

}

TEST_CASE("Convexification solves a facility problem with objective uncertainty and a binary recourse", "[robust][convexification]") {
    check(Instance { { 3., 2., 4., 1. }, { 2., 3., 1., 4. }, { 4., 4., 4., 4. }, 4., 2, 3 });
}

TEST_CASE("Convexification agrees with enumeration on random instances", "[robust][convexification]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO("seed " << seed);
    check(random_instance(seed));
}

