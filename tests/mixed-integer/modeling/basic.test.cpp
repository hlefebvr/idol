#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.h"
#include "idol/robust/optimizers/critical-value-column-and-constraint-generation/CriticalValueColumnAndConstraintGeneration.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#ifdef IDOL_USE_MIBS
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#endif

using namespace idol;
using Catch::Approx;

TEST_CASE("Environment keeps infeasible-or-unbounded information separate from the best-bound stop", "[basic][environment]") {
    Env env;
    const double best_bound_stop = 42.;
    env.set_param_best_bound_stop(best_bound_stop);

    env.set_param_infeasible_or_unbounded_info(true);
    CHECK(env.get_param_infeasible_or_unbounded_info());
    CHECK(env.get_param_best_bound_stop() == best_bound_stop);

    env.set_param_infeasible_or_unbounded_info(false);
    CHECK_FALSE(env.get_param_infeasible_or_unbounded_info());
    CHECK(env.get_param_best_bound_stop() == best_bound_stop);
}

TEST_CASE("Composite optimizer clones retain common factory parameters", "[basic][optimizer-factory]") {
    Env env;
    Model uncertainty_set(env);
    Bilevel::Description bilevel_description(env);
    Robust::Description robust_description(uncertainty_set);

    SECTION("column-and-constraint generation") {
        Robust::ColumnAndConstraintGeneration factory(robust_description, bilevel_description);
        factory.with_logs(true);
        std::unique_ptr<OptimizerFactory> clone(factory.clone());
        CHECK_THROWS(clone->as<Robust::ColumnAndConstraintGeneration>().with_logs(false));
    }
}

TEST_CASE("Basic expression algebra preserves coefficients", "[basic][expressions]") {
    Env env;
    const Var x(env, -Inf, Inf, Continuous, 0., "x");
    const Var y(env, -Inf, Inf, Continuous, 0., "y");

    const LinExpr<Var> linear = 2 * x - 3 * y + x;
    CHECK(linear.get(x) == 3.);
    CHECK(linear.get(y) == -3.);

    const AffExpr<Var> affine = 5 + 2 * linear - x;
    CHECK(affine.constant() == 5.);
    CHECK(affine.linear().get(x) == 5.);
    CHECK(affine.linear().get(y) == -6.);

    const auto summed = idol_Sum(i, Range(3), (i + 1.) * x);
    CHECK(summed.get(x) == 6.);

    const QuadExpr<Var> quadratic = 2 * x * x + 3 * x * y - y * x + 4 * y + 7;
    CHECK(quadratic.get(CommutativePair<Var>(x, x)) == 2.);
    CHECK(quadratic.get(CommutativePair<Var>(x, y)) == 2.);
    CHECK(quadratic.affine().linear().get(y) == 4.);
    CHECK(quadratic.affine().constant() == 7.);
}

TEST_CASE("Variables have independent model-specific versions", "[basic][variables][model-state]") {
    Env env;
    const Var shared(env, -2., 8., Integer, 3., "shared");
    Model first(env);
    Model second(env);
    first.add(shared);
    second.add(shared);

    first.set_var_lb(shared, 1.);
    first.set_var_ub(shared, 5.);
    first.set_var_type(shared, Binary);
    first.set_var_obj(shared, 9.);

    CHECK(shared.name() == "shared");
    CHECK(first.get_var_lb(shared) == 1.);
    CHECK(first.get_var_ub(shared) == 5.);
    CHECK(first.get_var_type(shared) == Binary);
    CHECK(first.get_var_obj(shared) == 9.);
    CHECK(second.get_var_lb(shared) == -2.);
    CHECK(second.get_var_ub(shared) == 8.);
    CHECK(second.get_var_type(shared) == Integer);
    CHECK(second.get_var_obj(shared) == 3.);

    const auto vector = first.add_vars(Dim<1>(3), 0., 1., Continuous, 2., "v");
    CHECK(vector.size() == 3);
    CHECK(first.get_var_type(vector[1]) == Continuous);
    CHECK(first.get_var_obj(vector[1]) == 2.);
    CHECK(vector[1].name() == "v_1");
}

TEST_CASE("Linear constraints expose and update model state", "[basic][constraints]") {
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(2), 0., Inf, Continuous, 0., "x");
    const auto le = model.add_ctr(2 * x[0] + x[1] <= 7, "le");
    const auto ge = model.add_ctr(x[0] - x[1] >= -2, "ge");
    const auto eq = model.add_ctr(x[0] + x[1] == 3, "eq");

    CHECK(model.get_ctr_type(le) == LessOrEqual);
    CHECK(model.get_ctr_type(ge) == GreaterOrEqual);
    CHECK(model.get_ctr_type(eq) == Equal);
    CHECK(model.get_ctr_rhs(le) == 7.);
    CHECK(model.get_mat_coeff(le, x[0]) == 2.);

    model.set_ctr_rhs(le, 8.);
    model.set_ctr_type(le, Equal);
    model.set_mat_coeff(le, x[1], 4.);
    CHECK(model.get_ctr_rhs(le) == 8.);
    CHECK(model.get_ctr_type(le) == Equal);
    CHECK(model.get_ctr_row(le).get(x[1]) == 4.);
    CHECK(model.get_var_column(x[1]).get(le) == 4.);

    model.remove(ge);
    CHECK_FALSE(model.has(ge));
}

TEST_CASE("Objective state supports affine and quadratic expressions", "[basic][objective]") {
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(2), -Inf, Inf, Continuous, 0., "x");

    model.set_obj_expr(2 * x[0] - x[1] + 4);
    CHECK(model.get_obj_expr().affine().constant() == 4.);
    CHECK(model.get_var_obj(x[0]) == 2.);

    model.set_obj_expr(x[0] * x[0] + 3 * x[0] * x[1] + x[1] + 6);
    CHECK(model.get_obj_expr().get(CommutativePair<Var>(x[0], x[0])) == 1.);
    CHECK(model.get_obj_expr().get(CommutativePair<Var>(x[0], x[1])) == 3.);
    CHECK(model.get_obj_expr().affine().constant() == 6.);
    model.set_var_obj(x[1], 5.);
    CHECK(model.get_obj_expr().affine().linear().get(x[1]) == 5.);
}

TEST_CASE("Copying a model preserves and isolates its formulation", "[basic][model-copy]") {
    Env env;
    Model original(env);
    const auto x = original.add_var(0., 4., Integer, 2., "x");
    const auto c = original.add_ctr(3 * x <= 9, "capacity");
    Model copy = original.copy();
    CHECK(copy.has(x));
    CHECK(copy.has(c));
    CHECK(copy.get_var_ub(x) == 4.);
    CHECK(copy.get_ctr_rhs(c) == 9.);

    copy.set_var_ub(x, 2.);
    copy.set_ctr_rhs(c, 6.);
    copy.set_var_obj(x, 7.);
    CHECK(original.get_var_ub(x) == 4.);
    CHECK(original.get_ctr_rhs(c) == 9.);
    CHECK(original.get_var_obj(x) == 2.);
}

TEST_CASE("Model edits hide results until reoptimization", "[basic][model-lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., Inf, Continuous, 1., "x");
    const auto minimum = model.add_ctr(x >= 1.);
    model.use(GLPK());

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 1.);

    model.set_var_lb(x, 2.);
    CHECK(model.get_status() == Loaded);
    CHECK(model.get_reason() == NotSpecified);
    CHECK(is_pos_inf(model.get_best_obj()));
    CHECK(is_neg_inf(model.get_best_bound()));
    CHECK(model.get_n_solutions() == 0);
    CHECK_THROWS(model.get_var_primal(x));
    CHECK_THROWS(model.get_var_reduced_cost(x));
    CHECK_THROWS(model.get_var_ray(x));
    CHECK_THROWS(model.get_ctr_dual(minimum));
    CHECK_THROWS(model.get_ctr_farkas(minimum));

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 2.);

    model.add_ctr(x >= 3.);
    CHECK(model.get_status() == Loaded);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == 3.);
}

TEST_CASE("Column replacement uses the model's storage", "[basic][model-lifecycle]") {
    for (const auto storage : {Model::RowOriented, Model::ColumnOriented, Model::Both}) {
        Env env;
        Model model(env, storage);
        const auto x = model.add_var(0., 10., Continuous, 1., "x");
        const auto minimum = model.add_ctr(x >= 4.);
        model.use(GLPK());

        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        REQUIRE(model.get_var_primal(x) == Approx(4.));

        LinExpr<Ctr> column;
        column.set(minimum, 2.);
        model.set_var_column(x, column);

        CHECK(model.get_mat_coeff(minimum, x) == Approx(2.));
        CHECK(model.get_status() == Loaded);
        CHECK_THROWS(model.get_var_primal(x));

        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_var_primal(x) == Approx(2.));
        CHECK(model.get_best_obj() == Approx(2.));
    }
}

TEST_CASE("Replacement rows and columns reject unknown objects before mutation", "[basic][model-lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 1., "x");
    const auto minimum = model.add_ctr(x >= 4.);
    const Var unknown_var(env, 0., 10., Continuous, 0., "unknown_var");
    const Ctr unknown_ctr(env, LessOrEqual, 0., "unknown_ctr");
    model.use(GLPK());
    model.optimize();
    REQUIRE(model.get_status() == Optimal);

    LinExpr<Var> row;
    row.set(unknown_var, 2.);
    CHECK_THROWS(model.set_ctr_row(minimum, row));
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_mat_coeff(minimum, x) == Approx(1.));

    LinExpr<Ctr> column;
    column.set(unknown_ctr, 2.);
    CHECK_THROWS(model.set_var_column(x, column));
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_mat_coeff(minimum, x) == Approx(1.));

    CHECK_THROWS(model.set_mat_coeff(unknown_ctr, x, 2.));
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_mat_coeff(minimum, x) == Approx(1.));

    CHECK_THROWS(model.set_obj_expr(unknown_var * unknown_var));
    CHECK(model.get_status() == Optimal);

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Approx(4.));
}

TEST_CASE("LambdaOptimizer rejects unsupported object edits before mutation", "[basic][model-lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(1., 1., Continuous, 1.);
    model.use(LambdaOptimizer([x](LambdaContext& context) {
        context.set_status(Optimal);
        context.set_best_obj(1.);
        context.set_best_bound(1.);
        context.set_var_primal(x, 1.);
    }));
    model.optimize();
    REQUIRE(model.get_status() == Optimal);

    const Var extra(env, 0., 1., Continuous, 0.);
    CHECK_THROWS(model.add(extra));
    CHECK_FALSE(model.has(extra));
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Approx(1.));
}

TEST_CASE("Max-min relaxation accepts bound edits before its first solve", "[basic][model-lifecycle]") {
    Env env;
    Model uncertainty_set(env);
    Robust::Description robust_description(uncertainty_set);
    Bilevel::Description bilevel_description(env);
    Model model(env);
    const auto x = model.add_var(0., 2., Integer, 1.);
    const auto y = model.add_var(0., 2., Integer, 0.);

    auto node_optimizer = Robust::CriticalValueColumnAndConstraintGeneration();
    node_optimizer.with_master_optimizer(GLPK());
    node_optimizer.with_deterministic_optimizer(GLPK());
    model.use(Robust::MaxMinRelaxation(robust_description, bilevel_description).with_node_optimizer(node_optimizer));

    model.set_var_lb(x, 1.);
    model.set_var_ub(x, 1.);
    CHECK(model.get_var_lb(x) == Approx(1.));
    CHECK(model.get_var_ub(x) == Approx(1.));
    CHECK(model.get_status() == Loaded);

    CHECK_THROWS(model.set_var_obj(x, 2.));
    CHECK(model.get_var_obj(x) == Approx(1.));

    const auto sos = SOSCtr::SOS1(env, { x, y }, { 1., 2. });
    CHECK_THROWS(model.add(sos));
    CHECK_FALSE(model.has(sos));
}

TEST_CASE("CVCCG rejects quadratic edits before mutation", "[basic][model-lifecycle]") {
    Env env;
    Model uncertainty_set(env);
    Robust::Description description(uncertainty_set);
    Model model(env);
    model.add_var(0., 1., Continuous, 0.);

    model.use(Robust::CriticalValueColumnAndConstraintGeneration(description)
                      .with_master_optimizer(GLPK())
                      .with_deterministic_optimizer(GLPK()));

    const auto quadratic = QCtr(env, LessOrEqual);
    CHECK_THROWS(model.add(quadratic));
    CHECK_FALSE(model.has(quadratic));
    CHECK(model.get_status() == Loaded);
}

TEST_CASE("CVCCG rejects an initial quadratic row", "[basic][model-lifecycle]") {
    for (const bool in_uncertainty_set : { false, true }) {
        Env env;
        Model uncertainty_set(env);
        Model model(env);
        const auto x = model.add_var(0., 1., Continuous, 0.);
        if (in_uncertainty_set) {
            const auto u = uncertainty_set.add_var(0., 1., Continuous, 0.);
            uncertainty_set.add_qctr(u * u - 1., LessOrEqual);
        } else {
            model.add_qctr(x * x - 1., LessOrEqual);
        }
        Robust::Description description(uncertainty_set);

        model.use(Robust::CriticalValueColumnAndConstraintGeneration(description)
                          .with_master_optimizer(GLPK())
                          .with_deterministic_optimizer(GLPK()));
        CHECK_THROWS(model.optimize());
    }
}

#ifdef IDOL_USE_MIBS
TEST_CASE("MibS rejects quadratic rows before and after attachment", "[basic][model-lifecycle]") {
    Env env;
    Bilevel::Description description(env);
    Model model(env);
    model.add_var(0., 1., Continuous, 0.);
    const auto row = QCtr(env, LessOrEqual);

    model.use(Bilevel::MibS(description));
    CHECK_THROWS(model.add(row));
    CHECK_FALSE(model.has(row));

    Model initial(env);
    const auto y = initial.add_var(0., 1., Continuous, 0.);
    initial.add_qctr(y * y - 1., LessOrEqual);
    CHECK_THROWS(initial.use(Bilevel::MibS(description)));
}
#endif

TEST_CASE("Copying an object's annotation into a new annotation survives storage growth", "[basic][annotations]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, 0., "x");
    const auto c = model.add_ctr(x <= 1., "c");

    const Annotation<unsigned int> source_level(env, "source_level", MasterId);
    const Annotation<std::string> source_label(env, "source_label");
    const std::string label(64, 'L'); // beyond any small-string buffer
    x.set(source_level, MasterId);
    x.set(source_label, label);
    c.set(source_level, 3u);

    // Each new annotation gets a higher index, so the copies below reallocate
    // the object's annotation storage while reading from it.
    std::vector<Annotation<unsigned int>> level_copies;
    std::vector<Annotation<std::string>> label_copies;
    for (unsigned int i = 0; i < 8; ++i) {
        level_copies.emplace_back(env, "level_copy_" + std::to_string(i), MasterId);
        label_copies.emplace_back(env, "label_copy_" + std::to_string(i));
        x.set(level_copies.back(), x.get(source_level));
        c.set(level_copies.back(), c.get(source_level));
        x.set(label_copies.back(), x.get(source_label));
    }

    for (unsigned int i = 0; i < 8; ++i) {
        CHECK(x.get(level_copies[i]) == MasterId);
        CHECK(c.get(level_copies[i]) == 3u);
        CHECK(x.get(label_copies[i]) == label);
    }
}
