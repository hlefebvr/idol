//
// Created by henri on 04.04.25.
//

#include <catch2/catch_all.hpp>
#include <optional>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"

using namespace Catch::literals;
using namespace idol;

namespace {

    /**
     * Optimistic bilevel optimum, by enumeration of the leader decisions, which must be integer with finite bounds; the
     * single-level problems are solved with SCIP, independently of the feasibility checker of MibS.
     * For each decision, the follower problem gives its optimal value phi; the leader then picks, among the follower's
     * optimal responses, the best one that satisfies the leader's constraints. Decisions without a follower response,
     * or without an admissible one, are excluded. Returns no value if the bilevel problem is infeasible.
     */
    std::optional<double> brute_force(const Model& t_model, const Bilevel::Description& t_description) {

        std::vector<Var> leader;
        for (const auto& var : t_model.vars()) {
            if (t_description.is_upper(var)) {
                REQUIRE(t_model.get_var_type(var) != Continuous);
                REQUIRE(t_model.get_var_ub(var) - t_model.get_var_lb(var) <= 20.);
                leader.emplace_back(var);
            }
        }

        std::optional<double> best;
        std::vector<double> values(leader.size());
        for (unsigned int j = 0 ; j < leader.size() ; ++j) {
            values[j] = t_model.get_var_lb(leader[j]);
        }

        while (true) {

            // The follower problem for this decision: follower constraints and objective only.
            Model follower = t_model.copy();
            for (unsigned int j = 0 ; j < leader.size() ; ++j) {
                follower.set_var_lb(leader[j], values[j]);
                follower.set_var_ub(leader[j], values[j]);
            }
            std::vector<Ctr> leader_ctrs;
            for (const auto& ctr : follower.ctrs()) {
                if (t_description.is_upper(ctr)) {
                    leader_ctrs.emplace_back(ctr);
                }
            }
            for (const auto& ctr : leader_ctrs) {
                follower.remove(ctr);
            }
            follower.set_obj_expr(t_description.lower_level_obj());
            follower.use(idol::SCIP());
            follower.optimize();

            if (follower.get_status() == Optimal) {

                // The optimistic response: best leader objective among the follower's optimal responses.
                const double phi = follower.get_best_obj();
                Model optimistic = t_model.copy();
                for (unsigned int j = 0 ; j < leader.size() ; ++j) {
                    optimistic.set_var_lb(leader[j], values[j]);
                    optimistic.set_var_ub(leader[j], values[j]);
                }
                const auto& follower_objective = t_description.lower_level_obj().affine();
                optimistic.add_ctr(LinExpr<Var>(follower_objective.linear()) <= phi - follower_objective.constant() + 1e-6);
                optimistic.use(idol::SCIP());
                optimistic.optimize();

                if (optimistic.get_status() == Optimal && (!best || optimistic.get_best_obj() < *best)) {
                    best = optimistic.get_best_obj();
                }

            } else {
                REQUIRE(follower.get_status() == Infeasible);
            }

            // Next leader decision
            unsigned int j = 0;
            while (j < leader.size() && values[j] >= t_model.get_var_ub(leader[j]) - .5) {
                values[j] = t_model.get_var_lb(leader[j]);
                ++j;
            }
            if (j == leader.size()) {
                break;
            }
            values[j] += 1.;
        }

        return best;
    }

    // MibS (the idol fork), with an external MILP solver as the feasibility checker of the follower.
    Bilevel::MibS mibs(const Bilevel::Description& t_description) {
        return Bilevel::MibS(t_description).with_feasibility_checker(GLPK());
    }

    // Solves with MibS and compares the status and the optimal value with the enumeration.
    void check_against_enumeration(Model& t_model, const Bilevel::Description& t_description) {

        const auto expected = brute_force(t_model, t_description);

        t_model.optimize();

        if (expected) {
            REQUIRE(t_model.get_status() == Optimal);
            CHECK(t_model.get_best_obj() == Catch::Approx(*expected).margin(1e-6));
        } else {
            CHECK(t_model.get_status() == Infeasible);
        }
    }

}

/*
 * The instance of Moore and Bard (1990), "The Mixed Integer Linear Bilevel Programming Problem":
 *
 *   min -x - 10 y
 *   s.t. x in {0, ..., 10},
 *        y in argmin { y : -25 x + 20 y <= 30, x + 2 y <= 10, 2 x - y <= 15, 2 x + 10 y >= 15, y in {0, ..., 10} }.
 *
 * Its optimum is -22, at (x, y) = (2, 2). The bounds of 10 are implied by x + 2 y <= 10.
 */
struct MooreBard {
    Env env;
    Model model;
    Bilevel::Description description;
    Var x, y;
    Ctr c1, c2, c3, c4;

    explicit MooreBard(VarType t_follower_type = Integer)
        : model(env),
          description(env),
          x(model.add_var(0., 10., Integer, -1., "x")),
          y(model.add_var(0., 10., t_follower_type, -10., "y")),
          c1(model.add_ctr(-25 * x + 20 * y <= 30, "c1")),
          c2(model.add_ctr(x + 2 * y <= 10, "c2")),
          c3(model.add_ctr(2 * x - y <= 15, "c3")),
          c4(model.add_ctr(2 * x + 10 * y >= 15, "c4")) {
        description.make_lower_level(y);
        description.make_lower_level(c1);
        description.make_lower_level(c2);
        description.make_lower_level(c3);
        description.make_lower_level(c4);
        description.set_lower_level_obj(AffExpr<Var>(y));
        model.use(mibs(description));
    }
};

TEST_CASE("Can solve a feasible bilevel problem", "[solving-bilevel]") {

    SECTION("Can solve a bilevel problem with continuous lower level") {
        MooreBard instance(Continuous);
        check_against_enumeration(instance.model, instance.description);
    }

    SECTION("Can solve a bilevel problem with mixed-integer lower level") {
        MooreBard instance;
        // A continuous follower variable sharing c2 with y, which the follower wants as large as possible.
        const auto z = instance.model.add_var(0., 5., Continuous, 1., "z");
        instance.description.make_lower_level(z);
        instance.model.set_mat_coeff(instance.c2, z, 2.);
        instance.description.set_lower_level_obj(instance.y - .1 * z);
        check_against_enumeration(instance.model, instance.description);
    }

    SECTION("Can solve a bilevel problem with no lower level problem") {
        // A leader-only problem: min -x - 2 w s.t. x + w <= 3, x, w in {0, ..., 3}; the optimum is -6.
        Env env;
        Model model(env);
        Bilevel::Description description(env);
        const auto x = model.add_var(0., 3., Integer, -1., "x");
        const auto w = model.add_var(0., 3., Integer, -2., "w");
        model.add_ctr(x + w <= 3);
        model.use(mibs(description));
        check_against_enumeration(model, description);
        CHECK(model.get_best_obj() == -6_a);
    }

    SECTION("Throws an exception if some linking variables are continuous") {
        MooreBard instance;
        instance.model.set_var_type(instance.x, Continuous);
        CHECK_THROWS(instance.model.optimize());
    }

}

TEST_CASE("Can update a problem and re-optimize", "[solving-bilevel]") {

    MooreBard instance;
    auto& model = instance.model;
    auto& description = instance.description;
    const auto& x = instance.x;
    const auto& y = instance.y;

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    REQUIRE(model.get_best_obj() == -22_a);
    CHECK(model.get_var_primal(x) == 2_a);
    CHECK(model.get_var_primal(y) == 2_a);

    SECTION("Can update the objective function of the upper level and re-optimize") {
        model.set_obj_expr(-3 * x - 10 * y);
        check_against_enumeration(model, description);
    }

    SECTION("Can update the objective function of the lower level and re-optimize") {
        description.set_lower_level_obj(-1. * y);
        check_against_enumeration(model, description);
    }

    SECTION("Can update the right-hand side of the upper level and re-optimize") {
        const auto leader_ctr = model.add_ctr(x <= 8);
        check_against_enumeration(model, description);
        model.set_ctr_rhs(leader_ctr, 1);
        check_against_enumeration(model, description);
    }

    SECTION("Can update the right-hand side of the lower level and re-optimize") {
        model.set_ctr_rhs(instance.c2, 14);
        check_against_enumeration(model, description);
    }

    SECTION("Can update the left-hand side of the upper level and re-optimize") {
        const auto leader_ctr = model.add_ctr(x + y <= 8);
        check_against_enumeration(model, description);
        model.set_mat_coeff(leader_ctr, x, 3.);
        check_against_enumeration(model, description);
    }

    SECTION("Can update the left-hand side of the lower level and re-optimize") {
        model.set_mat_coeff(instance.c2, x, 2.);
        check_against_enumeration(model, description);
    }

    SECTION("Can add a cut to the upper level and re-optimize") {
        model.add_ctr(y <= 1);
        check_against_enumeration(model, description);
    }

    SECTION("Can add a cut to the lower level and re-optimize") {
        const auto cut = model.add_ctr(y >= 3);
        description.make_lower_level(cut);
        check_against_enumeration(model, description);
    }

    SECTION("Can add a column to the upper level and re-optimize") {
        model.add_var(0., 2., Integer, -4., LinExpr<Ctr>(instance.c2), "w");
        check_against_enumeration(model, description);
    }

    SECTION("Can add a column to the lower level and re-optimize") {
        const auto z = model.add_var(0., 3., Integer, -5., LinExpr<Ctr>(instance.c2), "z");
        description.make_lower_level(z);
        description.set_lower_level_obj(y - z);
        check_against_enumeration(model, description);
    }

    SECTION("Can change the bounds of the upper level and re-optimize") {
        model.set_var_lb(x, 3);
        check_against_enumeration(model, description);
        model.set_var_ub(x, 5);
        check_against_enumeration(model, description);
    }

    SECTION("Can change the bounds of the lower level and re-optimize") {
        model.set_var_lb(y, 3);
        check_against_enumeration(model, description);
    }

    SECTION("Can remove a constraint from the upper level and re-optimize") {
        const auto leader_ctr = model.add_ctr(x <= 1);
        check_against_enumeration(model, description);
        model.remove(leader_ctr);
        check_against_enumeration(model, description);
        CHECK(model.get_best_obj() == -22_a);
    }

    SECTION("Can remove a constraint from the lower level and re-optimize") {
        model.remove(instance.c4);
        check_against_enumeration(model, description);
    }

    SECTION("Can remove a variable from the upper level and re-optimize") {
        const auto w = model.add_var(0., 2., Integer, -4., LinExpr<Ctr>(instance.c2), "w");
        check_against_enumeration(model, description);
        model.remove(w);
        check_against_enumeration(model, description);
        CHECK(model.get_best_obj() == -22_a);
    }

    SECTION("Can remove a variable from the lower level and re-optimize") {
        const auto z = model.add_var(0., 3., Integer, -5., LinExpr<Ctr>(instance.c2), "z");
        description.make_lower_level(z);
        description.set_lower_level_obj(y - z);
        check_against_enumeration(model, description);
        description.set_lower_level_obj(AffExpr<Var>(y));
        model.remove(z);
        check_against_enumeration(model, description);
        CHECK(model.get_best_obj() == -22_a);
    }

    SECTION("Can add and remove the same variable and re-optimize") {
        const auto w = model.add_var(0., 2., Integer, -4., LinExpr<Ctr>(instance.c2), "w");
        model.remove(w);
        check_against_enumeration(model, description);
        CHECK(model.get_best_obj() == -22_a);
    }

    SECTION("Can add and remove a different variable and re-optimize") {
        const auto w = model.add_var(0., 2., Integer, -4., LinExpr<Ctr>(instance.c2), "w");
        check_against_enumeration(model, description);
        const auto v = model.add_var(0., 1., Integer, -1., "v");
        model.remove(w);
        check_against_enumeration(model, description);
        CHECK(model.has(v));
    }

    SECTION("Can add and remove the same constraint and re-optimize") {
        const auto leader_ctr = model.add_ctr(x <= 1);
        model.remove(leader_ctr);
        check_against_enumeration(model, description);
        CHECK(model.get_best_obj() == -22_a);
    }

    SECTION("Can add and remove a different constraint and re-optimize") {
        const auto first = model.add_ctr(x <= 1);
        check_against_enumeration(model, description);
        model.add_ctr(y <= 1);
        model.remove(first);
        check_against_enumeration(model, description);
    }

    SECTION("Can add a constraint which depends on a variable that is then removed") {
        const auto w = model.add_var(0., 2., Integer, -4., "w");
        model.add_ctr(x + w <= 3);
        check_against_enumeration(model, description);
        model.remove(w);
        check_against_enumeration(model, description);
    }

    SECTION("Can add a variable which depends on a constraint that is then removed") {
        const auto leader_ctr = model.add_ctr(x <= 5);
        model.add_var(0., 2., Integer, -4., LinExpr<Ctr>(leader_ctr), "w");
        check_against_enumeration(model, description);
        model.remove(leader_ctr);
        check_against_enumeration(model, description);
    }

    SECTION("Can change the objective function then remove a variable which appears in the objective function") {
        const auto w = model.add_var(0., 2., Integer, 0., LinExpr<Ctr>(instance.c2), "w");
        model.set_obj_expr(-x - 10 * y - 4 * w);
        check_against_enumeration(model, description);
        model.remove(w);
        check_against_enumeration(model, description);
        CHECK(model.get_best_obj() == -22_a);
    }

    SECTION("Can update the objective function constant") {
        model.set_obj_const(5.);
        check_against_enumeration(model, description);
        CHECK(model.get_best_obj() == -17_a);
    }

}

TEST_CASE("Can solve a bilevel problem with infeasible upper level", "[solving-bilevel]") {

    SECTION("Can retrieve the solution status") {
        // The leader requires x >= 11 while x <= 10.
        MooreBard instance;
        instance.model.add_ctr(instance.x >= 11);
        instance.model.optimize();
        CHECK(instance.model.get_status() == Infeasible);
        CHECK(instance.model.get_reason() == Proved);
    }

}

TEST_CASE("Can solve a bilevel problem with infeasible lower level", "[solving-bilevel]") {

    SECTION("Can retrieve the solution status") {
        // The follower requires y >= 11 while y <= 10, whatever x.
        MooreBard instance;
        const auto infeasible = instance.model.add_ctr(instance.y >= 11);
        instance.description.make_lower_level(infeasible);
        instance.model.optimize();
        CHECK(instance.model.get_status() == Infeasible);
        CHECK(instance.model.get_reason() == Proved);
    }

}

TEST_CASE("Can solve an infeasible bilevel problem with feasible upper level and lower level", "[solving-bilevel]") {

    SECTION("Can retrieve the solution status") {
        // min x  s.t. y <= 0, x in {0, 1}, y in argmax { y : y <= 1, y in {0, 1} }: the follower always answers y = 1,
        // which the leader's constraint forbids; the high-point relaxation (y = 0) and each level are feasible.
        Env env;
        Model model(env);
        Bilevel::Description description(env);
        const auto x = model.add_var(0., 1., Integer, 1., "x");
        const auto y = model.add_var(0., 1., Integer, 0., "y");
        model.add_ctr(y <= 0);
        const auto follower_ctr = model.add_ctr(x + y <= 2);
        description.make_lower_level(y);
        description.make_lower_level(follower_ctr);
        description.set_lower_level_obj(-1. * y);
        model.use(mibs(description));
        CHECK_FALSE(brute_force(model, description).has_value());
        model.optimize();
        CHECK(model.get_status() == Infeasible);
        CHECK(model.get_reason() == Proved);
    }

}
