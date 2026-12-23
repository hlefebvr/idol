#include <catch2/catch_all.hpp>
#include <algorithm>
#include <random>

#include "idol/modeling.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#ifdef OPTIMIZER_IS_Gurobi
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h"
#endif
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/Osi/Osi.h"

using namespace Catch::literals;
using namespace idol;

TEST_CASE("LP: IIS identifies the conflicting bound and row", "[LP][iis]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(4., 10., Continuous, 0.);
    const auto upper = model.add_ctr(x <= 2.);
    const auto redundant = model.add_ctr(x >= 0.);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Infeasible);

#if defined(OPTIMIZER_IS_Gurobi) || defined(OPTIMIZER_IS_Cplex)
    const auto iis = model.get_iis();
    CHECK(iis.minimal);
    REQUIRE(iis.lower_bounds.size() == 1);
    CHECK(iis.lower_bounds.front().id() == x.id());
    CHECK(iis.upper_bounds.empty());
    REQUIRE(iis.constraints.size() == 1);
    CHECK(iis.constraints.front().id() == upper.id());
    CHECK(iis.constraints.front().id() != redundant.id());
    CHECK(model.get_status() == Infeasible);

    model.set_var_lb(x, 0.);
    CHECK_THROWS(model.get_iis());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK_THROWS(model.get_iis());
#else
    CHECK_THROWS_WITH(model.get_iis(), "IIS computation is not supported by this optimizer.");
#endif
}

#ifdef OPTIMIZER_IS_Gurobi
TEST_CASE("LP: Gurobi IIS identifies a quadratic constraint", "[LP][iis]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, 0.);
    const auto quadratic = model.add_qctr(x * x - 1., LessOrEqual);
    model.use(Gurobi());
    model.optimize();
    REQUIRE(model.get_status() == Infeasible);
    const auto iis = model.get_iis();
    REQUIRE(iis.quadratic_constraints.size() == 1);
    CHECK(iis.quadratic_constraints.front().id() == quadratic.id());
    CHECK(iis.minimal);
}

TEST_CASE("LP: Gurobi IIS identifies an SOS constraint", "[LP][iis]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(1., 2., Continuous, 0.);
    const auto y = model.add_var(1., 2., Continuous, 0.);
    const auto sos = model.add_sosctr(true, {x, y}, {1., 2.});
    model.use(Gurobi());
    model.optimize();
    REQUIRE(model.get_status() == Infeasible);
    const auto iis = model.get_iis();
    REQUIRE(iis.sos_constraints.size() == 1);
    CHECK(iis.sos_constraints.front().id() == sos.id());
    CHECK(iis.minimal);
}
#endif

TEST_CASE("LP: batched edits match a fresh model and hide stale results", "[LP][lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 1., "x");
    const auto minimum = model.add_ctr(x >= 4.);
    model.use(OPTIMIZER());

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    REQUIRE(model.get_var_primal(x) == Catch::Approx(4.));

    model.set_var_lb(x, 1.);
    model.set_var_ub(x, 5.);
    model.set_var_obj(x, 2.);
    model.set_ctr_rhs(minimum, 6.);
    model.set_mat_coeff(minimum, x, 2.);
    model.set_obj_const(-3.);

    CHECK(model.get_status() == Loaded);
    CHECK(model.get_reason() == NotSpecified);
    CHECK(model.get_n_solutions() == 0);
    CHECK_THROWS(model.get_var_primal(x));
    CHECK_THROWS(model.get_var_reduced_cost(x));
    CHECK_THROWS(model.get_ctr_dual(minimum));

    Env reference_env;
    Model reference(reference_env);
    const auto reference_x = reference.add_var(1., 5., Continuous, 2.);
    reference.add_ctr(2. * reference_x >= 6.);
    reference.set_obj_const(-3.);
    reference.use(OPTIMIZER());

    model.optimize();
    reference.optimize();
    REQUIRE(model.get_status() == Optimal);
    REQUIRE(reference.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Catch::Approx(reference.get_var_primal(reference_x)));
    CHECK(model.get_best_obj() == Catch::Approx(reference.get_best_obj()));
    CHECK(model.get_best_bound() == Catch::Approx(reference.get_best_bound()));

    const auto maximum = model.add_ctr(x <= 4.);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Catch::Approx(3.));

    model.remove(maximum);
    model.set_ctr_rhs(minimum, 8.);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Catch::Approx(4.));
    CHECK(model.get_best_obj() == Catch::Approx(5.));
}

#if defined(OPTIMIZER_IS_GLPK) || defined(OPTIMIZER_IS_HiGHS)
TEST_CASE("LP: unsupported initial quadratic model leaves no half-built optimizer", "[LP][lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 4., Continuous, 0.);
    model.set_obj_expr(x * x - 2. * x);

    CHECK_THROWS(model.use(OPTIMIZER()));
    CHECK_FALSE(model.has_optimizer());

    model.set_obj_expr(x);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Catch::Approx(0.));
}

TEST_CASE("LP: unsupported constraint additions leave the model solved", "[LP][lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 1.);
    const auto y = model.add_var(0., 10., Continuous, 1.);
    model.add_ctr(x + y >= 1.);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);

    const QCtr quadratic(env, TempQCtr(x * x - 1., LessOrEqual));
    CHECK_THROWS(model.add(quadratic));
    CHECK_FALSE(model.has(quadratic));
    CHECK_THROWS(model.add_sosctr(true, {x, y}, {1., 2.}));
    CHECK(model.sosctrs().size() == 0);
    CHECK_THROWS(model.set_obj_expr(x * x + y));
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(1.));
}
#endif

TEST_CASE("LP: presolve configuration precedence", "[LP]") {
    Env env;
    Model model(env);

    SECTION("environment default is used when the factory is unset") {
        env.set_param_presolve(false);
        model.use(OPTIMIZER());
        CHECK_FALSE(model.optimizer().get_param_presolve());
    }

    SECTION("explicit factory true overrides the environment") {
        env.set_param_presolve(false);
        model.use(OPTIMIZER().with_presolve(true));
        CHECK(model.optimizer().get_param_presolve());
    }

    SECTION("explicit factory false overrides the environment") {
        env.set_param_presolve(true);
        model.use(OPTIMIZER().with_presolve(false));
        CHECK_FALSE(model.optimizer().get_param_presolve());
    }

    SECTION("presolve survives repeated optimize calls") {
        const auto x = model.add_var(0, 1, Continuous, 1, "x");
        model.add_ctr(x >= 0);
        model.use(OPTIMIZER().with_presolve(false));
        for (unsigned int i = 0; i < 3; ++i) {
            model.optimize();
            CHECK_FALSE(model.optimizer().get_param_presolve());
        }
    }
}

#ifdef WRAPPER_HAS_EXTERNAL_PRESOLVE
TEST_CASE("LP: native-param presolve is tracked as explicit", "[LP]") {
    Env env;
    Model parent(env);
    parent.use(OPTIMIZER().with_external_param("Presolve", 0));
    CHECK_FALSE(parent.optimizer().get_param_presolve());
    CHECK(parent.optimizer().has_explicit_presolve());

    Model child(env);
    child.use(OPTIMIZER());
    REQUIRE_FALSE(child.optimizer().has_explicit_presolve());
    inherit_reformulation_parameters(parent.optimizer(), child.optimizer());
    CHECK_FALSE(child.optimizer().get_param_presolve());
}
#endif

#ifdef OPTIMIZER_IS_GLPK
TEST_CASE("LP: GLPK rejects unsupported asynchronous simplex interruption", "[LP]") {
    Env env;
    Model model(env);
    model.add_var(0., 1., Continuous, 1.);
    model.use(GLPK::ContinuousRelaxation());
    CHECK_THROWS_WITH(model.optimizer().terminate(),
                      "GLPK simplex does not support asynchronous interruption.");
    model.optimize();
    CHECK(model.get_status() == Optimal);
}
#endif

#ifdef OPTIMIZER_IS_Cplex
TEST_CASE("LP: Cplex infeasible-or-unbounded-info toggle preserves presolve", "[LP]") {
    Env env;
    Model model(env);
    model.use(OPTIMIZER().with_presolve(true));
    REQUIRE(model.optimizer().get_param_presolve());

    // Enabling info disables presolve inside CPLEX; disabling info must restore it.
    model.optimizer().set_param_infeasible_or_unbounded_info(true);
    model.optimizer().set_param_infeasible_or_unbounded_info(false);
    CHECK(model.optimizer().get_param_presolve());
}
#endif

TEST_CASE("LP: integer tolerance duplicate detection is independent", "[LP]") {
    auto optimizer = OPTIMIZER().with_tol_mip_absolute_gap(1e-5);
    CHECK_NOTHROW(optimizer.with_tol_integer(1e-6));
    CHECK_THROWS(optimizer.with_tol_integer(1e-7));
}

TEST_CASE("LP: nested optimizer resource limits are per invocation", "[LP]") {
    Env env;
    Model parent(env);
    Model child(env);
    parent.use(OPTIMIZER().with_time_limit(1.).with_thread_limit(2));
    child.use(OPTIMIZER().with_time_limit(120.).with_thread_limit(4));

    for (unsigned int invocation = 0; invocation < 2; ++invocation) {
        with_nested_resource_limits(parent.optimizer(), child.optimizer(), [&] {
            CHECK(child.optimizer().get_param_time_limit() <= 1.);
            CHECK(child.optimizer().get_param_thread_limit() == 2);
        });
        CHECK(child.optimizer().get_param_time_limit() == 120.);
        CHECK(child.optimizer().get_param_thread_limit() == 4);
    }
}

TEST_CASE("LP: reformulation inheritance preserves explicit child parameters", "[LP]") {
    Env env;
    Model parent(env);
    parent.use(OPTIMIZER()
                   .with_logs(true)
                   .with_presolve(false)
                   .with_best_bound_stop(10.)
                   .with_best_obj_stop(-10.)
                   .with_tol_feasibility(1e-5));

    SECTION("unset child values inherit") {
        Model child(env);
        child.use(OPTIMIZER());
        inherit_reformulation_parameters(parent.optimizer(), child.optimizer());
        CHECK(child.optimizer().get_param_presolve() == false);
        CHECK(child.optimizer().get_param_best_bound_stop() == 10.);
        CHECK(child.optimizer().get_param_best_obj_stop() == -10.);
        CHECK(child.optimizer().get_tol_feasibility() == 1e-5);
        CHECK(child.optimizer().get_param_logs() == env.get_param_logs());
    }

    SECTION("explicit child values win") {
        Model child(env);
        child.use(OPTIMIZER()
                      .with_logs(false)
                      .with_presolve(true)
                      .with_best_bound_stop(20.)
                      .with_best_obj_stop(-20.)
                      .with_tol_feasibility(1e-7));
        inherit_reformulation_parameters(parent.optimizer(), child.optimizer());
        CHECK(child.optimizer().get_param_presolve() == true);
        CHECK(child.optimizer().get_param_best_bound_stop() == 20.);
        CHECK(child.optimizer().get_param_best_obj_stop() == -20.);
        CHECK(child.optimizer().get_tol_feasibility() == 1e-7);
        CHECK(child.optimizer().get_param_logs() == false);
    }
}

TEST_CASE("LP: bounded model has a unique optimum", "[LP]") {
    // min -3 x - 2 y; x + y <= 4, x <= 2, y <= 3, x,y >= 0.
    // Unique optimum: (x,y) = (2,2), objective -10.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, Inf, Continuous, -3, "x");
    const auto y = model.add_var(0, Inf, Continuous, -2, "y");
    model.add_ctr(x + y <= 4);
    model.add_ctr(x <= 2);
    model.add_ctr(y <= 3);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -10_a);
    CHECK(model.get_best_bound() == -10_a);
    CHECK(model.optimizer().get_relative_gap() == 0_a);
    CHECK(model.optimizer().get_absolute_gap() == 0_a);
    CHECK(model.get_var_primal(x) == 2_a);
    CHECK(model.get_var_primal(y) == 2_a);
}

TEST_CASE("LP: one factory creates independent optimizer instances", "[LP]") {
    Env env;
    auto factory = OPTIMIZER();

    Model first(env);
    const auto x = first.add_var(1, 3, Continuous, 1, "x");
    first.use(factory);

    Model second(env);
    const auto y = second.add_var(0, 2, Continuous, -1, "y");
    second.use(factory);

    first.optimize();
    second.optimize();
    CHECK(first.get_var_primal(x) == 1_a);
    CHECK(first.get_best_obj() == 1_a);
    CHECK(second.get_var_primal(y) == 2_a);
    CHECK(second.get_best_obj() == -2_a);
}

TEST_CASE("LP: removals remain synchronized across repeated solves", "[LP]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 10, Continuous, -1, "x");
    const auto y = model.add_var(0, 10, Continuous, -2, "y");
    const auto capacity = model.add_ctr(x + y <= 5);
    model.use(OPTIMIZER());

    model.optimize();
    CHECK(model.get_best_obj() == -10_a);
    CHECK(model.get_var_primal(y) == 5_a);

    model.remove(y);
    model.optimize();
    CHECK(model.get_best_obj() == -5_a);
    CHECK(model.get_var_primal(x) == 5_a);

    model.remove(capacity);
    model.optimize();
    CHECK(model.get_best_obj() == -10_a);
    CHECK(model.get_var_primal(x) == 10_a);
}

TEST_CASE("LP: equality and mixed row types", "[LP]") {
    // x + 2y = 4, x + y >= 3, x - y <= 1, x,y >= 0.
    // These rows uniquely imply (x,y) = (2,1); min x+y = 3.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, Inf, Continuous, 1, "x");
    const auto y = model.add_var(0, Inf, Continuous, 1, "y");
    model.add_ctr(x + 2 * y == 4);
    model.add_ctr(x + y >= 3);
    model.add_ctr(x - y <= 1);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 3_a);
    CHECK(model.get_var_primal(x) == 2_a);
    CHECK(model.get_var_primal(y) == 1_a);
}

TEST_CASE("LP: variable-bound corner cases", "[LP]") {
    // min x + 2y - z with x=2, y>=-1, z<=3, and free f fixed by f=0.
    // Unique optimum: (2,-1,3,0), objective -3.
    Env env;
    Model model(env);
    const auto x = model.add_var(2, 2, Continuous, 1, "fixed");
    const auto y = model.add_var(-1, Inf, Continuous, 2, "lower_bounded");
    const auto z = model.add_var(-Inf, 3, Continuous, -1, "upper_bounded");
    const auto f = model.add_var(-Inf, Inf, Continuous, 0, "free");
    model.add_ctr(f == 0);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -3_a);
    CHECK(model.get_var_primal(x) == 2_a);
    CHECK(model.get_var_primal(y) == -1_a);
    CHECK(model.get_var_primal(z) == 3_a);
    CHECK(model.get_var_primal(f) == 0_a);
}

TEST_CASE("LP: objective and repeated model updates", "[LP]") {
    // Initially min x+5 over 0<=x<=10. Every later optimum is unique.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 10, Continuous, 1, "x");
    const auto c = model.add_ctr(x >= 0);
    model.set_obj_const(5);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_best_obj() == 5_a);
    CHECK(model.get_var_primal(x) == 0_a);

    model.set_var_lb(x, 2);
    model.optimize();
    CHECK(model.get_best_obj() == 7_a);
    CHECK(model.get_var_primal(x) == 2_a);

    model.set_var_ub(x, 4);
    model.set_var_obj(x, -1);
    model.optimize();
    CHECK(model.get_best_obj() == 1_a);
    CHECK(model.get_var_primal(x) == 4_a);

    model.set_obj_expr(2 * x + 1);
    model.optimize();
    CHECK(model.get_best_obj() == 5_a);
    CHECK(model.get_var_primal(x) == 2_a);

    model.set_ctr_rhs(c, 3);
    model.optimize();
    CHECK(model.get_best_obj() == 7_a);
    CHECK(model.get_var_primal(x) == 3_a);

    model.set_ctr_type(c, LessOrEqual);
    model.set_ctr_rhs(c, 3.5);
    model.set_var_lb(x, 0);
    model.set_obj_expr(-x);
    model.optimize();
    CHECK(model.get_best_obj() == -3.5_a);
    CHECK(model.get_var_primal(x) == 3.5_a);

    model.set_mat_coeff(c, x, 2);
    model.optimize();
    CHECK(model.get_best_obj() == -1.75_a);
    CHECK(model.get_var_primal(x) == 1.75_a);
}

TEST_CASE("LP: redundant and zero-coefficient rows", "[LP]") {
    // min x subject to x>=1, x<=2, and 0*x<=0. Optimum x=1.
    Env env;
    Model model(env);
    const auto x = model.add_var(-Inf, Inf, Continuous, 1, "x");
    model.add_ctr(x >= 1);
    model.add_ctr(x <= 2);
    model.add_ctr(0 * x <= 0);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 1_a);
    CHECK(model.get_var_primal(x) == 1_a);
}

TEST_CASE("LP: infeasible status", "[LP]") {
    // x>=1 and x<=0 is infeasible.
    Env env;
    Model model(env);
    const auto x = model.add_var(-Inf, Inf, Continuous, 0, "x");
    model.add_ctr(x >= 1);
    model.add_ctr(x <= 0);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Infeasible);
    CHECK(model.get_reason() == Proved);
    CHECK(is_pos_inf(model.get_best_obj()));
    CHECK(is_pos_inf(model.get_best_bound()));
    CHECK_THROWS_WITH(save_primal(model), "Primal values not available.");
}

TEST_CASE("LP: unbounded status", "[LP]") {
    // min -x with x>=0 is unbounded below.
    Env env;
    Model model(env);
    const auto x = model.add_var(-Inf, Inf, Continuous, -1, "x");
    model.add_ctr(x >= 0);
    model.use(OPTIMIZER().with_presolve(false));
    model.optimize();
    CHECK(model.get_status() == Unbounded);
    CHECK(model.get_reason() == Proved);
    CHECK(is_neg_inf(model.get_best_obj()));
    CHECK(is_neg_inf(model.get_best_bound()));
}

#ifdef WRAPPER_HAS_RAY
TEST_CASE("LP: primal ray certifies unboundedness", "[LP]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0, Inf, Continuous, -1, "x");
    model.use(OPTIMIZER().with_infeasible_or_unbounded_info(true));
    model.optimize();
    REQUIRE(model.get_status() == Unbounded);
    const double ray = model.get_var_ray(x);
    CHECK(ray >= -1e-7);
    CHECK(-ray < -1e-7);
}
#endif

#ifdef WRAPPER_HAS_QUADRATIC
TEST_CASE("LP: convex quadratic objective", "[LP]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 4, Continuous, -4, "x");
    model.set_obj_expr(x * x - 4 * x);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 2_a);
    CHECK(model.get_best_obj() == -4_a);

    model.set_obj_expr(x * x - 2 * x);
    CHECK(model.get_status() == Loaded);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 1_a);
    CHECK(model.get_best_obj() == -1_a);
}

#ifdef OPTIMIZER_IS_Gurobi
TEST_CASE("LP: failed optimizer replacement restores the previous solver", "[LP][lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 4., Continuous, 0.);
    model.set_obj_expr(x * x - 2. * x);
    model.use(Gurobi());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);

    CHECK_THROWS(model.use(GLPK()));
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 1_a);
    CHECK(model.get_best_obj() == -1_a);
    CHECK(model.optimizer().is<Optimizers::Gurobi>());
}
#endif

#ifdef WRAPPER_HAS_QUADRATIC_CONSTRAINT
TEST_CASE("LP: convex quadratic constraint", "[LP]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 4, Continuous, -1, "x");
    model.add_qctr(x * x - 4, LessOrEqual);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 2_a);
    CHECK(model.get_best_obj() == -2_a);
}
#endif
#endif

namespace {

    // Checks the result of the optimizer of t_model, after edits, against a fresh solve of a copy of t_model.
    void check_against_fresh_solve(const Model& t_model, const std::vector<Var>& t_vars, const std::vector<Ctr>& t_ctrs) {

        Model fresh = t_model.copy();
        fresh.use(OPTIMIZER().with_infeasible_or_unbounded_info(true));
        fresh.optimize();

        const auto status = t_model.get_status();
        REQUIRE(status == fresh.get_status());

        const auto activity = [&](const Ctr& t_ctr, const auto& t_value) {
            double result = 0.;
            for (const auto& [var, coefficient] : t_model.get_ctr_row(t_ctr)) {
                result += coefficient * t_value(var);
            }
            return result;
        };

        if (status == Optimal) {

            CHECK(t_model.get_best_obj() == Catch::Approx(fresh.get_best_obj()).margin(1e-6));

            // Primal feasibility and objective value of the returned point
            const auto primal = [&](const Var& t_var) { return t_model.get_var_primal(t_var); };
            double objective = t_model.get_obj_expr().affine().constant();
            for (const auto& var : t_vars) {
                CHECK(primal(var) >= t_model.get_var_lb(var) - 1e-6);
                CHECK(primal(var) <= t_model.get_var_ub(var) + 1e-6);
                objective += t_model.get_var_obj(var) * primal(var);
            }
            CHECK(objective == Catch::Approx(t_model.get_best_obj()).margin(1e-6));
            for (const auto& ctr : t_ctrs) {
                const double lhs = activity(ctr, primal), rhs = t_model.get_ctr_rhs(ctr);
                switch (t_model.get_ctr_type(ctr)) {
                    case LessOrEqual: CHECK(lhs <= rhs + 1e-6); break;
                    case GreaterOrEqual: CHECK(lhs >= rhs - 1e-6); break;
                    default: CHECK(lhs == Catch::Approx(rhs).margin(1e-6));
                }
            }

            // Reduced costs are c - A^T y, and c x = y b + rc x (complementary slackness).
            double dual_objective = 0.;
            for (const auto& ctr : t_ctrs) {
                dual_objective += t_model.get_ctr_dual(ctr) * t_model.get_ctr_rhs(ctr);
            }
            for (const auto& var : t_vars) {
                double reduced_cost = t_model.get_var_obj(var);
                for (const auto& [ctr, coefficient] : t_model.get_var_column(var)) {
                    reduced_cost -= coefficient * t_model.get_ctr_dual(ctr);
                }
                CHECK(t_model.get_var_reduced_cost(var) == Catch::Approx(reduced_cost).margin(1e-6));
                dual_objective += t_model.get_var_reduced_cost(var) * primal(var);
            }
            CHECK(dual_objective + t_model.get_obj_expr().affine().constant() == Catch::Approx(t_model.get_best_obj()).margin(1e-6));
        }

#ifdef WRAPPER_HAS_FARKAS
        if (status == Infeasible) {
            // y >= 0 on >= rows, y <= 0 on <= rows, and y^T b > max { y^T A x : l <= x <= u }.
            double bound = 0.;
            for (const auto& ctr : t_ctrs) {
                const double y = t_model.get_ctr_farkas(ctr);
                if (t_model.get_ctr_type(ctr) == GreaterOrEqual) { CHECK(y >= -1e-9); }
                if (t_model.get_ctr_type(ctr) == LessOrEqual) { CHECK(y <= 1e-9); }
                bound += y * t_model.get_ctr_rhs(ctr);
            }
            for (const auto& var : t_vars) {
                double d = 0.;
                for (const auto& [ctr, coefficient] : t_model.get_var_column(var)) {
                    d += coefficient * t_model.get_ctr_farkas(ctr);
                }
                bound -= d > 0 ? d * t_model.get_var_ub(var) : d * t_model.get_var_lb(var);
            }
            CHECK(bound > 1e-6);
        }
#endif
    }

}

TEST_CASE("LP: a new column may enter a constraint added since the last solve", "[LP][lifecycle]") {
    // min -x - y  s.t.  x + y <= 3 (added after a solve), then y enters it through its column: optimum -3.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, 2, Continuous, -1, "x");
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_best_obj() == -2_a);

    const auto capacity = model.add_ctr(x <= 3);
    const auto y = model.add_var(0, 2, Continuous, -1, LinExpr<Ctr>(capacity), "y");
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -3_a);
    CHECK(model.get_var_primal(x) + model.get_var_primal(y) == 3_a);
}

TEST_CASE("LP: random edit sequences match fresh solves", "[LP][lifecycle]") {

    for (const unsigned int seed : { 1u, 2u, 3u, 4u }) {

        INFO("seed " << seed);
        std::mt19937 engine(seed);
        const auto uniform = [&](double t_lb, double t_ub) { return std::uniform_real_distribution<double>(t_lb, t_ub)(engine); };
        const auto pick = [&](std::size_t t_size) { return std::uniform_int_distribution<std::size_t>(0, t_size - 1)(engine); };
        const auto random_type = [&]() { const auto i = pick(3); return i == 0 ? LessOrEqual : i == 1 ? GreaterOrEqual : Equal; };

        // Variables are bounded: every problem is feasible and bounded, or infeasible.
        Env env;
        Model model(env);
        std::vector<Var> vars;
        std::vector<Ctr> ctrs;
        for (unsigned int j = 0 ; j < 6 ; ++j) {
            vars.push_back(model.add_var(uniform(-5, 0), uniform(0, 5), Continuous, uniform(-3, 3)));
        }
        const auto random_row = [&]() {
            LinExpr<Var> row;
            for (const auto& var : vars) {
                if (uniform(0, 1) < .6) { row += uniform(-3, 3) * var; }
            }
            return row;
        };
        for (unsigned int i = 0 ; i < 4 ; ++i) {
            ctrs.push_back(model.add_ctr(random_row(), i == 0 ? Equal : random_type(), uniform(-3, 3)));
        }
        // Farkas certificates are only computed with this option.
        model.use(OPTIMIZER().with_infeasible_or_unbounded_info(true));

        for (unsigned int round = 0 ; round < 40 ; ++round) {

            INFO("round " << round);
            for (unsigned int edit = 0 ; edit < 3 ; ++edit) {
                switch (pick(8)) {
                    case 0: {
                        const auto& var = vars[pick(vars.size())];
                        const double lb = uniform(-5, 2);
                        model.set_var_lb(var, std::min(lb, model.get_var_ub(var)));
                        model.set_var_ub(var, std::max(lb, model.get_var_ub(var)) + uniform(0, 3));
                        break;
                    }
                    case 1: model.set_var_obj(vars[pick(vars.size())], uniform(-3, 3)); break;
                    case 2: model.set_ctr_rhs(ctrs[pick(ctrs.size())], uniform(-3, 3)); break;
                    case 3: {
                        const double value = uniform(0, 1) < .3 ? 0. : uniform(-3, 3);
                        model.set_mat_coeff(ctrs[pick(ctrs.size())], vars[pick(vars.size())], value);
                        break;
                    }
                    case 4: {
                        LinExpr<Ctr> column;
                        // The column may enter constraints added since the last solve, which are still pending.
                        for (const auto& ctr : ctrs) {
                            if (uniform(0, 1) < .5) { column += uniform(-3, 3) * ctr; }
                        }
                        vars.push_back(model.add_var(uniform(-5, 0), uniform(0, 5), Continuous, uniform(-3, 3), std::move(column)));
                        break;
                    }
                    case 5: ctrs.push_back(model.add_ctr(random_row(), random_type(), uniform(-3, 3))); break;
                    case 6: {
                        if (vars.size() > 2) {
                            const auto index = pick(vars.size());
                            model.remove(vars[index]);
                            vars.erase(vars.begin() + (long) index);
                        }
                        break;
                    }
                    default: {
                        if (ctrs.size() > 1) {
                            const auto index = pick(ctrs.size());
                            model.remove(ctrs[index]);
                            ctrs.erase(ctrs.begin() + (long) index);
                        }
                    }
                }
            }

            model.optimize();
            check_against_fresh_solve(model, vars, ctrs);
        }
    }
}

TEST_CASE("LP: dual values follow idol row conventions", "[LP]") {
    // min x subject to x>=1 and x<=2. Duals are 1 and 0, respectively.
    Env env;
    Model model(env);
    const auto x = model.add_var(-Inf, Inf, Continuous, 1, "x");
    const auto lower = model.add_ctr(x >= 1);
    const auto upper = model.add_ctr(x <= 2);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_ctr_dual(lower) == 1_a);
    CHECK(model.get_ctr_dual(upper) == 0_a);
}

TEST_CASE("LP: reduced costs follow minimization convention", "[LP]") {
    // min 2x+y subject to y>=1, x,y>=0. At (0,1), rc(x)=2.
    Env env;
    Model model(env);
    const auto x = model.add_var(0, Inf, Continuous, 2, "x");
    const auto y = model.add_var(0, Inf, Continuous, 1, "y");
    model.add_ctr(y >= 1);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 0_a);
    CHECK(model.get_var_reduced_cost(x) == 2_a);
    CHECK(model.get_var_reduced_cost(y) == 0_a);
}

#ifdef OPTIMIZER_IS_OsiClp
TEST_CASE("LP: Farkas certificate of an infeasible problem without columns", "[LP]") {
    // As the first restricted master problem of Farkas pricing: rows without columns. Clp proves infeasibility
    // without simplex iterations and has no ray; the certificate comes from the phase-one problem.
    Env env;
    Model model(env);
    const auto c1 = model.add_ctr(TempCtr(LinExpr<Var>(), GreaterOrEqual, 1.));
    const auto c2 = model.add_ctr(TempCtr(LinExpr<Var>(), LessOrEqual, -2.));
    const auto c3 = model.add_ctr(TempCtr(LinExpr<Var>(), GreaterOrEqual, -1.));
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Infeasible);
    const double p1 = model.get_ctr_farkas(c1);
    const double p2 = model.get_ctr_farkas(c2);
    const double p3 = model.get_ctr_farkas(c3);
    // Signs of a minimization dual (>= rows: nonnegative, <= rows: nonpositive) and b^T p > 0.
    CHECK(p1 >= -1e-9);
    CHECK(p2 <= 1e-9);
    CHECK(p3 >= -1e-9);
    CHECK(1. * p1 - 2. * p2 - 1. * p3 > 1e-7);
}
#endif

#ifdef WRAPPER_HAS_FARKAS
TEST_CASE("LP: Farkas certificate proves infeasibility", "[LP]") {
    // u-2v-w>=3, -2u+v-w>=2, u,v,w>=0 is infeasible. For returned
    // multipliers p,q, A^T(p,q)<=0 and b^T(p,q)>0 certify infeasibility.
    Env env;
    Model model(env);
    const auto u = model.add_var(0, Inf, Continuous, 0, "u");
    const auto v = model.add_var(0, Inf, Continuous, 0, "v");
    const auto w = model.add_var(0, Inf, Continuous, 0, "w");
    const auto c1 = model.add_ctr(u - 2 * v - w >= 3);
    const auto c2 = model.add_ctr(-2 * u + v - w >= 2);
    model.use(OPTIMIZER().with_infeasible_or_unbounded_info(true));
    model.optimize();
    REQUIRE(model.get_status() == Infeasible);
    const double p = model.get_ctr_farkas(c1);
    const double q = model.get_ctr_farkas(c2);
    CHECK(p - 2 * q <= 1e-7);
    CHECK(-2 * p + q <= 1e-7);
    CHECK(-p - q <= 1e-7);
    CHECK(3 * p + 2 * q > 1e-7);
}
#endif

namespace {
    // min -x - 2y - w + z s.t. x + y <= 4 (tight), x - y >= -2 (tight), x <= 3 (slack): the unique optimum is
    // x = 1, y = 3, w = 5 (at its upper bound) and z = 0 (at its lower bound), with value -12.
    struct BasisLP {
        Env env;
        Model model{env};
        Var x = model.add_var(0., 10., Continuous, -1., "x");
        Var y = model.add_var(0., 10., Continuous, -2., "y");
        Var w = model.add_var(0., 5., Continuous, -1., "w");
        Var z = model.add_var(0., 5., Continuous, 1., "z");
        Ctr capacity = model.add_ctr(x + y <= 4., "capacity");
        Ctr balance = model.add_ctr(x - y >= -2., "balance");
        Ctr slack = model.add_ctr(x <= 3., "slack");
    };
}

TEST_CASE("LP: the basis of an optimal solution", "[LP][basis]") {
    BasisLP lp;
    lp.model.use(OPTIMIZER());
    CHECK_FALSE(lp.model.has_basis());
    CHECK(lp.model.supports_basis());

    lp.model.optimize();
    REQUIRE(lp.model.get_status() == Optimal);
    CHECK(lp.model.get_best_obj() == -12._a);
    REQUIRE(lp.model.has_basis());

    const auto basis = lp.model.get_basis();
    CHECK(basis.variables.at(lp.x) == BasisStatus::Basic);
    CHECK(basis.variables.at(lp.y) == BasisStatus::Basic);
    CHECK(basis.variables.at(lp.w) == BasisStatus::AtUpper);
    CHECK(basis.variables.at(lp.z) == BasisStatus::AtLower);
    CHECK(basis.constraints.at(lp.capacity) == BasisStatus::AtUpper);
    CHECK(basis.constraints.at(lp.balance) == BasisStatus::AtLower);
    CHECK(basis.constraints.at(lp.slack) == BasisStatus::Basic);

    lp.model.set_var_ub(lp.w, 4.);
    CHECK_FALSE(lp.model.has_basis());
}

TEST_CASE("LP: a basis warm starts the solve of a modified problem", "[LP][basis]") {
    BasisLP lp;
    lp.model.use(OPTIMIZER());
    lp.model.optimize();
    REQUIRE(lp.model.has_basis());
    const auto basis = lp.model.get_basis();

    SECTION("after adding a constraint, which is basic") {
        // y <= 2.5 moves the optimum to x = 1.5, y = 2.5, with w = 5.
        lp.model.add_ctr(lp.y <= 2.5);
        lp.model.set_basis(basis);
        lp.model.optimize();
        REQUIRE(lp.model.get_status() == Optimal);
        CHECK(lp.model.get_best_obj() == -11.5_a);
        CHECK(lp.model.get_var_primal(lp.x) == 1.5_a);
    }

    SECTION("after changing bounds") {
        lp.model.set_var_ub(lp.y, 2.);
        lp.model.set_var_lb(lp.z, 1.);
        lp.model.set_basis(basis);
        lp.model.optimize();
        REQUIRE(lp.model.get_status() == Optimal);
        // x = 2, y = 2, w = 5, z = 1.
        CHECK(lp.model.get_best_obj() == -10._a);
    }

    SECTION("after removing a constraint and a variable of the basis") {
        lp.model.remove(lp.slack);
        lp.model.remove(lp.z);
        lp.model.set_basis(basis);
        lp.model.optimize();
        REQUIRE(lp.model.get_status() == Optimal);
        CHECK(lp.model.get_best_obj() == -12._a);
    }

    SECTION("after adding a variable, which is non-basic") {
        const auto v = lp.model.add_var(0., 1., Continuous, -10., "v");
        lp.model.set_mat_coeff(lp.capacity, v, 1.);
        lp.model.set_basis(basis);
        lp.model.optimize();
        REQUIRE(lp.model.get_status() == Optimal);
        // v = 1 takes one unit of capacity: x + y <= 3 with y <= x + 2 gives x = 0.5, y = 2.5.
        CHECK(lp.model.get_best_obj() == -20.5_a);
    }

    SECTION("the result does not depend on an invalid basis") {
        Basis all_basic;
        for (const auto& var : lp.model.vars()) { all_basic.variables.emplace(var, BasisStatus::Basic); }
        for (const auto& ctr : lp.model.ctrs()) { all_basic.constraints.emplace(ctr, BasisStatus::Basic); }
        lp.model.set_basis(all_basic);
        lp.model.optimize();
        REQUIRE(lp.model.get_status() == Optimal);
        CHECK(lp.model.get_best_obj() == -12._a);
    }

    SECTION("a status inconsistent with the bounds is replaced") {
        Basis inconsistent = basis;
        inconsistent.variables[lp.x] = BasisStatus::AtUpper;
        inconsistent.variables[lp.w] = BasisStatus::Free;
        lp.model.set_basis(inconsistent);
        lp.model.optimize();
        REQUIRE(lp.model.get_status() == Optimal);
        CHECK(lp.model.get_best_obj() == -12._a);
    }
}

TEST_CASE("LP: an equality constraint in a basis", "[LP][basis]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 1.);
    const auto y = model.add_var(0., 10., Continuous, 2.);
    const auto sum = model.add_ctr(x + y == 4.);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    REQUIRE(model.has_basis());
    auto basis = model.get_basis();
    CHECK(basis.variables.at(x) == BasisStatus::Basic);
    CHECK(basis.variables.at(y) == BasisStatus::AtLower);
    CHECK(basis.constraints.at(sum) == BasisStatus::AtLower);

    model.set_var_lb(y, 1.);
    model.set_basis(basis);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == 5._a);
}

TEST_CASE("LP: a solve from an optimal basis stops at its vertex", "[LP][basis]") {
    // min -x - y s.t. x + y <= 4, x <= 3, y <= 3: both (3, 1) and (1, 3) are optimal. A solve that starts from the
    // optimal basis of one of them stops there, whichever the solver finds from scratch.
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, -1., "x");
    const auto y = model.add_var(0., 10., Continuous, -1., "y");
    const auto sum = model.add_ctr(x + y <= 4., "sum");
    const auto x_cap = model.add_ctr(x <= 3., "x_cap");
    const auto y_cap = model.add_ctr(y <= 3., "y_cap");
    model.use(OPTIMIZER());

    const auto solve_from = [&](const Ctr& t_tight_cap, const Ctr& t_slack_cap) {
        Basis basis;
        basis.variables.emplace(x, BasisStatus::Basic);
        basis.variables.emplace(y, BasisStatus::Basic);
        basis.constraints.emplace(sum, BasisStatus::AtUpper);
        basis.constraints.emplace(t_tight_cap, BasisStatus::AtUpper);
        basis.constraints.emplace(t_slack_cap, BasisStatus::Basic);
        model.set_basis(basis);
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == -4._a);
        return model.get_var_primal(x);
    };

    // Each solve is preceded by a change of the problem, so that the solver cannot reuse its last solution.
    model.set_var_ub(x, 9.);
    CHECK(solve_from(x_cap, y_cap) == 3._a);
    model.set_var_ub(x, 10.);
    CHECK(solve_from(y_cap, x_cap) == 1._a);
    model.set_var_ub(x, 9.);
    CHECK(solve_from(x_cap, y_cap) == 3._a);
}

TEST_CASE("LP: a basis without constraints", "[LP][basis]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, -1.);
    model.use(OPTIMIZER());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    REQUIRE(model.has_basis());
    const auto basis = model.get_basis();
    CHECK(basis.variables.at(x) == BasisStatus::AtUpper);
    CHECK(basis.constraints.empty());

    model.set_var_ub(x, 2.);
    model.set_basis(basis);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == -2._a);
}
