#include <catch2/catch_all.hpp>
#include <random>

#include "idol/modeling.h"
#include "idol/robust/modeling/Description.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

using namespace idol;
using Catch::Approx;

namespace {

struct RobustInstance {
    Env env;
    Model model { env };
    Model uncertainty { env };
    std::unique_ptr<Robust::Description> robust;
    Bilevel::Description stages { env };
    std::vector<Var> x, u;
    std::vector<Ctr> uncertain_rows;
};

// Enumerates binary first-stage decisions and scenarios; a decision is infeasible if one scenario has no recourse.
std::optional<double> brute_force(const RobustInstance& t_instance) {
    std::optional<double> best;
    const unsigned int n_x = t_instance.x.size(), n_u = t_instance.u.size();
    for (unsigned int x_mask = 0 ; x_mask < (1u << n_x) ; ++x_mask) {
        std::optional<double> worst;
        bool feasible = true;
        for (unsigned int u_mask = 0 ; u_mask < (1u << n_u) && feasible ; ++u_mask) {
            PrimalPoint scenario;
            for (unsigned int j = 0 ; j < n_u ; ++j) { scenario.set(t_instance.u[j], (u_mask >> j) & 1u ? 1. : 0.); }

            bool in_uncertainty_set = true;
            for (const auto& ctr : t_instance.uncertainty.ctrs()) {
                double lhs = 0.;
                for (const auto& [var, coefficient] : t_instance.uncertainty.get_ctr_row(ctr)) { lhs += coefficient * scenario.get(var); }
                const double rhs = t_instance.uncertainty.get_ctr_rhs(ctr);
                const auto type = t_instance.uncertainty.get_ctr_type(ctr);
                in_uncertainty_set &= type == LessOrEqual ? lhs <= rhs + 1e-9 : type == GreaterOrEqual ? lhs >= rhs - 1e-9 : std::abs(lhs - rhs) <= 1e-9;
            }
            if (!in_uncertainty_set) { continue; }

            Model copy = t_instance.model.copy();
            for (unsigned int i = 0 ; i < n_x ; ++i) {
                const double value = (x_mask >> i) & 1u ? 1. : 0.;
                copy.set_var_lb(t_instance.x[i], value);
                copy.set_var_ub(t_instance.x[i], value);
            }
            for (const auto& ctr : t_instance.uncertain_rows) {
                double shift = 0.;
                for (const auto& [var, coefficient] : t_instance.robust->uncertain_rhs(ctr)) { shift += coefficient * scenario.get(var); }
                copy.set_ctr_rhs(ctr, copy.get_ctr_rhs(ctr) + shift);
            }
            // GLPK aborts in its cover-cut generator on some of these fixed second-stage problems; use Gurobi here.
            copy.use(Gurobi().with_infeasible_or_unbounded_info(true));
            copy.optimize();
            if (copy.get_status() == Infeasible) {
                feasible = false;
                break;
            }
            REQUIRE(copy.get_status() == Optimal);
            if (!worst || copy.get_best_obj() > *worst) { worst = copy.get_best_obj(); }
        }
        if (feasible && worst && (!best || *worst < *best)) { best = worst; }
    }
    return best;
}

// Back-ups x (first stage), one emergency unit y (second stage): x_i + y_i >= u_i, sum y <= 1, at most two failures.
void make_emergency_instance(RobustInstance& t_instance) {
    auto& model = t_instance.model;
    LinExpr<Var> n_emergencies, n_failures;
    std::vector<Var> y;
    for (unsigned int i = 0 ; i < 3 ; ++i) {
        t_instance.x.emplace_back(model.add_var(0., 1., Binary, 4., "x_" + std::to_string(i)));
        y.emplace_back(model.add_var(0., 1., Binary, 3., "y_" + std::to_string(i)));
        t_instance.uncertain_rows.emplace_back(model.add_ctr(t_instance.x[i] + y[i] >= 0., "demand_" + std::to_string(i)));
        n_emergencies += y[i];
        t_instance.u.emplace_back(t_instance.uncertainty.add_var(0., 1., Binary, 0., "u_" + std::to_string(i)));
        n_failures += t_instance.u.back();
    }
    const auto capacity = model.add_ctr(n_emergencies <= 1., "emergency_capacity");
    t_instance.uncertainty.add_ctr(n_failures <= 2.);

    t_instance.robust = std::make_unique<Robust::Description>(t_instance.uncertainty);
    for (unsigned int i = 0 ; i < 3 ; ++i) {
        t_instance.robust->set_uncertain_rhs(t_instance.uncertain_rows[i], t_instance.u[i]);
        t_instance.stages.make_lower_level(y[i]);
        t_instance.stages.make_lower_level(t_instance.uncertain_rows[i]);
    }
    t_instance.stages.make_lower_level(capacity);
}

void make_random_instance(RobustInstance& t_instance, std::mt19937& t_engine, bool t_complete_recourse = false) {
    std::uniform_int_distribution<int> coefficient(-2, 2), cost(1, 6), rhs(-1, 2);
    auto& model = t_instance.model;

    std::vector<Var> y;
    LinExpr<Var> n_failures;
    for (unsigned int i = 0 ; i < 3 ; ++i) {
        t_instance.x.emplace_back(model.add_var(0., 1., Binary, cost(t_engine), "x_" + std::to_string(i)));
        t_instance.u.emplace_back(t_instance.uncertainty.add_var(0., 1., Binary, 0., "u_" + std::to_string(i)));
        n_failures += t_instance.u.back();
    }
    t_instance.uncertainty.add_ctr(n_failures <= 2.);
    for (unsigned int i = 0 ; i < 3 ; ++i) {
        const bool discrete = i < 2;
        y.emplace_back(model.add_var(0., discrete ? 1. : 3., discrete ? Binary : Continuous, cost(t_engine), "y_" + std::to_string(i)));
    }

    t_instance.robust = std::make_unique<Robust::Description>(t_instance.uncertainty);
    for (unsigned int r = 0 ; r < 3 ; ++r) {
        LinExpr<Var> row;
        for (const auto& var : t_instance.x) { row += coefficient(t_engine) * var; }
        for (const auto& var : y) { row += coefficient(t_engine) * var; }
        if (t_complete_recourse) {
            const auto shortage = model.add_var(0., 10., Continuous, 20., "shortage_" + std::to_string(r));
            t_instance.stages.make_lower_level(shortage);
            row += shortage;
        }
        const auto ctr = model.add_ctr(std::move(row) >= double(rhs(t_engine)), "row_" + std::to_string(r));
        LinExpr<Var> uncertain;
        for (const auto& var : t_instance.u) { uncertain += coefficient(t_engine) * var; }
        t_instance.robust->set_uncertain_rhs(ctr, uncertain);
        t_instance.uncertain_rows.emplace_back(ctr);
        t_instance.stages.make_lower_level(ctr);
    }
    for (const auto& var : y) { t_instance.stages.make_lower_level(var); }
}

void solve(RobustInstance& t_instance, bool t_lazy, bool t_complete_recourse = false) {

    // Each constraint of the feasibility separation has its own slack variable: the exact penalty is deduced.
    const auto feasibility_solver = Bilevel::MinMax::AugmentedLagrangian()
            .with_master_optimizer(Gurobi())
            .with_sub_problem_optimizer(Gurobi())
            .with_follower_feasibility_check(false);

    const auto optimality_solver = Bilevel::MinMax::AugmentedLagrangian()
            .with_master_optimizer(Gurobi())
            .with_sub_problem_optimizer(Gurobi())
            .with_verification_optimizer(Gurobi())
            .with_follower_feasibility_check(false);

    // The master must distinguish infeasibility from unboundedness for CCG to prove robust infeasibility.
    auto ccg = Robust::ColumnAndConstraintGeneration(*t_instance.robust, t_instance.stages);
    ccg.with_master_optimizer(Gurobi().with_infeasible_or_unbounded_info(true));
    if (!t_complete_recourse) {
        ccg.add_separation(Robust::CCG::FeasibilitySeparation()
                .with_bilevel_optimizer(feasibility_solver)
                .with_lazy_certification(t_lazy));
    }
    ccg.add_separation(Robust::CCG::OptimalitySeparation()
            .with_bilevel_optimizer(optimality_solver)
            .with_lazy_certification(t_lazy));
    t_instance.model.use(ccg);
    t_instance.model.optimize();
}

} // namespace

TEST_CASE("CCG with augmented Lagrangian separations solves the emergency instance", "[ccg-augmented-lagrangian]") {
    for (const bool lazy : { false, true }) {
        RobustInstance instance;
        make_emergency_instance(instance);
        REQUIRE(*brute_force(instance) == Approx(11.));

        solve(instance, lazy);

        INFO("lazy certification: " << lazy);
        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == Approx(11.));
        CHECK(instance.model.get_best_bound() == Approx(11.));
    }
}

TEST_CASE("CCG with augmented Lagrangian separations matches enumeration", "[ccg-augmented-lagrangian]") {
    std::mt19937 engine(14122026);
    unsigned int n_infeasible = 0;
    for (unsigned int seed = 0 ; seed < 15 ; ++seed) {
        const auto instance_seed = engine();
        for (const bool lazy : { false, true }) {
            std::mt19937 instance_engine(instance_seed);
            RobustInstance instance;
            make_random_instance(instance, instance_engine);
            const auto expected = brute_force(instance);

            solve(instance, lazy);

            INFO("instance " << seed << ", lazy certification: " << lazy);
            if (!expected) {
                n_infeasible += !lazy;
                CHECK(instance.model.get_status() == Infeasible);
                continue;
            }
            CHECK(instance.model.get_status() == Optimal);
            CHECK(instance.model.get_best_obj() == Approx(*expected).margin(1e-6));
            CHECK(instance.model.get_best_bound() == Approx(*expected).margin(1e-6));
        }
    }
    CHECK(n_infeasible > 0);
}

TEST_CASE("CCG with augmented Lagrangian optimality separation alone under complete recourse", "[ccg-augmented-lagrangian]") {
    std::mt19937 engine(31415);
    for (unsigned int seed = 0 ; seed < 15 ; ++seed) {
        const auto instance_seed = engine();
        for (const bool lazy : { false, true }) {
            std::mt19937 instance_engine(instance_seed);
            RobustInstance instance;
            make_random_instance(instance, instance_engine, true);
            const auto expected = brute_force(instance);
            REQUIRE(expected);

            solve(instance, lazy, true);

            INFO("instance " << seed << ", lazy certification: " << lazy);
            CHECK(instance.model.get_status() == Optimal);
            CHECK(instance.model.get_best_obj() == Approx(*expected).margin(1e-6));
            CHECK(instance.model.get_best_bound() == Approx(*expected).margin(1e-6));
        }
    }
}

TEST_CASE("Consecutive CCG runs with augmented Lagrangian separations start from a fresh state", "[ccg-augmented-lagrangian]") {
    for (const bool lazy : { false, true }) {
        RobustInstance instance;
        make_emergency_instance(instance);

        solve(instance, lazy);
        const auto& ccg = instance.model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
        REQUIRE(instance.model.get_status() == Optimal);
        const unsigned int n_iterations = ccg.get_n_iterations();

        // The separation model kept alive during a run is reset at the start of the next one.
        instance.model.optimize();
        INFO("lazy certification: " << lazy);
        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == Approx(11.));
        CHECK(instance.model.get_best_bound() == Approx(11.));
        CHECK(ccg.get_n_iterations() == n_iterations);
    }
}
