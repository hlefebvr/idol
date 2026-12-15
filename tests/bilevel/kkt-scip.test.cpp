#include <catch2/catch_all.hpp>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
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
