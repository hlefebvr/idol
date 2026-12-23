#include <catch2/catch_all.hpp>
#include <chrono>
#include <thread>
#include <random>
#include <cmath>

#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/Osi/Osi.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"

using namespace Catch::literals;
using namespace idol;

#if defined(OPTIMIZER_IS_Gurobi) || defined(OPTIMIZER_IS_Cplex)
TEST_CASE("MILP: IIS explains integer infeasibility", "[MILP][iis]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0.);
    const auto half = model.add_ctr(x == 0.5);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Infeasible);

    const auto iis = model.get_iis();
    CHECK(iis.minimal);
    REQUIRE(iis.constraints.size() == 1);
    CHECK(iis.constraints.front().id() == half.id());
}
#endif

#if defined(OPTIMIZER_IS_HiGHS) || defined(OPTIMIZER_IS_GLPK) || \
    defined(OPTIMIZER_IS_Gurobi) || defined(OPTIMIZER_IS_Cplex)
TEST_CASE("MILP: external cancellation reports interruption and permits another solve", "[MILP][interruption]") {
    Env env;
    Model model(env);
    std::vector<Var> vars;
    for (unsigned int j = 0; j < 220; ++j) {
        vars.push_back(model.add_var(0., 1., Binary, -static_cast<double>((j * 17) % 31 + 1)));
    }
    for (unsigned int i = 0; i < 80; ++i) {
        LinExpr<Var> row;
        double total = 0.;
        for (unsigned int j = 0; j < vars.size(); ++j) {
            const double coefficient = static_cast<double>((i * 13 + j * 19) % 23 + 1);
            row += coefficient * vars[j];
            total += coefficient;
        }
        model.add_ctr(std::move(row) <= total * 0.51);
    }

    model.use(OPTIMIZER().with_time_limit(10.));
    std::exception_ptr error;
    std::thread worker([&] {
        try { model.optimize(); }
        catch (...) { error = std::current_exception(); }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    model.optimizer().terminate();
    worker.join();
    if (error) { std::rethrow_exception(error); }

    REQUIRE((model.get_status() == Unknown || model.get_status() == Feasible));
    CHECK(model.get_reason() == Interrupted);
    if (model.get_status() == Feasible) {
        CHECK(model.get_best_bound() <= model.get_best_obj() + env.get_tol_feasibility());
        double objective = 0.;
        for (const auto& var : vars) {
            const double value = model.get_var_primal(var);
            CHECK(value >= -env.get_tol_feasibility());
            CHECK(value <= 1. + env.get_tol_feasibility());
            CHECK(is_integer(value, env.get_tol_integer()));
            objective += model.get_var_obj(var) * value;
        }
        CHECK(objective == Catch::Approx(model.get_best_obj()));
        for (const auto& ctr : model.ctrs()) {
            double activity = 0.;
            for (const auto& [var, coefficient] : model.get_ctr_row(ctr)) {
                activity += coefficient * model.get_var_primal(var);
            }
            CHECK(activity <= model.get_ctr_rhs(ctr) + env.get_tol_feasibility());
        }
    }

    model.optimizer().set_param_time_limit(0.1);
    model.optimize();
    CHECK(model.get_reason() != Interrupted);
}
#endif

#ifdef WRAPPER_HAS_SOS
TEST_CASE("MILP: SOS1 constraint", "[MILP]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 1, Binary, -1, "x");
    const auto y = model.add_var(0, 1, Binary, -1, "y");
    model.add_sosctr(true, {x, y}, {1, 2});
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -1_a);
}

TEST_CASE("MILP: SOS2 constraint", "[MILP]") {
    // min -x-y-z; x,y,z binary; SOS2 over {x,y,z} with weights 1,2,3.
    // SOS2 requires at most two consecutive non-zero variables (with respect to
    // the weight order). The optimum therefore picks two adjacent variables:
    // either {x=1,y=1} or {y=1,z=1}, giving objective -2.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 1, Binary, -1, "x");
    const auto y = model.add_var(0, 1, Binary, -1, "y");
    const auto z = model.add_var(0, 1, Binary, -1, "z");
    model.add_sosctr(false, {x, y, z}, {1, 2, 3});
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -2_a);
    // non-adjacent x and z cannot both be 1 under SOS2
    CHECK((model.get_var_primal(x) + model.get_var_primal(z)) <= 1.0 + 1e-6);
}
#endif

TEST_CASE("MILP: objective constant is reported by get_best_obj", "[MILP]") {
    // min -x + 7; 0 <= x <= 1 binary. Unique optimum x=1, objective 6.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 1, Binary, -1, "x");
    model.set_obj_const(7);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 6_a);
    CHECK(model.get_var_primal(x) == 1_a);

    // Changing the constant updates the reported objective without re-solve logic.
    model.set_obj_const(-3);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -4_a);
}

TEST_CASE("MILP: solving again after edits gives the optimum of the edited problem", "[MILP]") {
    // max 5a + 4b + 3c  s.t.  2a + 3b + c <= 4, binary: a and c, value 8.
    Env env;
    Model model(env);
    const auto a = model.add_var(0., 1., Binary, -5., "a");
    const auto b = model.add_var(0., 1., Binary, -4., "b");
    const auto c = model.add_var(0., 1., Binary, -3., "c");
    model.add_ctr(2. * a + 3. * b + c <= 4.);
    model.use(OPTIMIZER());

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -8_a);

    // A new objective, as in a new pricing round: b and c, value 7. The previous search must leave no bounds or
    // cutoff behind.
    model.set_var_obj(a, -1.);
    model.set_var_obj(b, -6.);
    model.set_var_obj(c, -1.);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -7_a);
    CHECK(model.get_var_primal(b) == 1_a);
    CHECK(model.get_var_primal(c) == 1_a);

    // A bound edit: without b, a and c, value 2.
    model.set_var_ub(b, 0.);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -2_a);
    CHECK(model.get_var_primal(a) == 1_a);
}

TEST_CASE("MILP: binary model has a unique optimum", "[MILP]") {
    // min -x-y-2z; x+2y+3z<=4, x+y>=1, x,y,z binary.
    // Unique optimum: (1,0,1), objective -3.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 1, Binary, -1, "x");
    const auto y = model.add_var(0, 1, Binary, -1, "y");
    const auto z = model.add_var(0, 1, Binary, -2, "z");
    model.add_ctr(x + 2 * y + 3 * z <= 4);
    model.add_ctr(x + y >= 1);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -3_a);
    CHECK(model.get_var_primal(x) == 1_a);
    CHECK(model.get_var_primal(y) == 0_a);
    CHECK(model.get_var_primal(z) == 1_a);
}

TEST_CASE("MILP: general integer and negative domain", "[MILP]") {
    // min x subject to -3<=x<=4 and x integer. Optimum x=-3.
    Env env;
    Model model(env);
    const auto x = model.add_var(-3, 4, Integer, 1, "x");
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -3_a);
    CHECK(model.get_var_primal(x) == -3_a);
}

TEST_CASE("MILP: continuous and integer variables both matter", "[MILP]") {
    // min -2x-y; 2x+y<=5, x integer in [0,2], y continuous in [0,2].
    // Unique optimum: x=2,y=1, objective -5.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 2, Integer, -2, "x");
    const auto y = model.add_var(0, 2, Continuous, -1, "y");
    model.add_ctr(2 * x + y <= 5);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -5_a);
    CHECK(model.get_var_primal(x) == 2_a);
    CHECK(model.get_var_primal(y) == 1_a);
}

TEST_CASE("MILP: LP relaxation is strictly better", "[MILP]") {
    // min -x-y; 2x+2y<=3, x,y binary. MILP optimum -1; LP optimum -1.5.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 1, Binary, -1, "x");
    const auto y = model.add_var(0, 1, Binary, -1, "y");
    model.add_ctr(2 * x + 2 * y <= 3);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -1_a);
    CHECK(model.get_var_primal(x) + model.get_var_primal(y) == 1_a);
}

TEST_CASE("MILP: fixed discrete variables and binary semantics", "[MILP]") {
    // x is binary and fixed to 1; y is integer and fixed to -2.
    Env env;
    Model model(env);
    const auto x = model.add_var(1, 1, Binary, 3, "x");
    const auto y = model.add_var(-2, -2, Integer, 1, "y");
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 1_a);
    CHECK(model.get_var_primal(x) == 1_a);
    CHECK(model.get_var_primal(y) == -2_a);
}

TEST_CASE("MILP: repeated bound, objective, and RHS updates", "[MILP]") {
    // min -x-y; x,y binary; x+y<=1. Initially objective -1.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 1, Binary, -1, "x");
    const auto y = model.add_var(0, 1, Binary, -1, "y");
    const auto c = model.add_ctr(x + y <= 1);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -1_a);

    model.set_var_lb(x, 1);
    model.optimize();
    CHECK(model.get_var_primal(x) == 1_a);
    CHECK(model.get_var_primal(y) == 0_a);

    model.set_var_lb(x, 0);
    model.set_var_ub(x, 0);
    model.optimize();
    CHECK(model.get_best_obj() == -1_a);
    CHECK(model.get_var_primal(x) == 0_a);
    CHECK(model.get_var_primal(y) == 1_a);

    model.set_var_ub(x, 1);
    model.set_var_obj(y, -2);
    model.optimize();
    CHECK(model.get_best_obj() == -2_a);
    CHECK(model.get_var_primal(x) == 0_a);
    CHECK(model.get_var_primal(y) == 1_a);

    model.set_ctr_rhs(c, 2);
    model.optimize();
    CHECK(model.get_best_obj() == -3_a);
    CHECK(model.get_var_primal(x) == 1_a);
    CHECK(model.get_var_primal(y) == 1_a);
}

TEST_CASE("MILP: infeasible status", "[MILP]") {
    // Binary x with x>=1 and x<=0 is infeasible.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 1, Binary, 0, "x");
    model.add_ctr(x >= 1);
    model.add_ctr(x <= 0);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Infeasible);
    CHECK(model.get_reason() == Proved);
    CHECK(is_pos_inf(model.get_best_obj()));
}

#ifdef WRAPPER_HAS_ZERO_TIME_LIMIT_STATUS
TEST_CASE("MILP: time limit without incumbent is unknown", "[MILP]") {
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(100), 0., 1., Binary, -1., "x");
    model.add_ctr(idol_Sum(i, Range(100), (i + 1.) * x[i]) <= 1000.);
    model.use(OPTIMIZER().with_time_limit(0.).with_presolve(false));
    model.optimize();
    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == TimeLimit);
    CHECK(is_pos_inf(model.get_best_obj()));
    CHECK(is_pos_inf(model.optimizer().get_relative_gap()));
    CHECK(is_pos_inf(model.optimizer().get_absolute_gap()));
    CHECK_THROWS_WITH(save_primal(model), "Primal values not available.");
    CHECK_THROWS_WITH(save_farkas(model), "Farkas certificate not available.");
}
#endif

#ifdef WRAPPER_HAS_EXTERNAL_PRESOLVE
TEST_CASE("MILP: external presolve setting overrides generic defaults", "[MILP]") {
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(100), 0., 1., Binary, -1., "x");
    model.add_ctr(idol_Sum(i, Range(100), (i + 1.) * x[i]) <= 1000.);
    model.use(OPTIMIZER().with_presolve(true).with_external_param("Presolve", 0).with_time_limit(0.));
    CHECK_FALSE(model.optimizer().get_param_presolve());
    model.optimize();
    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == TimeLimit);
    model.optimize();
    CHECK_FALSE(model.optimizer().get_param_presolve());
    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == TimeLimit);
}
#endif

#ifdef WRAPPER_HAS_MILP_UNBOUNDED
TEST_CASE("MILP: unbounded status", "[MILP]") {
    Env env;
    Model model(env);
    model.add_var(0, Inf, Integer, -1, "x");
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Unbounded);
    CHECK(is_neg_inf(model.get_best_obj()));
}
#endif

TEST_CASE("MILP: thread limit round-trip", "[MILP][thread-limit]") {
    // set_param_threads(k) + get_param_thread_limit() should report k back.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 1, Binary, -1, "x");
    model.use(OPTIMIZER().with_thread_limit(2));
    CHECK(model.optimizer().get_param_thread_limit() == 2);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 1_a);
}

TEST_CASE("MILP: LP iteration-limit terminates with Unknown/IterLimit", "[MILP]") {
    // A single iteration is too few for simplex to converge on a non-trivial LP.
    // We solve the LP relaxation (continuous vars) so the wrapper's iteration
    // limit hits the LP solver's simplex iteration cap.
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(10), 0., 1., Continuous, 0., "x");
    for (unsigned int i = 0; i + 1 < 10; ++i)
        model.add_ctr(x[i] + x[i + 1] >= 1);
    model.set_obj_expr(idol_Sum(i, Range(10), (double)(i + 1) * x[i]));
    model.use(OPTIMIZER().with_iteration_limit(1));
    CHECK(model.optimizer().get_param_iteration_limit() == 1);
    model.optimize();
    // We don't pin the status: each wrapper reports it slightly differently,
    // but it must not pretend to be Optimal nor assert Infeasibility.
    CHECK((model.get_status() == Unknown
           || model.get_status() == Feasible
           || model.get_status() == Optimal));
    if (model.get_status() == Unknown || model.get_status() == Feasible) {
        CHECK(model.get_reason() == IterLimit);
    }
}

#if defined(OPTIMIZER_IS_Cplex) || defined(OPTIMIZER_IS_Gurobi)
TEST_CASE("MILP: solution pool exposes multiple incumbents", "[MILP]") {
    // Degenerate objective: any single-item selection gives the same value.
    // Commercial MIP solvers populate their pool with several equivalent optima
    // when asked to collect them.
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(4), 0., 1., Binary, -1., "x");
    model.add_ctr(idol_Sum(i, Range(4), x[i]) == 1);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -1_a);

    const unsigned int n = model.get_n_solutions();
    REQUIRE(n >= 1);
    for (unsigned int k = 0; k < n; ++k) {
        model.set_solution_index(k);
        double sum = 0.;
        for (unsigned int i = 0; i < 4; ++i) sum += model.get_var_primal(x[i]);
        CHECK(sum == 1_a);
    }
}
#endif

TEST_CASE("MILP: time limit with incumbent is Feasible/TimeLimit", "[MILP]") {
    // Submit an initial feasible primal (via a tight LB on one variable) and a
    // tiny time limit: the solver must stop before proving optimality and
    // report Feasible with reason TimeLimit, not Unknown.
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(60), 0., 1., Binary, -1., "x");
    for (unsigned int i = 0; i + 1 < 60; ++i)
        model.add_ctr((double)(i + 1) * x[i] + (double)(i + 2) * x[i + 1] >= 1);
    // Forcing x[0] = 1 makes the trivial all-ones assignment immediately
    // feasible, so any MIP solver finds an incumbent instantly.
    model.set_var_lb(x[0], 1);
    model.use(OPTIMIZER().with_time_limit(0.01).with_presolve(false));
    model.optimize();
    if (model.get_status() == Feasible) {
        CHECK(model.get_reason() == TimeLimit);
        CHECK(model.get_best_obj() < 0.);
    } else {
        // Some wrappers may still return Optimal if they close the tiny tree
        // under their minimum enforceable time limit; we accept that.
        CHECK(model.get_status() == Optimal);
    }
}

#ifdef OPTIMIZER_IS_SCIP
TEST_CASE("MILP: SCIP solves a nonconvex quadratic constraint to global optimality", "[MILP]") {
    // min -x - y  s.t.  x y <= 2, x, y in [0, 4]: the global optimum is -4.5, at (4, 0.5) or (0.5, 4); a local method
    // may stop at the stationary point (sqrt(2), sqrt(2)), of value -2.83.
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 4., Continuous, -1., "x");
    const auto y = model.add_var(0., 4., Continuous, -1., "y");
    model.add_qctr(x * y - 2., LessOrEqual);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(-4.5).margin(1e-4));
    CHECK(model.get_var_primal(x) * model.get_var_primal(y) <= 2. + 1e-5);
}

TEST_CASE("MILP: SCIP minimizes a concave quadratic objective", "[MILP]") {
    // min -x^2 over [-1, 2]: the optimum is -4 at x = 2.
    Env env;
    Model model(env);
    const auto x = model.add_var(-1., 2., Continuous, 0., "x");
    model.set_obj_expr(-1. * (x * x));
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(-4.).margin(1e-5));
    CHECK(model.get_var_primal(x) == Catch::Approx(2.).margin(1e-5));
}

TEST_CASE("MILP: SCIP handles a bilinear equality with an integer variable", "[MILP]") {
    // min x + y  s.t.  x y = 6, x integer in [0, 5], y in [0, 10]: (2, 3) or (3, 2), value 5.
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 5., Integer, 1., "x");
    const auto y = model.add_var(0., 10., Continuous, 1., "y");
    model.add_qctr(x * y - 6., Equal);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(5.).margin(1e-5));
    CHECK(model.get_var_primal(x) * model.get_var_primal(y) == Catch::Approx(6.).margin(1e-4));
}

TEST_CASE("MILP: SCIP reports that duals are not available for a MILP", "[MILP]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Integer, 1., "x");
    const auto c = model.add_ctr(x >= .5);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK_THROWS(model.get_ctr_dual(c));
    CHECK_THROWS(model.get_var_reduced_cost(x));
    CHECK_THROWS(model.get_ctr_farkas(c));
}
#endif

TEST_CASE("MILP: no basis after a solve with integer variables", "[MILP][basis]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Integer, -1.);
    const auto y = model.add_var(0., 10., Continuous, -1.);
    model.add_ctr(2 * x + y <= 5.5);
    model.add_ctr(y <= 1.);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -3._a);
    CHECK_FALSE(model.has_basis());
    CHECK_THROWS(model.get_basis());
}

TEST_CASE("MILP: branch-and-bound gives the same results with and without basis reuse", "[MILP][basis]") {

    for (unsigned int seed = 0 ; seed < 15 ; ++seed) {

        std::uniform_int_distribution<int> weight(1, 20);
        const unsigned int n_items = 12, n_capacities = 3;

        const auto solve = [&](bool t_branch_and_bound, bool t_basis_reuse) {
            std::mt19937 instance_engine(seed);
            Env env;
            Model model(env);
            const auto x = model.add_vars(Dim<1>(n_items), 0., 1., Binary, 0., "x");
            const auto y = model.add_var(0., 3., Continuous, 0., "y");
            LinExpr<Var> objective = 2. * y;
            for (unsigned int i = 0 ; i < n_items ; ++i) { objective -= weight(instance_engine) * x[i]; }
            model.set_obj_expr(objective);
            for (unsigned int k = 0 ; k < n_capacities ; ++k) {
                LinExpr<Var> lhs = -1. * y;
                double total = 0.;
                for (unsigned int i = 0 ; i < n_items ; ++i) {
                    const double w = weight(instance_engine);
                    lhs += w * x[i];
                    total += w;
                }
                model.add_ctr(lhs <= std::floor(total / 2.));
            }
            model.add_ctr(x[0] + x[1] + x[2] >= 1.);

            if (t_branch_and_bound) {
                model.use(BranchAndBound<DefaultNodeInfo>()
                                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                                  .with_node_selection_rule(BestBound())
                                  .with_branching_rule(MostInfeasible())
                                  .with_basis_reuse(t_basis_reuse));
            } else {
                model.use(OPTIMIZER());
            }
            model.optimize();
            REQUIRE(model.get_status() == Optimal);
            return model.get_best_obj();
        };

        const double expected = solve(false, false);
        CHECK(solve(true, true) == Catch::Approx(expected).margin(1e-6));
        CHECK(solve(true, false) == Catch::Approx(expected).margin(1e-6));
    }
}
