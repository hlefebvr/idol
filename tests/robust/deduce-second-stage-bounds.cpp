#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/modeling/deduce_second_stage_bounds.h"

using namespace idol;
using Catch::Approx;

namespace {
    const Robust::SecondStageBound& bound_of(const std::vector<Robust::SecondStageBound>& t_bounds, const Var& t_var) {
        const auto it = std::find_if(t_bounds.begin(), t_bounds.end(), [&](const auto& t_bound) { return t_bound.var.id() == t_var.id(); });
        REQUIRE(it != t_bounds.end());
        return *it;
    }
}

TEST_CASE("Second-stage bounds are deduced over the first-stage bounds and the uncertainty box", "[robust][presolve]") {

    // min x + max_u min { 2 y + w + v + t : y >= 3 + 2 u1, w >= (2 + u2) x, (1 + u1) v >= 1, t >= 2 },
    // with x in {0, 1}, u in [0, 1]^2 and the uncertain cost (1 - 3 u1) of t.
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto y = model.add_var(0., Inf, Continuous, 2., "y");
    const auto w = model.add_var(0., Inf, Continuous, 1., "w");
    const auto v = model.add_var(0., Inf, Continuous, 1., "v");
    const auto t = model.add_var(0., Inf, Continuous, 1., "t");
    const auto demand = model.add_ctr(y >= 3., "demand");
    const auto linking = model.add_ctr(w - 2 * x >= 0., "linking");
    const auto uncertain_coefficient = model.add_ctr(v >= 1., "uncertain_coefficient");
    const auto uncertain_cost = model.add_ctr(t >= 2., "uncertain_cost");
    const auto u1 = uncertainty.add_var(0., 1., Continuous, 0., "u1");
    const auto u2 = uncertainty.add_var(0., 1., Continuous, 0., "u2");
    uncertainty.add_ctr(u1 + u2 <= 1.);

    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(demand, 2 * u1);
    robust.set_uncertain_mat_coeff(linking, x, -1. * u2);
    robust.set_uncertain_mat_coeff(uncertain_coefficient, v, 1. * u1);
    robust.set_uncertain_obj(t, -3. * u1);

    Bilevel::Description stages(env);
    for (const auto& var : { y, w, v, t }) { stages.make_lower_level(var); }
    for (const auto& ctr : { demand, linking, uncertain_coefficient, uncertain_cost }) { stages.make_lower_level(ctr); }

    const auto bounds = Robust::deduce_second_stage_bounds(model, robust, stages);

    CHECK(bounds.size() == 4);
    SECTION("uncertain right-hand side") {
        CHECK(bound_of(bounds, y).lb == Approx(3.)); // every feasible recourse
        CHECK(bound_of(bounds, y).ub == Approx(5.));
    }
    SECTION("uncertain coefficient of a first-stage variable") {
        CHECK(bound_of(bounds, w).ub == Approx(3.));
    }
    SECTION("uncertain coefficient of the variable") {
        CHECK(is_pos_inf(bound_of(bounds, v).ub));
    }
    SECTION("uncertain cost that may be negative") {
        CHECK(is_pos_inf(bound_of(bounds, t).ub));
    }
    SECTION("the model is unchanged") {
        CHECK(is_pos_inf(model.get_var_ub(y)));
        CHECK(model.get_var_ub(x) == Approx(1.));
        CHECK(model.get_ctr_row(linking).get(x) == Approx(-2.));
    }
}

TEST_CASE("Second-stage bounds are not deduced with quadratic structures", "[robust][presolve]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto y = model.add_var(0., Inf, Continuous, 0., "y");
    model.add_ctr(y >= 3.);
    model.set_obj_expr(y * y);
    Robust::Description robust(uncertainty);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    const auto bounds = Robust::deduce_second_stage_bounds(model, robust, stages);
    REQUIRE(bounds.size() == 1);
    CHECK(is_pos_inf(bounds.front().ub));
}

TEST_CASE("Second-stage bounds combine feasibility and optimality", "[robust][presolve]") {

    // As a capacitated facility location: min 10 x + max_u min { z : y + z >= 2, y <= 4 (1 - u) x }, with a free
    // flow y (no cost, bounded by the capacity of every feasible recourse) and an unmet demand z (bounded by the
    // demand for some optimal recourse).
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 10., "x");
    const auto y = model.add_var(0., Inf, Continuous, 0., "y");
    const auto z = model.add_var(0., Inf, Continuous, 1., "z");
    const auto demand = model.add_ctr(y + z >= 2., "demand");
    const auto capacity = model.add_ctr(y - 4 * x <= 0., "capacity");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");

    Robust::Description robust(uncertainty);
    robust.set_uncertain_mat_coeff(capacity, x, 4. * u);

    Bilevel::Description stages(env);
    for (const auto& var : { y, z }) { stages.make_lower_level(var); }
    for (const auto& ctr : { demand, capacity }) { stages.make_lower_level(ctr); }

    const auto bounds = Robust::deduce_second_stage_bounds(model, robust, stages);

    CHECK(bound_of(bounds, y).ub == Approx(4.));
    CHECK(bound_of(bounds, z).ub == Approx(2.));

    SECTION("with a closed facility, the flow is zero") {
        PrimalPoint first_stage;
        first_stage.set(x, 0.);
        const auto fixed = Robust::deduce_second_stage_bounds(model, robust, stages, &first_stage);
        CHECK(bound_of(fixed, y).ub == Approx(0.));
        CHECK(bound_of(fixed, z).lb == Approx(2.)); // every feasible recourse
        CHECK(model.get_var_ub(x) == Approx(1.));
    }
}
