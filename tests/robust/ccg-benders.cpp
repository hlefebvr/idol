#include <catch2/catch_all.hpp>
#include <optional>
#include <random>
#include <vector>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/BendersSeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/UnifiedSeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/RecourseCopies.h"
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.h"
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/InexactMaster.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/padm/PADM.h"

using namespace idol;
using Catch::Approx;

namespace {

// Facility location with uncertain demands (right-hand side) and capacity disruptions (first-stage coefficients):
//   min sum_i f_i x_i + max_{(u, v) in U} min { sum_ij c_ij y_ij + P sum_j h_j :
//        sum_j y_ij <= C_i (1 - v_i / 2) x_i,  sum_i y_ij + h_j >= d_j + D_j u_j,  y, h >= 0 },
// with U = { u in [0, 1]^J : sum u <= G_u } x { v in [0, 1]^I : sum v <= G_v } and binary x. Without shortage h, the
// recourse may be infeasible.
struct Data {
    unsigned int n_facilities = 3, n_customers = 3;
    std::vector<double> opening, capacity, demand, deviation;
    std::vector<std::vector<double>> transport;
    double shortage = 40., demand_budget = 2., disruption_budget = 1.;
    bool complete_recourse = true;

    Data(std::mt19937& t_engine, bool t_complete_recourse) : complete_recourse(t_complete_recourse) {
        std::uniform_int_distribution<int> open(5, 20), cap(4, 9), dem(1, 4), dev(1, 3), cost(1, 8);
        for (unsigned int i = 0 ; i < n_facilities ; ++i) {
            opening.push_back(open(t_engine));
            capacity.push_back(cap(t_engine));
            transport.emplace_back();
            for (unsigned int j = 0 ; j < n_customers ; ++j) { transport.back().push_back(cost(t_engine)); }
        }
        for (unsigned int j = 0 ; j < n_customers ; ++j) {
            demand.push_back(dem(t_engine));
            deviation.push_back(dev(t_engine));
        }
    }

    // The second-stage value for a first-stage decision and a vertex of U; nullopt if infeasible.
    [[nodiscard]] std::optional<double> recourse(const std::vector<double>& t_x, const std::vector<double>& t_u, const std::vector<double>& t_v) const {
        Env env;
        Model model(env);
        std::vector<std::vector<Var>> y(n_facilities);
        LinExpr<Var> objective;
        for (unsigned int i = 0 ; i < n_facilities ; ++i) {
            LinExpr<Var> out;
            for (unsigned int j = 0 ; j < n_customers ; ++j) {
                y[i].emplace_back(model.add_var(0., Inf, Continuous, transport[i][j]));
                out += y[i][j];
            }
            model.add_ctr(std::move(out) <= capacity[i] * (1. - t_v[i] / 2.) * t_x[i]);
        }
        for (unsigned int j = 0 ; j < n_customers ; ++j) {
            LinExpr<Var> in;
            for (unsigned int i = 0 ; i < n_facilities ; ++i) { in += y[i][j]; }
            if (complete_recourse) { in += model.add_var(0., Inf, Continuous, shortage); }
            model.add_ctr(std::move(in) >= demand[j] + deviation[j] * t_u[j]);
        }
        model.use(Gurobi());
        model.optimize();
        if (model.get_status() == Infeasible) { return std::nullopt; }
        REQUIRE(model.get_status() == Optimal);
        return model.get_best_obj();
    }

    // Enumeration over binary x and the (binary) vertices of U.
    [[nodiscard]] std::optional<double> brute_force() const {
        std::optional<double> best;
        const auto binaries = [](unsigned int t_n, double t_budget) {
            std::vector<std::vector<double>> result;
            for (unsigned int mask = 0 ; mask < (1u << t_n) ; ++mask) {
                if (__builtin_popcount(mask) > t_budget) { continue; }
                std::vector<double> point(t_n);
                for (unsigned int k = 0 ; k < t_n ; ++k) { point[k] = (mask >> k) & 1u; }
                result.push_back(point);
            }
            return result;
        };
        const auto us = binaries(n_customers, demand_budget);
        const auto vs = binaries(n_facilities, disruption_budget);
        for (const auto& x : binaries(n_facilities, n_facilities)) {
            double value = 0.;
            for (unsigned int i = 0 ; i < n_facilities ; ++i) { value += opening[i] * x[i]; }
            double worst = -Inf;
            bool feasible = true;
            for (const auto& u : us) {
                for (const auto& v : vs) {
                    const auto q = recourse(x, u, v);
                    if (!q) { feasible = false; break; }
                    worst = std::max(worst, *q);
                }
                if (!feasible) { break; }
            }
            if (feasible && (!best || value + worst < *best)) { best = value + worst; }
        }
        return best;
    }
};

struct Instance {
    Env env;
    Model model { env };
    Model uncertainty { env };
    std::unique_ptr<Robust::Description> robust;
    Bilevel::Description stages { env };
    std::vector<Var> x;

    explicit Instance(const Data& t_data) {
        std::vector<Var> u, v;
        LinExpr<Var> u_sum, v_sum;
        // The vertices of U are binary; binary variables keep the separations on vertices, which finite termination
        // of column-and-constraint generation requires.
        for (unsigned int j = 0 ; j < t_data.n_customers ; ++j) { u.emplace_back(uncertainty.add_var(0., 1., Binary, 0., "u")); u_sum += u.back(); }
        for (unsigned int i = 0 ; i < t_data.n_facilities ; ++i) { v.emplace_back(uncertainty.add_var(0., 1., Binary, 0., "v")); v_sum += v.back(); }
        uncertainty.add_ctr(std::move(u_sum) <= t_data.demand_budget);
        uncertainty.add_ctr(std::move(v_sum) <= t_data.disruption_budget);
        robust = std::make_unique<Robust::Description>(uncertainty);

        std::vector<std::vector<Var>> y(t_data.n_facilities);
        for (unsigned int i = 0 ; i < t_data.n_facilities ; ++i) {
            x.emplace_back(model.add_var(0., 1., Binary, t_data.opening[i], "x"));
        }
        for (unsigned int i = 0 ; i < t_data.n_facilities ; ++i) {
            LinExpr<Var> out;
            for (unsigned int j = 0 ; j < t_data.n_customers ; ++j) {
                y[i].emplace_back(model.add_var(0., 20., Continuous, t_data.transport[i][j], "y")); // capacities are below 20
                stages.make_lower_level(y[i].back());
                out += y[i][j];
            }
            const auto row = model.add_ctr(std::move(out) - t_data.capacity[i] * x[i] <= 0., "capacity");
            robust->set_uncertain_mat_coeff(row, x[i], t_data.capacity[i] / 2. * v[i]);
            stages.make_lower_level(row);
        }
        for (unsigned int j = 0 ; j < t_data.n_customers ; ++j) {
            LinExpr<Var> in;
            for (unsigned int i = 0 ; i < t_data.n_facilities ; ++i) { in += y[i][j]; }
            if (t_data.complete_recourse) {
                const auto h = model.add_var(0., 20., Continuous, t_data.shortage, "h"); // demands are below 20
                stages.make_lower_level(h);
                in += h;
            }
            const auto row = model.add_ctr(std::move(in) >= t_data.demand[j], "demand");
            robust->set_uncertain_rhs(row, t_data.deviation[j] * u[j]);
            stages.make_lower_level(row);
        }
    }
};

enum class Method { CCG, Benders, BendersFloor, SICG0, SICGCS, SICGPECS, SICGMC, SICGMCS, SICGMCC, SICGMCSC };

unsigned int n_configurations = 0; // calls of the configuration hook of mountain climbing

const Optimizers::Robust::ColumnAndConstraintGeneration& solve(Instance& t_instance, Method t_method, bool t_complete_recourse,
                                                               bool t_inexact = false) {

    const auto kkt = Bilevel::KKT().with_single_level_optimizer(Gurobi()).with_sos1_constraints(true);

    auto ccg = Robust::ColumnAndConstraintGeneration(*t_instance.robust, t_instance.stages);
    ccg.with_master_optimizer(Gurobi().with_infeasible_or_unbounded_info(true));
    ccg.with_iteration_limit(2000); // a safeguard: every run must end with a proof long before
    ccg.add_initial_scenario(PrimalPoint()); // the nominal scenario
    if (t_inexact) { ccg.with_master_strategy(Robust::CCG::InexactMaster().with_initial_relative_gap(.5)); }

    if (t_method != Method::CCG) {
        ccg.with_scenario_strategy(Robust::CCG::BendersCuts()
                .with_optimizer(Gurobi().with_infeasible_or_unbounded_info(true))
                .with_initial_scenarios_as_copies(t_method != Method::BendersFloor));
    }
    if (t_method == Method::SICG0 || t_method == Method::SICGCS || t_method == Method::SICGPECS) {
        ccg.add_separation(Robust::CCG::BendersSeparation()
                .with_cut_selection(t_method != Method::SICG0)
                .with_pool_expansion(t_method == Method::SICGPECS));
    }
    if (t_method == Method::SICGMC || t_method == Method::SICGMCS || t_method == Method::SICGMCC || t_method == Method::SICGMCSC) {
        auto separation = Robust::CCG::BendersSeparation()
                .with_mountain_climbing(true)
                .with_mountain_climbing_scenarios(t_method == Method::SICGMCS || t_method == Method::SICGMCSC)
                .with_mountain_climbing_cuts(t_method == Method::SICGMCC || t_method == Method::SICGMCSC);
        if (t_method == Method::SICGMCSC) {
            separation.with_mountain_climbing_configuration([](PADM& t_padm) { ++n_configurations; t_padm.with_style(ADM::Jacobi); });
        }
        ccg.add_separation(separation);
    }
    if (!t_complete_recourse) {
        ccg.add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(kkt));
    }
    ccg.add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt));

    t_instance.model.use(ccg);
    t_instance.model.optimize();
    return t_instance.model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
}

}

TEST_CASE("Inexact SICG with pooled cuts agrees with enumeration", "[robust][ccg][benders][inexact]") {
    std::mt19937 engine(20251491);
    for (const bool complete_recourse : { true, false }) {
        const Data data(engine, complete_recourse);
        const auto expected = data.brute_force();
        Instance instance(data);
        const auto& ccg = solve(instance, Method::SICGPECS, complete_recourse, true);
        if (expected) {
            CHECK(instance.model.get_status() == Optimal);
            CHECK(instance.model.get_best_obj() == Approx(*expected).margin(1e-5));
            CHECK(instance.model.get_best_bound() <= *expected + 1e-5);
        } else {
            CHECK(instance.model.get_status() == Infeasible);
        }
        CHECK(ccg.get_n_master_solves() >= ccg.get_n_iterations());
        CHECK(ccg.get_scenario_strategy().as<Robust::CCG::BendersCuts>().get_n_cuts() > 0);
    }
}

TEST_CASE("Benders, CCG and SICG agree with enumeration", "[robust][ccg][benders]") {

    std::mt19937 engine(20251491);
    unsigned int n_separated_benders = 0, n_separated_pecs = 0, n_pooled_pecs = 0, n_pooled_sicg0 = 0;
    unsigned int n_climbing_problems = 0, n_climbing_runs = 0, n_inner_iterations = 0;

    for (const bool complete_recourse : { true, false }) {
        for (unsigned int seed = 0 ; seed < 6 ; ++seed) {
            const Data data(engine, complete_recourse);
            const auto expected = data.brute_force();

            for (const auto method : { Method::CCG, Method::Benders, Method::BendersFloor, Method::SICG0, Method::SICGCS, Method::SICGPECS,
                                       Method::SICGMC, Method::SICGMCS, Method::SICGMCC, Method::SICGMCSC }) {
                Instance instance(data);
                const auto& ccg = solve(instance, method, complete_recourse);

                INFO("complete recourse " << complete_recourse << ", instance " << seed << ", method " << (int) method);
                if (!expected) {
                    CHECK(instance.model.get_status() == Infeasible);
                    continue;
                }
                CHECK(instance.model.get_status() == Optimal);
                CHECK(instance.model.get_best_obj() == Approx(*expected).margin(1e-5));
                CHECK(instance.model.get_best_bound() <= *expected + 1e-5);

                if (method == Method::CCG) {
                    CHECK_THROWS(ccg.get_scenario_strategy().as<Robust::CCG::BendersCuts>());
                    continue;
                }
                // Iterations are outer iterations; master solves include the inner iterations of SICG.
                CHECK(ccg.get_n_master_solves() >= ccg.get_n_iterations());
                n_inner_iterations += ccg.get_n_master_solves() - ccg.get_n_iterations();
                const auto& cuts = ccg.get_scenario_strategy().as<Robust::CCG::BendersCuts>();
                CHECK(cuts.get_n_cuts() > 0);
                if (method == Method::Benders) { n_separated_benders += cuts.get_n_separated_scenarios(); }
                if (method == Method::SICGPECS) { n_separated_pecs += cuts.get_n_separated_scenarios(); n_pooled_pecs += cuts.get_n_pooled_scenarios(); }
                if (method == Method::SICG0) { n_pooled_sicg0 += cuts.get_n_pooled_scenarios(); }
                // Mountain climbing builds at most one problem per pooled scenario, and reuses it afterwards.
                CHECK(cuts.get_n_mountain_climbing_problems() <= cuts.get_n_pooled_scenarios());
                n_climbing_problems += cuts.get_n_mountain_climbing_problems();
                n_climbing_runs += cuts.get_n_mountain_climbing_runs();
            }
        }
    }

    // Pool expansion adds scenarios without bilinear separations, and needs fewer of them than constraint generation.
    CHECK(n_pooled_pecs > n_pooled_sicg0);
    CHECK(n_separated_pecs <= n_separated_benders);
    CHECK(n_configurations > 0);
    CHECK(n_climbing_problems > 0);
    CHECK(n_climbing_runs > n_climbing_problems);
    CHECK(n_inner_iterations > 0);
}

TEST_CASE("SICG with unified binary separation agrees with enumeration", "[robust][ccg][benders][sicg-farkas]") {
    std::mt19937 engine(20251491);
    for (const bool complete_recourse : { true, false }) {
        const Data data(engine, complete_recourse);
        const auto expected = data.brute_force();

        Instance instance(data);
        auto ccg = Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages);
        ccg.with_master_optimizer(Gurobi().with_infeasible_or_unbounded_info(true));
        ccg.add_initial_scenario(PrimalPoint());
        ccg.with_scenario_strategy(Robust::CCG::BendersCuts().with_optimizer(Gurobi()));
        ccg.add_separation(Robust::CCG::BendersSeparation().with_cut_selection(true).with_pool_expansion(true));
        ccg.add_separation(Robust::CCG::UnifiedSeparation()
                                   .with_single_level_optimizer(Gurobi())
                                   .with_binary_uncertainty_set(true));

        instance.model.use(ccg);
        instance.model.optimize();

        if (expected) {
            CHECK(instance.model.get_status() == Optimal);
            CHECK(instance.model.get_best_obj() == Approx(*expected).margin(1e-5));
            CHECK(instance.model.get_best_bound() <= *expected + 1e-5);
        } else {
            CHECK(instance.model.get_status() == Infeasible);
        }
    }
}

TEST_CASE("Benders separation requires Benders cuts", "[robust][ccg][benders]") {
    std::mt19937 engine(1);
    const Data data(engine, true);
    Instance instance(data);
    const auto kkt = Bilevel::KKT().with_single_level_optimizer(Gurobi()).with_sos1_constraints(true);
    instance.model.use(Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                               .with_master_optimizer(Gurobi())
                               .add_initial_scenario(PrimalPoint())
                               .add_separation(Robust::CCG::BendersSeparation())
                               .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt)));
    CHECK_THROWS(instance.model.optimize());
}

TEST_CASE("The iteration limit applies to outer iterations", "[robust][ccg][benders]") {
    // With an iteration limit of 1, SICG may still perform inner iterations after its first outer iteration.
    std::mt19937 engine(20251491);
    const Data data(engine, true);
    Instance instance(data);
    const auto kkt = Bilevel::KKT().with_single_level_optimizer(Gurobi()).with_sos1_constraints(true);
    instance.model.use(Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                               .with_master_optimizer(Gurobi())
                               .with_scenario_strategy(Robust::CCG::BendersCuts())
                               .with_iteration_limit(1)
                               .add_initial_scenario(PrimalPoint())
                               .add_separation(Robust::CCG::BendersSeparation())
                               .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt)));
    instance.model.optimize();
    const auto& ccg = instance.model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
    CHECK(ccg.get_n_iterations() <= 1);
    if (instance.model.get_reason() == IterLimit) {
        CHECK(ccg.get_n_iterations() == 1);
    }
    CHECK(ccg.get_n_master_solves() >= ccg.get_n_iterations());
}
