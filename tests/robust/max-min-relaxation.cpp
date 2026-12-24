//
// Created by henri on 16.12.26.
//
// The max-min relaxation in a branch-and-bound over the first-stage decisions (Robust::MaxMinRelaxation), on two-stage
// robust problems whose reference is computed by enumeration.
//
// Objective uncertainty with a continuous uncertainty set (Kurtz et al.): the facility problems of convexification.cpp,
// solved with critical-value column-and-constraint generation as node optimizer and branching on the convex combination
// given by the duals of its cuts.
//
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <optional>
#include <random>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinBranching.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/DantzigWolfe.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinHeuristics.h"
#include "idol/robust/optimizers/critical-value-column-and-constraint-generation/CriticalValueColumnAndConstraintGeneration.h"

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

TEST_CASE("Branching on the convex combination solves a facility problem with objective uncertainty", "[robust][max-min]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO("seed " << seed);
    const auto instance = random_instance(seed);
    const double expected = enumerate(instance);

    Robust::CriticalValueColumnAndConstraintGeneration node_optimizer;
    node_optimizer.with_master_optimizer(GLPK());
    node_optimizer.with_deterministic_optimizer(GLPK());

    const bool with_heuristic = GENERATE(false, true);
    INFO((with_heuristic ? "with" : "without") << " the fixed first-stage heuristic");

    auto branch_and_bound = BranchAndBound<Robust::MaxMin::NodeInfo>()
            .with_branching_rule(Robust::MaxMin::ConvexCombination())
            .with_node_selection_rule(BestBound());
    if (with_heuristic) {
        branch_and_bound.add_callback(Robust::MaxMin::FixedFirstStageHeuristic());
    }

    Problem problem(instance);
    problem.model.use(branch_and_bound
                      + Robust::MaxMinRelaxation(*problem.description, problem.stages)
                              .with_node_optimizer(node_optimizer));
    problem.model.optimize();

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(expected));

    // The facilities opened are optimal for the robust problem.
    const auto x = problem.open();
    CHECK(opening_cost(instance, x) + worst_case_recourse(instance, x) == Approx(expected));

    // The recourse depends on the uncertainty: it has no value.
    CHECK_THROWS_AS(problem.model.get_var_primal(problem.y.front()), Exception);
}


// Uncertainty in the constraints with binary uncertainty: the leader opens facilities (x), then the follower serves at
// least 1 + sum_i u_i of the open ones (y_j <= x_j), where u is binary with sum_i u_i <= Gamma. At most max_open
// facilities can be opened: with max_open < 1 + Gamma, no first-stage decision has a recourse in every scenario.
namespace {

    struct Demand {
        std::vector<double> opening_costs, serving_costs;
        unsigned int n_uncertain, gamma, max_open;
    };

    // The robust value of x: the worst scenario of the cheapest service, or +infinity if some scenario has none.
    double robust_value(const Demand& t_instance, unsigned int t_x) {
        const unsigned int n = t_instance.opening_costs.size();
        double result = 0.;
        for (unsigned int j = 0; j < n; ++j) { if (t_x & (1u << j)) { result += t_instance.opening_costs[j]; } }
        double worst = -Inf;
        for (unsigned int u = 0; u < (1u << t_instance.n_uncertain); ++u) {
            if ((unsigned int) __builtin_popcount(u) > t_instance.gamma) { continue; }
            const unsigned int demand = 1 + __builtin_popcount(u);
            double best = Inf;
            for (unsigned int y = 0; y < (1u << n); ++y) {
                if ((y & ~t_x) != 0 || (unsigned int) __builtin_popcount(y) < demand) { continue; }
                double cost = 0.;
                for (unsigned int j = 0; j < n; ++j) { if (y & (1u << j)) { cost += t_instance.serving_costs[j]; } }
                best = std::min(best, cost);
            }
            worst = std::max(worst, best);
        }
        return result + worst;
    }

    // The optimal value, +infinity if robust infeasible.
    double enumerate_demand(const Demand& t_instance) {
        const unsigned int n = t_instance.opening_costs.size();
        double best = Inf;
        for (unsigned int x = 0; x < (1u << n); ++x) {
            if ((unsigned int) __builtin_popcount(x) <= t_instance.max_open) {
                best = std::min(best, robust_value(t_instance, x));
            }
        }
        return best;
    }

    struct DemandProblem {
        Env env;
        Model model { env };
        Model uncertainty_set { env };
        Bilevel::Description stages { env };
        std::vector<Var> x, y, u;
        std::optional<Robust::Description> description;

        explicit DemandProblem(const Demand& t_instance) {
            const unsigned int n = t_instance.opening_costs.size();
            LinExpr<Var> n_open, n_served, n_raised, raise;
            for (unsigned int j = 0; j < n; ++j) {
                x.emplace_back(model.add_var(0., 1., Binary, t_instance.opening_costs[j], "x_" + std::to_string(j)));
                y.emplace_back(model.add_var(0., 1., Binary, t_instance.serving_costs[j], "y_" + std::to_string(j)));
                stages.make_lower_level(y.back());
                stages.make_lower_level(model.add_ctr(y[j] <= x[j], "link_" + std::to_string(j)));
                n_open += x.back();
                n_served += y.back();
            }
            model.add_ctr(std::move(n_open) <= t_instance.max_open, "max_open");
            const auto demand = model.add_ctr(std::move(n_served) >= 1., "demand");
            stages.make_lower_level(demand);

            for (unsigned int i = 0; i < t_instance.n_uncertain; ++i) {
                u.emplace_back(uncertainty_set.add_var(0., 1., Binary, 0., "u_" + std::to_string(i)));
                n_raised += u.back();
                raise += u.back();
            }
            uncertainty_set.add_ctr(std::move(n_raised) <= t_instance.gamma);

            description.emplace(uncertainty_set);
            description->set_uncertain_rhs(demand, raise); // sum_j y_j >= 1 + sum_i u_i
        }

        [[nodiscard]] unsigned int open() const {
            unsigned int result = 0;
            for (unsigned int j = 0; j < x.size(); ++j) {
                if (model.get_var_primal(x[j]) > .5) { result |= (1u << j); }
            }
            return result;
        }
    };

    Demand random_demand(unsigned int t_seed, bool t_feasible) {
        std::mt19937 engine(t_seed);
        std::uniform_int_distribution<int> cost(1, 10);
        Demand result;
        for (unsigned int j = 0; j < 4; ++j) {
            result.opening_costs.push_back(cost(engine));
            result.serving_costs.push_back(cost(engine));
        }
        result.n_uncertain = 2;
        result.gamma = std::uniform_int_distribution<unsigned int>(1, 2)(engine);
        result.max_open = t_feasible ? 4 : result.gamma; // 1 + gamma facilities are needed in the worst case
        return result;
    }

    // The node optimizer: critical-value column-and-constraint generation, or Dantzig-Wolfe.
    void solve_with_centroid(DemandProblem& t_problem, bool t_dantzig_wolfe, bool t_consensus = false,
                             const OptimizerFactory& t_solver = GLPK(), unsigned int t_n_threads = 1) {
        auto branch_and_bound = BranchAndBound<Robust::MaxMin::NodeInfo>()
                .with_branching_rule(Robust::MaxMin::Centroid())
                .with_node_selection_rule(BestBound())
                .with_n_threads(t_n_threads);
        if (t_consensus) {
            branch_and_bound.add_callback(Robust::MaxMin::ConsensusHeuristic().with_optimizer(t_solver));
        }
        auto relaxation = Robust::MaxMinRelaxation(*t_problem.description, t_problem.stages);
        if (t_dantzig_wolfe) {
            Robust::MaxMin::DantzigWolfe node_optimizer;
            node_optimizer.with_master_optimizer(t_solver);
            node_optimizer.with_sub_problem_optimizer(t_solver);
            relaxation.with_node_optimizer(node_optimizer);
        } else {
            Robust::CriticalValueColumnAndConstraintGeneration node_optimizer;
            node_optimizer.with_master_optimizer(t_solver);
            node_optimizer.with_deterministic_optimizer(t_solver);
            relaxation.with_node_optimizer(node_optimizer);
        }
        t_problem.model.use(branch_and_bound + relaxation);
        t_problem.model.optimize();
    }

}

TEST_CASE("Branching on the centroid solves a problem with binary uncertainty in the constraints", "[robust][max-min]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO("seed " << seed);
    const auto instance = random_demand(seed, true);
    const double expected = enumerate_demand(instance);

    const bool dantzig_wolfe = GENERATE(false, true);
    const bool consensus = GENERATE(false, true);
    INFO((dantzig_wolfe ? "Dantzig-Wolfe" : "critical-value CCG") << (consensus ? ", consensus heuristic" : ""));

    DemandProblem problem(instance);
    solve_with_centroid(problem, dantzig_wolfe, consensus);

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(expected));
    CHECK(robust_value(instance, problem.open()) == Approx(expected));
}

#ifdef IDOL_TEST_WITH_CPLEX
TEST_CASE("Branching on the centroid in parallel solves a problem with binary uncertainty in the constraints", "[parallel]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO("seed " << seed);
    const auto instance = random_demand(seed, true);
    const double expected = enumerate_demand(instance);

    const bool dantzig_wolfe = GENERATE(false, true);
    const bool consensus = GENERATE(false, true);
    const unsigned int n_threads = GENERATE(2u, 4u);
    INFO((dantzig_wolfe ? "Dantzig-Wolfe" : "critical-value CCG") << (consensus ? ", consensus heuristic" : "")
         << ", " << n_threads << " threads");

    DemandProblem problem(instance);
    solve_with_centroid(problem, dantzig_wolfe, consensus, Cplex(), n_threads);

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(expected));
    CHECK(robust_value(instance, problem.open()) == Approx(expected));
}
#endif

TEST_CASE("The max-min relaxation proves a problem with binary uncertainty in the constraints robust infeasible", "[robust][max-min]") {
    const unsigned int seed = GENERATE(range(0u, 5u));
    INFO("seed " << seed);
    const auto instance = random_demand(seed, false);
    REQUIRE(is_pos_inf(enumerate_demand(instance)));

    const bool dantzig_wolfe = GENERATE(false, true);
    INFO((dantzig_wolfe ? "Dantzig-Wolfe" : "critical-value CCG"));

    DemandProblem problem(instance);
    solve_with_centroid(problem, dantzig_wolfe);

    CHECK(problem.model.get_status() == Infeasible);
}


namespace {

    void solve_with_iis(DemandProblem& t_problem, const OptimizerFactory& t_master_optimizer) {
        Robust::MaxMin::DantzigWolfe node_optimizer;
        node_optimizer.with_master_optimizer(t_master_optimizer);
        node_optimizer.with_sub_problem_optimizer(GLPK());
        t_problem.model.use(BranchAndBound<Robust::MaxMin::NodeInfo>()
                                    .with_branching_rule(Robust::MaxMin::Centroid().with_iis(true))
                                    .with_node_selection_rule(BestBound())
                            + Robust::MaxMinRelaxation(*t_problem.description, t_problem.stages)
                                    .with_node_optimizer(node_optimizer));
        t_problem.model.optimize();
    }

}

// Without an IIS mechanism (GLPK), the rule falls back to the average of all the cuts.
TEST_CASE("Branching on the centroid of an IIS falls back to all the cuts without IIS", "[robust][max-min]") {
    const unsigned int seed = GENERATE(range(0u, 5u));
    INFO("seed " << seed);
    const auto instance = random_demand(seed, true);

    DemandProblem problem(instance);
    solve_with_iis(problem, GLPK());

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(enumerate_demand(instance)));
}

TEST_CASE("Branching on the centroid of an IIS computed by Gurobi", "[iis-gurobi]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO("seed " << seed);
    const auto instance = random_demand(seed, true);

    DemandProblem problem(instance);
    solve_with_iis(problem, Gurobi());

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(enumerate_demand(instance)));
    CHECK(robust_value(instance, problem.open()) == Approx(enumerate_demand(instance)));
}
