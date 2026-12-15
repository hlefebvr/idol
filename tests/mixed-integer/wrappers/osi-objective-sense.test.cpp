#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Osi/OsiIdolSolverInterface.h"

using namespace idol;
using Catch::Approx;

namespace {

    // max x + y  s.t.  x + 2 y <= 4,  0 <= x, y <= 3. The optimum is 3.5 at (3, 0.5); the dual of the row is 0.5, and
    // the reduced costs are 0.5 for x (at its upper bound) and 0 for y (basic).
    void load(OsiIdolSolverInterface& t_osi) {
        // Column-ordered matrix: one row, two columns.
        const int start[] = { 0, 1 };
        const int length[] = { 1, 1 };
        const int index[] = { 0, 0 };
        const double value[] = { 1., 2. };
        const CoinPackedMatrix matrix(true, 1, 2, 2, value, index, start, length);
        const double col_lb[] = { 0., 0. };
        const double col_ub[] = { 3., 3. };
        const double obj[] = { 1., 1. };
        const double row_lb[] = { -Inf };
        const double row_ub[] = { 4. };
        t_osi.loadProblem(matrix, col_lb, col_ub, obj, row_lb, row_ub);
    }

}

TEST_CASE("OSI reports the objective sense", "[basic][osi][objective-sense]") {
    Env env;
    Model model(env);
    OsiIdolSolverInterface osi(model);

    CHECK(osi.getObjSense() == 1.);
    osi.setObjSense(-1.);
    CHECK(osi.getObjSense() == -1.);
    osi.setObjSense(1.);
    CHECK(osi.getObjSense() == 1.);
}

TEST_CASE("OSI solves a maximization problem with OSI's conventions", "[osi][objective-sense]") {
    Env env;
    OsiIdolSolverInterface osi(env, GLPK());
    load(osi);
    osi.setObjSense(-1.);
    osi.initialSolve();

    REQUIRE(osi.isProvenOptimal());
    CHECK(osi.getObjValue() == Approx(3.5));
    CHECK(osi.getColSolution()[0] == Approx(3.));
    CHECK(osi.getColSolution()[1] == Approx(.5));

    // The coefficients, the duals and the reduced costs are those of the maximization problem.
    CHECK(osi.getObjCoefficients()[0] == Approx(1.));
    CHECK(osi.getObjCoefficients()[1] == Approx(1.));
    CHECK(osi.getRowPrice()[0] == Approx(.5));
    CHECK(osi.getReducedCost()[0] == Approx(.5));
    CHECK(osi.getReducedCost()[1] == Approx(0.).margin(1e-9));

    // Changing a coefficient keeps the sense: max x + 3 y, at (0, 2).
    osi.setObjCoeff(1, 3.);
    osi.resolve();
    REQUIRE(osi.isProvenOptimal());
    CHECK(osi.getObjCoefficients()[1] == Approx(3.));
    CHECK(osi.getObjValue() == Approx(6.));

    // Back to minimization: min x + 3 y, at (0, 0).
    osi.setObjSense(1.);
    osi.resolve();
    REQUIRE(osi.isProvenOptimal());
    CHECK(osi.getObjValue() == Approx(0.).margin(1e-9));
}

TEST_CASE("OSI applies the sense set before loading a problem", "[osi][objective-sense]") {
    Env env;
    OsiIdolSolverInterface osi(env, GLPK());
    osi.setObjSense(-1.);
    load(osi);
    osi.initialSolve();

    REQUIRE(osi.isProvenOptimal());
    CHECK(osi.getObjValue() == Approx(3.5));
    CHECK(osi.getObjCoefficients()[0] == Approx(1.));
}
