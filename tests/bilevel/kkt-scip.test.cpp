#include <catch2/catch_all.hpp>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"

using namespace idol;
using Catch::Approx;

// min_x  1.5 x - y  s.t.  x in [0, 1],  y in argmin { y : y + x >= 2, 0 <= y <= 10 }: y = 2 - x, optimum -2 at x = 0.
TEST_CASE("KKT reformulation with SOS1 complementarity solved by SCIP", "[kkt-scip]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto x = model.add_var(0., 1., Continuous, 1.5, "x");
    const auto y = model.add_var(0., 10., Continuous, -1., "y");
    const auto row = model.add_ctr(y + x >= 2., "row");
    description.make_lower_level(y);
    description.make_lower_level(row);
    description.set_lower_level_obj(AffExpr<Var>(y));

    model.use(Bilevel::KKT(description).with_single_level_optimizer(SCIP()).with_sos1_constraints(true));
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(-2.));
    CHECK(model.get_var_primal(x) == Approx(0.).margin(1e-6));
    CHECK(model.get_var_primal(y) == Approx(2.));
}

// min_x  -x + 2 y  s.t.  x in [0, 2],  y in argmin { y : y >= x - 1, y >= 0, y <= 5 }: the follower's response
// y = max(0, x - 1) is unique, so the pessimistic and optimistic optima coincide: -1 at (x, y) = (1, 0).
TEST_CASE("Pessimistic bilevel problem with the follower's values from a follower optimizer", "[kkt-scip]") {
    Env env;
    Model model(env);
    Bilevel::Description description(env);
    const auto x = model.add_var(0., 2., Continuous, -1., "x");
    const auto y = model.add_var(0., 5., Continuous, 2., "y");
    const auto row = model.add_ctr(y - x >= -1., "row");
    description.make_lower_level(y);
    description.make_lower_level(row);
    description.set_lower_level_obj(AffExpr<Var>(y));

    const auto optimistic = Bilevel::KKT().with_single_level_optimizer(SCIP()).with_sos1_constraints(true);

    SECTION("with a follower optimizer, the follower's values are available") {
        model.use(Bilevel::PessimisticAsOptimistic(description).with_follower_optimizer(SCIP()) + optimistic);
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(-1.));
        CHECK(model.get_var_primal(x) == Approx(1.));
        CHECK(model.get_var_primal(y) == Approx(0.).margin(1e-6));
    }

    SECTION("without a follower optimizer, the leader's values only are available") {
        model.use(Bilevel::PessimisticAsOptimistic(description) + optimistic);
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(-1.));
        CHECK(model.get_var_primal(x) == Approx(1.));
        CHECK_THROWS(model.get_var_primal(y));
    }
}
