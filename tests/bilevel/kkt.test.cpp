#include <catch2/catch_all.hpp>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

using namespace idol;
using Catch::Approx;

// min_x  1.5 x - y  s.t.  x in [0, 1],  y in argmin { y : y + x >= b, 0 <= y <= u }: y = max(0, b - x) if b - x <= u.
// The optimum is 1.5 x - (b - x) at x = 0, i.e., -b, as long as b <= u.
TEST_CASE("KKT reformulation follows edits of the follower data between solves", "[kkt-edits]") {
    {
        Env env;
        Model model(env);
        Bilevel::Description description(env);
        const auto x = model.add_var(0., 1., Continuous, 1.5, "x");
        const auto y = model.add_var(0., 10., Continuous, -1., "y");
        const auto row = model.add_ctr(y + x >= 2., "row");
        description.make_lower_level(y);
        description.make_lower_level(row);
        description.set_lower_level_obj(AffExpr<Var>(y));

        model.use(Bilevel::KKT(description).with_single_level_optimizer(Gurobi()).with_sos1_constraints(true));

        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(-2.));

        // A follower right-hand side: the complementarity constraints must follow.
        model.set_ctr_rhs(row, 3.);
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Approx(-3.));
        CHECK(model.get_var_primal(y) == Approx(3.));

        // A follower bound: with y <= 2.5, x must make up for the rest, y = 3 - x with x = 0.5.
        model.set_var_ub(y, 2.5);
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_var_primal(x) == Approx(.5));
        CHECK(model.get_var_primal(y) == Approx(2.5));
        CHECK(model.get_best_obj() == Approx(1.5 * .5 - 2.5));

        // A coefficient edit followed by a right-hand side edit, before the next solve (as in a separation problem
        // whose first-stage coefficients and right-hand sides both depend on the master solution). The follower
        // becomes y + 2x >= 3.5 with y <= 2.5: the optimum is 3.5 x - 3.5 at x = 0.5.
        model.set_mat_coeff(row, x, 2.);
        model.set_ctr_rhs(row, 3.5);
        model.optimize();
        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_var_primal(x) == Approx(.5));
        CHECK(model.get_best_obj() == Approx(-1.75));
    }
}
