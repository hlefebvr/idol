//
// Created by henri on 16.12.26.
//
// Bilevel::PessimisticAsOptimistic on a problem whose follower is indifferent between responses that the leader values
// differently, so that the pessimistic and the optimistic problems have different solutions.
//
// min_x  -x + 2 y1 - y2   s.t.  x in [0, 1],
//        (y1, y2) in argmin { -y1 - y2 : y1 + y2 <= 1 + x, y1, y2 in [0, 1] }.
// The follower's optimal responses are y1 + y2 = 1 + x with y1 >= x; the leader's objective is 3 y1 - 1 - 2x on them.
// - Optimistic: y1 = x, value x - 1, minimal at x = 0: -1, with (y1, y2) = (0, 1).
// - Pessimistic: y1 = 1, value 2 - 2x, minimal at x = 1: 0, with (y1, y2) = (1, 1), the only response at x = 1.
//
#include <catch2/catch_all.hpp>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"

using namespace idol;
using Catch::Approx;

namespace {

    struct IndifferentFollower {
        Env env;
        Model model { env };
        Bilevel::Description description { env };
        Var x = model.add_var(0., 1., Continuous, -1., "x");
        Var y1 = model.add_var(0., 1., Continuous, 2., "y1");
        Var y2 = model.add_var(0., 1., Continuous, -1., "y2");

        IndifferentFollower() {
            const auto row = model.add_ctr(y1 + y2 <= 1. + x, "row");
            description.make_lower_level(y1);
            description.make_lower_level(y2);
            description.make_lower_level(row);
            description.set_lower_level_obj(-y1 - y2);
        }
    };

    Bilevel::KKT optimistic() {
        return Bilevel::KKT().with_single_level_optimizer(SCIP()).with_sos1_constraints(true);
    }

}

TEST_CASE("The optimistic solution of the problem with an indifferent follower", "[pessimistic]") {
    IndifferentFollower problem;

    problem.model.use(Bilevel::KKT(problem.description).with_single_level_optimizer(SCIP()).with_sos1_constraints(true));
    problem.model.optimize();

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(-1.));
    CHECK(problem.model.get_var_primal(problem.x) == Approx(0.).margin(1e-6));
    CHECK(problem.model.get_var_primal(problem.y1) == Approx(0.).margin(1e-6));
    CHECK(problem.model.get_var_primal(problem.y2) == Approx(1.));
}

TEST_CASE("The pessimistic solution differs from the optimistic one when the follower is indifferent", "[pessimistic]") {
    IndifferentFollower problem;

    problem.model.use(Bilevel::PessimisticAsOptimistic(problem.description).with_follower_optimizer(SCIP()) + optimistic());
    problem.model.optimize();

    REQUIRE(problem.model.get_status() == Optimal);
    CHECK(problem.model.get_best_obj() == Approx(0.).margin(1e-6));
    CHECK(problem.model.get_var_primal(problem.x) == Approx(1.));
    CHECK(problem.model.get_var_primal(problem.y1) == Approx(1.));
    CHECK(problem.model.get_var_primal(problem.y2) == Approx(1.));

    SECTION("a new solve after an edit of the leader's bound") {
        // With x <= 0.5, the pessimistic value 2 - 2x is minimal at x = 0.5: 1.
        problem.model.set_var_ub(problem.x, .5);
        problem.model.optimize();
        REQUIRE(problem.model.get_status() == Optimal);
        CHECK(problem.model.get_best_obj() == Approx(1.));
        CHECK(problem.model.get_var_primal(problem.x) == Approx(.5));
    }
}

TEST_CASE("The pessimistic reformulation rejects coupling constraints", "[pessimistic]") {
    IndifferentFollower problem;
    problem.model.add_ctr(problem.x + problem.y1 <= 1.5, "coupling");

    problem.model.use(Bilevel::PessimisticAsOptimistic(problem.description) + optimistic());
    CHECK_THROWS_AS(problem.model.optimize(), Exception);
}
