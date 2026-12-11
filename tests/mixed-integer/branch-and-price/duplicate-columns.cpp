#include <catch2/catch_all.hpp>
#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/Formulation.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"

using namespace idol;
using namespace Catch::literals;

namespace {
Model make_one_block_model(Env& t_env, Annotation<unsigned int>& t_decomposition, const Var& t_var) {
    Model result(t_env);
    t_var.set(t_decomposition, 0);
    result.add(t_var);
    return result;
}

PrimalPoint ray_with(const Var& t_var, double t_value) {
    PrimalPoint result;
    result.set_status(Unbounded);
    result.set(t_var, t_value);
    return result;
}
}

TEST_CASE("Exact point identity uses all subproblem coordinates", "[pool][duplicate]") {
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Var x(env, 0., Inf, Continuous, 1., "x");
    Var y(env, 0., Inf, Continuous, 0., "y");
    x.set(decomposition, 0);
    y.set(decomposition, 0);
    Model model(env);
    model.add(x);
    model.add(y);
    model.use(GLPK());

    DantzigWolfe::Formulation formulation(model, decomposition);
    formulation.add_aggregation_constraint(0, 1., 1.);

    PrimalPoint point;
    point.set(x, 1.);
    point.set(y, 1.);
    formulation.generate_column(0, point);
    const Var first_alpha = formulation.present_generators(0).begin()->first;

    PrimalPoint same_point;
    same_point.set_status(Feasible);
    same_point.set_objective_value(-100.);
    same_point.set(y, 1.);
    same_point.set(x, 1.);
    formulation.generate_column(0, same_point);
    CHECK(formulation.column_pool(0).size() == 1);
    CHECK(formulation.present_generators(0).size() == 1);

    PrimalPoint different_point = point;
    different_point.set(y, 1.00001);
    formulation.generate_column(0, different_point);
    CHECK(formulation.column_pool(0).size() == 2);
    CHECK(formulation.present_generators(0).size() == 2);
    auto second = formulation.present_generators(0).begin();
    ++second;
    const Var second_alpha = second->first;
    CHECK(formulation.master().get_var_obj(first_alpha) == formulation.master().get_var_obj(second_alpha));
    for (const auto& ctr : formulation.master().ctrs()) {
        CHECK(formulation.master().get_mat_coeff(ctr, first_alpha) ==
              formulation.master().get_mat_coeff(ctr, second_alpha));
    }

    formulation.remove_column_if(0, [&](const Var& alpha, const PrimalPoint&) { return alpha.id() == first_alpha.id(); });
    REQUIRE_FALSE(formulation.master().has(first_alpha));
    formulation.update_var_lb(y, 2., false, false);
    formulation.generate_column(0, same_point);
    CHECK(formulation.column_pool(0).size() == 2);
    CHECK(formulation.master().has(first_alpha));
    bool found_soft_bound = false;
    for (const auto& ctr : formulation.master().ctrs()) {
        if (formulation.master().get_ctr_rhs(ctr) == 2.) {
            found_soft_bound = true;
            CHECK(formulation.master().get_mat_coeff(ctr, first_alpha) == 1._a);
        }
    }
    CHECK(found_soft_bound);

    formulation.clean_up(0, 0., PrimalPoint(), false);
    CHECK(formulation.column_pool(0).size() == 0);
    formulation.generate_column(0, point);
    CHECK(formulation.column_pool(0).size() == 1);
    CHECK(formulation.present_generators(0).begin()->first.id() != first_alpha.id());
}

TEST_CASE("Generator identities are separate for each block", "[pool][duplicate]") {
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Var x(env, 0., 1., Continuous, 0., "x");
    Var y(env, 0., 1., Continuous, 0., "y");
    x.set(decomposition, 0);
    y.set(decomposition, 1);
    Model model(env);
    model.add(x);
    model.add(y);
    DantzigWolfe::Formulation formulation(model, decomposition);

    formulation.generate_column(0, PrimalPoint());
    formulation.generate_column(1, PrimalPoint());
    CHECK(formulation.column_pool(0).size() == 1);
    CHECK(formulation.column_pool(1).size() == 1);
}

TEST_CASE("Point copies remain available to a binary integer master when multiplicity exceeds one", "[pool][duplicate]") {
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Var x(env, 0., 1., Integer, 0., "x");
    Model model = make_one_block_model(env, decomposition, x);
    DantzigWolfe::Formulation formulation(model, decomposition);
    formulation.add_aggregation_constraint(0, 2., 2.);

    PrimalPoint point;
    point.set(x, 1.);
    formulation.generate_column(0, point);
    formulation.generate_column(0, point);
    CHECK(formulation.column_pool(0).size() == 2);
    CHECK(formulation.present_generators(0).size() == 2);
}

TEST_CASE("Point and ray identities remain distinct and rays reuse stored variables", "[pool][duplicate][ray]") {
    Env env;
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    Var x(env, 0., Inf, Continuous, 1., "x");
    Model model = make_one_block_model(env, decomposition, x);
    model.use(GLPK());

    DantzigWolfe::Formulation formulation(model, decomposition);
    PrimalPoint point;
    point.set(x, 1.);
    formulation.generate_column(0, point);

    const auto ray = ray_with(x, 1.);
    formulation.generate_ray(0, ray);
    REQUIRE(formulation.column_pool(0).size() == 2);
    auto ray_entry = formulation.present_generators(0).begin();
    ++ray_entry;
    const Var ray_alpha = ray_entry->first;
    formulation.generate_ray(0, ray);
    CHECK(formulation.column_pool(0).size() == 2);

    formulation.remove_column_if(0, [&](const Var& alpha, const PrimalPoint&) { return alpha.id() == ray_alpha.id(); });
    formulation.generate_ray(0, ray);
    CHECK(formulation.column_pool(0).size() == 2);
    CHECK(formulation.master().has(ray_alpha));

    formulation.generate_ray(0, ray_with(x, 2.));
    CHECK(formulation.column_pool(0).size() == 3);
}
