//
// Created by henri on 22.12.26.
//
// The Lagrangian cut generation of Lefebvre, Malaguti and Monaci (2024) as the node optimizer of the max-min relaxation
// (Robust::MaxMin::LagrangianCutGeneration), on two-stage facility problems with binary uncertainty whose reference is
// computed by enumeration. The leader opens facilities (x); the follower assigns customers to open facilities (y) under
// capacities, at a cost minus a profit, and at least min_open facilities must be open (else the recourse is infeasible).
// The uncertainty xi (binary, sum_i xi_i <= Gamma) disrupts facilities, in one of three ways:
//   - disruption: y_ij <= 1 - xi_i (a disrupted facility serves no one);
//   - loss: y_ij - z_ij <= 1 - xi_i with a cost on z_ij >= 0 (serving from a disrupted facility costs more);
//   - objective: the profit of an assignment to a disrupted facility is lost (uncertain cost p_j xi_i on y_ij).
//
// The master solver is chosen at compile time (OPTIMIZER, a factory with universal callbacks).
//
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <optional>
#include <random>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinBranching.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinHeuristics.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/LagrangianCutGeneration.h"

#ifndef OPTIMIZER
#define OPTIMIZER GLPK
#endif

using namespace idol;
using Catch::Approx;

namespace {

    enum class Variant { Disruption, Loss, Objective };

    constexpr unsigned int n_facilities = 3, n_customers = 3;

    struct Instance {
        Variant variant;
        std::vector<double> opening_costs, capacities, demands, profits;
        std::vector<std::vector<double>> costs, losses; // [i][j]
        unsigned int gamma, min_open;
        bool covering = false; // customer 0 must be served by facility 0 or 1 (y_00 + y_10 >= 1)
    };

    Instance random_instance(unsigned int t_seed, Variant t_variant, bool t_feasible = true) {
        std::mt19937 engine(t_seed);
        auto uniform = [&](int t_min, int t_max) { return (double) std::uniform_int_distribution<int>(t_min, t_max)(engine); };
        Instance result;
        result.variant = t_variant;
        for (unsigned int i = 0; i < n_facilities; ++i) {
            result.opening_costs.push_back(uniform(1, 10));
            result.capacities.push_back(uniform(3, 8));
            result.costs.emplace_back();
            result.losses.emplace_back();
            for (unsigned int j = 0; j < n_customers; ++j) {
                result.costs[i].push_back(uniform(1, 8));
                result.losses[i].push_back(uniform(0, 12));
            }
        }
        for (unsigned int j = 0; j < n_customers; ++j) {
            result.demands.push_back(uniform(1, 5));
            result.profits.push_back(uniform(5, 20));
        }
        result.gamma = (unsigned int) uniform(1, 2);
        result.min_open = t_feasible ? (unsigned int) uniform(0, 2) : n_facilities + 2;
        return result;
    }

    // min_y of the recourse for x and xi, by enumeration; +infinity if infeasible.
    double recourse(const Instance& t_instance, unsigned int t_x, unsigned int t_xi) {
        if ((unsigned int) __builtin_popcount(t_x) + 1 < t_instance.min_open) { return Inf; } // sum x + w >= min_open, w <= 1
        double best = Inf;
        for (unsigned int y = 0; y < (1u << (n_facilities * n_customers)); ++y) {
            auto assigned = [&](unsigned int i, unsigned int j) { return (y >> (i * n_customers + j)) & 1u; };
            bool feasible = true;
            double cost = 0.;
            for (unsigned int j = 0; j < n_customers && feasible; ++j) {
                unsigned int n = 0;
                for (unsigned int i = 0; i < n_facilities; ++i) { n += assigned(i, j); }
                feasible = n <= 1;
            }
            for (unsigned int i = 0; i < n_facilities && feasible; ++i) {
                const bool open = (t_x >> i) & 1u, disrupted = (t_xi >> i) & 1u;
                double load = 0.;
                for (unsigned int j = 0; j < n_customers; ++j) {
                    if (!assigned(i, j)) { continue; }
                    load += t_instance.demands[j];
                    cost += t_instance.costs[i][j] - t_instance.profits[j];
                    if (disrupted) {
                        switch (t_instance.variant) {
                            case Variant::Disruption: feasible = false; break;
                            case Variant::Loss: cost += t_instance.losses[i][j]; break;
                            case Variant::Objective: cost += t_instance.profits[j]; break;
                        }
                    }
                }
                feasible = feasible && load <= (open ? t_instance.capacities[i] : 0.);
            }
            if (t_instance.covering && !assigned(0, 0) && !assigned(1, 0)) { feasible = false; }
            if (feasible) { best = std::min(best, cost); }
        }
        return best;
    }

    double robust_value(const Instance& t_instance, unsigned int t_x) {
        double worst = -Inf;
        for (unsigned int xi = 0; xi < (1u << n_facilities); ++xi) {
            if ((unsigned int) __builtin_popcount(xi) <= t_instance.gamma) {
                worst = std::max(worst, recourse(t_instance, t_x, xi));
            }
        }
        double result = worst;
        for (unsigned int i = 0; i < n_facilities; ++i) { if ((t_x >> i) & 1u) { result += t_instance.opening_costs[i]; } }
        return result;
    }

    double enumerate(const Instance& t_instance) {
        double best = Inf;
        for (unsigned int x = 0; x < (1u << n_facilities); ++x) { best = std::min(best, robust_value(t_instance, x)); }
        return best;
    }

    struct Problem {
        Env env;
        Model model { env };
        Model uncertainty_set { env };
        Bilevel::Description stages { env };
        std::vector<Var> x, xi;
        std::vector<std::vector<Var>> y;
        std::optional<Robust::Description> description;

        explicit Problem(const Instance& t_instance) {
            LinExpr<Var> n_open, budget;
            y.resize(n_facilities);
            for (unsigned int i = 0; i < n_facilities; ++i) {
                x.emplace_back(model.add_var(0., 1., Binary, t_instance.opening_costs[i], "x_" + std::to_string(i)));
                n_open += x.back();
                for (unsigned int j = 0; j < n_customers; ++j) {
                    const double cost = t_instance.costs[i][j] - t_instance.profits[j];
                    y[i].emplace_back(model.add_var(0., 1., Binary, cost, "y_" + std::to_string(i) + "_" + std::to_string(j)));
                    stages.make_lower_level(y[i].back());
                }
            }
            const auto w = model.add_var(0., 1., Continuous, 0., "w");
            stages.make_lower_level(w);
            stages.make_lower_level(model.add_ctr(std::move(n_open) + w >= t_instance.min_open, "min_open"));

            for (unsigned int i = 0; i < n_facilities; ++i) {
                LinExpr<Var> load;
                for (unsigned int j = 0; j < n_customers; ++j) { load += t_instance.demands[j] * y[i][j]; }
                stages.make_lower_level(model.add_ctr(std::move(load) <= t_instance.capacities[i] * x[i], "capacity_" + std::to_string(i)));
            }
            for (unsigned int j = 0; j < n_customers; ++j) {
                LinExpr<Var> n_assigned;
                for (unsigned int i = 0; i < n_facilities; ++i) { n_assigned += y[i][j]; }
                stages.make_lower_level(model.add_ctr(std::move(n_assigned) <= 1, "assignment_" + std::to_string(j)));
            }

            for (unsigned int i = 0; i < n_facilities; ++i) {
                xi.emplace_back(uncertainty_set.add_var(0., 1., Binary, 0., "xi_" + std::to_string(i)));
                budget += xi.back();
            }
            uncertainty_set.add_ctr(std::move(budget) <= t_instance.gamma);
            description.emplace(uncertainty_set);

            for (unsigned int i = 0; i < n_facilities; ++i) {
                for (unsigned int j = 0; j < n_customers; ++j) {
                    const auto name = std::to_string(i) + "_" + std::to_string(j);
                    switch (t_instance.variant) {
                        case Variant::Disruption: {
                            const auto row = model.add_ctr(y[i][j] <= 1, "disruption_" + name);
                            stages.make_lower_level(row);
                            description->set_uncertain_rhs(row, -1. * xi[i]); // y_ij <= 1 - xi_i
                            break;
                        }
                        case Variant::Loss: {
                            // z is bounded with copies (the range of the costs on P must be bounded), free above otherwise.
                            const auto z = model.add_var(0., t_instance.covering ? 1. : Inf, Continuous, t_instance.losses[i][j], "z_" + name);
                            stages.make_lower_level(z);
                            const auto row = model.add_ctr(y[i][j] - z <= 1, "disruption_" + name);
                            stages.make_lower_level(row);
                            description->set_uncertain_rhs(row, -1. * xi[i]); // y_ij - z_ij <= 1 - xi_i
                            break;
                        }
                        case Variant::Objective:
                            description->set_uncertain_obj(y[i][j], t_instance.profits[j] * xi[i]);
                            break;
                    }
                }
            }
            if (t_instance.covering) {
                stages.make_lower_level(model.add_ctr(y[0][0] + y[1][0] >= 1, "covering"));
            }
        }

        [[nodiscard]] unsigned int open() const {
            unsigned int result = 0;
            for (unsigned int i = 0; i < x.size(); ++i) {
                if (model.get_var_primal(x[i]) > .5) { result |= (1u << i); }
            }
            return result;
        }

        void solve(bool t_rounding, bool t_iis = false, unsigned int t_n_threads = 1) {
            Robust::MaxMin::LagrangianCutGeneration node_optimizer;
            node_optimizer.with_master_optimizer(OPTIMIZER());
            node_optimizer.with_separation_optimizer(OPTIMIZER());
            auto branch_and_bound = BranchAndBound<Robust::MaxMin::NodeInfo>()
                    .with_branching_rule(Robust::MaxMin::Centroid().with_iis(t_iis))
                    .with_node_selection_rule(BestBound())
                    .with_n_threads(t_n_threads);
            if (t_rounding) {
                branch_and_bound.add_callback(Robust::MaxMin::RoundingHeuristic());
            }
            model.use(branch_and_bound
                      + Robust::MaxMinRelaxation(*description, stages).with_node_optimizer(node_optimizer));
            model.optimize();
        }
    };

    const char* name(Variant t_variant) {
        switch (t_variant) {
            case Variant::Disruption: return "disruption";
            case Variant::Loss: return "loss";
            case Variant::Objective: return "objective";
        }
        return "";
    }

}

TEST_CASE("The Lagrangian cut generation solves facility problems with binary uncertainty", "[robust][max-min][lagrangian]") {
    const auto variant = GENERATE(Variant::Disruption, Variant::Loss, Variant::Objective);
    const unsigned int seed = GENERATE(range(0u, 10u));
    const bool rounding = GENERATE(false, true);
    INFO(name(variant) << ", seed " << seed << (rounding ? ", rounding heuristic" : ""));

    const auto instance = random_instance(seed, variant);
    const double expected = enumerate(instance);
    REQUIRE(!is_pos_inf(expected));

    Problem problem(instance);
    problem.solve(rounding);

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(expected));
    CHECK(robust_value(instance, problem.open()) == Approx(expected));
}

#ifndef OPTIMIZER_IS_GLPK // GLPK keeps its memory per thread
TEST_CASE("The Lagrangian cut generation solves facility problems with binary uncertainty in parallel", "[robust][max-min][lagrangian][parallel]") {
    const auto variant = GENERATE(Variant::Disruption, Variant::Loss, Variant::Objective);
    const unsigned int seed = GENERATE(range(0u, 5u));
    const unsigned int n_threads = GENERATE(2u, 4u);
    const bool rounding = GENERATE(false, true);
    const bool iis = GENERATE(false, true);
    INFO(name(variant) << ", seed " << seed << ", " << n_threads << " threads" << (rounding ? ", rounding heuristic" : "") << (iis ? ", IIS" : ""));

    const auto instance = random_instance(seed, variant);
    const double expected = enumerate(instance);
    REQUIRE(!is_pos_inf(expected));

    Problem problem(instance);
    problem.solve(rounding, iis, n_threads);

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(expected));
    CHECK(robust_value(instance, problem.open()) == Approx(expected));
}
#endif

TEST_CASE("The Lagrangian cut generation proves facility problems robust infeasible", "[robust][max-min][lagrangian]") {
    const auto variant = GENERATE(Variant::Disruption, Variant::Loss, Variant::Objective);
    const unsigned int seed = GENERATE(range(0u, 3u));
    INFO(name(variant) << ", seed " << seed);

    const auto instance = random_instance(seed, variant, false);
    REQUIRE(is_pos_inf(enumerate(instance)));

    Problem problem(instance);
    problem.solve(true);

    CHECK(problem.model.get_status() == Infeasible);
}

#ifndef OPTIMIZER_IS_GLPK
TEST_CASE("The Lagrangian cut generation with branching on the centroid of an IIS", "[robust][max-min][lagrangian]") {
    const auto variant = GENERATE(Variant::Disruption, Variant::Loss);
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO(name(variant) << ", seed " << seed);

    const auto instance = random_instance(seed, variant);
    const double expected = enumerate(instance);

    Problem problem(instance);
    problem.solve(true, true);

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(expected));
    CHECK(robust_value(instance, problem.open()) == Approx(expected));
}
#endif

// y_00 and y_10 appear in a covering constraint: the penalty of their interdiction constraints cannot be proved exact,
// and these constraints are handled with copies of the decisions.
TEST_CASE("The Lagrangian cut generation copies the decisions of the interdiction constraints it cannot penalize exactly", "[robust][max-min][lagrangian]") {
    const auto variant = GENERATE(Variant::Disruption, Variant::Loss);
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO(name(variant) << ", seed " << seed);

    auto instance = random_instance(seed, variant);
    instance.covering = true;
    const double expected = enumerate(instance);

    Problem problem(instance);
    problem.solve(true);

    if (is_pos_inf(expected)) {
        CHECK(problem.model.get_status() == Infeasible);
    } else {
        REQUIRE(problem.model.get_status() == Optimal);
        CHECK(problem.model.get_best_obj() == Approx(expected));
        CHECK(robust_value(instance, problem.open()) == Approx(expected));
    }
}

// Right-hand side uncertainty in a covering constraint: the leader opens facilities (x), then the follower serves at
// least 1 + sum_i u_i of the open ones (y_j <= x_j), where u is binary with sum_i u_i <= Gamma; at most max_open can be
// opened (robust infeasible if max_open < 1 + Gamma). The decisions are copied (Section 2.2 of the paper).
namespace {

    struct Demand {
        std::vector<double> opening_costs, serving_costs;
        unsigned int n_uncertain, gamma, max_open;
    };

    double demand_value(const Demand& t_instance, unsigned int t_x) {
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

    double enumerate_demand(const Demand& t_instance) {
        double best = Inf;
        for (unsigned int x = 0; x < (1u << t_instance.opening_costs.size()); ++x) {
            if ((unsigned int) __builtin_popcount(x) <= t_instance.max_open) { best = std::min(best, demand_value(t_instance, x)); }
        }
        return best;
    }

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
        result.max_open = t_feasible ? 4 : result.gamma;
        return result;
    }

    // Solves the demand problem; returns the status, the value and the open facilities.
    std::tuple<SolutionStatus, double, unsigned int> solve_demand(const Demand& t_instance) {
        Env env;
        Model model(env), uncertainty_set(env);
        Bilevel::Description stages(env);
        std::vector<Var> x;
        LinExpr<Var> n_open, n_served, raise;
        for (unsigned int j = 0; j < t_instance.opening_costs.size(); ++j) {
            x.emplace_back(model.add_var(0., 1., Binary, t_instance.opening_costs[j], "x_" + std::to_string(j)));
            const auto y = model.add_var(0., 1., Binary, t_instance.serving_costs[j], "y_" + std::to_string(j));
            stages.make_lower_level(y);
            stages.make_lower_level(model.add_ctr(y <= x.back(), "link_" + std::to_string(j)));
            n_open += x.back();
            n_served += y;
        }
        model.add_ctr(std::move(n_open) <= t_instance.max_open, "max_open");
        const auto demand = model.add_ctr(std::move(n_served) >= 1., "demand");
        stages.make_lower_level(demand);
        LinExpr<Var> budget;
        for (unsigned int i = 0; i < t_instance.n_uncertain; ++i) {
            const auto u = uncertainty_set.add_var(0., 1., Binary, 0., "u_" + std::to_string(i));
            budget += u;
            raise += u;
        }
        uncertainty_set.add_ctr(std::move(budget) <= t_instance.gamma);
        Robust::Description description(uncertainty_set);
        description.set_uncertain_rhs(demand, raise);

        Robust::MaxMin::LagrangianCutGeneration node_optimizer;
        node_optimizer.with_master_optimizer(OPTIMIZER());
        node_optimizer.with_separation_optimizer(OPTIMIZER());
        auto branch_and_bound = BranchAndBound<Robust::MaxMin::NodeInfo>()
                .with_branching_rule(Robust::MaxMin::Centroid())
                .with_node_selection_rule(BestBound());
        branch_and_bound.add_callback(Robust::MaxMin::RoundingHeuristic());
        model.use(branch_and_bound + Robust::MaxMinRelaxation(description, stages).with_node_optimizer(node_optimizer));
        model.optimize();

        unsigned int open = 0;
        if (model.get_status() == Optimal) {
            for (unsigned int j = 0; j < x.size(); ++j) { if (model.get_var_primal(x[j]) > .5) { open |= (1u << j); } }
        }
        return { model.get_status(), model.get_status() == Optimal ? model.get_best_obj() : Inf, open };
    }

}

TEST_CASE("The Lagrangian cut generation solves a problem with right-hand side uncertainty in a covering constraint", "[robust][max-min][lagrangian]") {
    const unsigned int seed = GENERATE(range(0u, 10u));
    INFO("seed " << seed);
    const auto instance = random_demand(seed, true);
    const double expected = enumerate_demand(instance);

    const auto [status, value, open] = solve_demand(instance);

    REQUIRE(status == Optimal);
    CHECK(value == Approx(expected));
    CHECK(demand_value(instance, open) == Approx(expected));
}

TEST_CASE("The Lagrangian cut generation proves a problem with right-hand side uncertainty robust infeasible", "[robust][max-min][lagrangian]") {
    const unsigned int seed = GENERATE(range(0u, 5u));
    INFO("seed " << seed);
    const auto instance = random_demand(seed, false);
    REQUIRE(is_pos_inf(enumerate_demand(instance)));

    CHECK(std::get<0>(solve_demand(instance)) == Infeasible);
}
