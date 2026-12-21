#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/UnifiedSeparation.h"
#include "../test-solver.h"

using namespace idol;
using Catch::Approx;

TEST_CASE("CCG feasibility and optimality separators solve tiny LP recourse", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto y = model.add_var(0., 1., Continuous, 2., "y");
    const auto row = model.add_ctr(x + y >= 0., "recourse");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    auto kkt = Bilevel::KKT().with_single_level_optimizer(test_solver::factory()).with_sos1_constraints(true);
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(test_solver::factory()).add_initial_scenario(PrimalPoint())
                  .add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(kkt))
                  .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt)));
    model.optimize();

    // Enumerating u=0,1 gives min_{x in {0,1}} x + 2 max(0,1-x) = 1.
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(1.));
    CHECK(model.get_best_bound() == Approx(1.));
    CHECK(model.get_var_primal(x) == Approx(1.));
}

TEST_CASE("CCG optimality separation alone uses the complete-recourse assumption", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto y = model.add_var(0., 1., Continuous, 2., "y");
    const auto row = model.add_ctr(x + y >= 0., "recourse");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    // y = max(0, u-x) is feasible for both u values and every x in {0, 1}.
    auto kkt = Bilevel::KKT().with_single_level_optimizer(test_solver::factory()).with_sos1_constraints(true);
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(test_solver::factory()).add_initial_scenario(PrimalPoint())
                  .add_separation(Robust::CCG::OptimalitySeparation().with_bilevel_optimizer(kkt)));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(1.));
    CHECK(model.get_best_bound() == Approx(1.));
    CHECK(model.get_var_primal(x) == Approx(1.));
}

TEST_CASE("CCG optimality separation supports a wait-and-see follower", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Continuous, 1., "x");
    const auto y = model.add_var(0., 1., Continuous, 1., "y");
    const auto recourse = model.add_ctr(x + y >= 0., "recourse");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");

    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(recourse);
    stages.set_lower_level_obj(y);
    model.set_obj_expr(x + y);

    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(recourse, u);
    auto master_optimizer = Bilevel::StrongDuality(stages)
            .with_single_level_optimizer(test_solver::factory());
    auto separation_optimizer = Bilevel::KKT()
            .with_single_level_optimizer(test_solver::factory())
            .with_sos1_constraints(true);
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(master_optimizer)
                  .add_initial_scenario(PrimalPoint())
                  .add_separation(Robust::CCG::OptimalitySeparation()
                                      .with_bilevel_optimizer(separation_optimizer)));
    model.optimize();

    // At u=1, the follower adapts with y=max(0, 1-x), so the robust objective is 1.
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(1.));
    CHECK(model.get_best_bound() == Approx(1.));
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_scenarios() == 2);
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_optimality_scenarios_added() == 1);
    CHECK_THROWS(model.get_var_primal(u));
}

TEST_CASE("CCG feasibility separation detects a scenario with infeasible recourse", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto y = model.add_var(0., 1., Continuous, 0., "y");
    const auto row = model.add_ctr(x + y >= 0., "recourse");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, 2. * u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    auto kkt = Bilevel::KKT().with_single_level_optimizer(test_solver::factory()).with_sos1_constraints(true);
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(test_solver::factory()).add_initial_scenario(PrimalPoint())
                  .add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(kkt)));
    model.optimize();

    // At u=1, x=0 requires y>=2 despite y<=1; x=1 permits y=1.
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(1.));
    CHECK(model.get_var_primal(x) == Approx(1.));
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_scenarios() == 2);
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_feasibility_scenarios_added() == 1);
    model.optimize();
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_feasibility_scenarios_added() == 1);
}

TEST_CASE("CCG feasibility separator enforces first-stage-only uncertain RHS", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto row = model.add_ctr(x >= 0., "robust_row");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);

    auto kkt = Bilevel::KKT().with_single_level_optimizer(test_solver::factory()).with_sos1_constraints(true);
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(test_solver::factory()).add_initial_scenario(PrimalPoint())
                  .add_separation(Robust::CCG::FeasibilitySeparation().with_bilevel_optimizer(kkt)));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(1.));
    CHECK(model.get_var_primal(x) == Approx(1.));
}

TEST_CASE("CCG UnifiedSeparation solves tiny LP recourse", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto y = model.add_var(0., 1., Continuous, 2., "y");
    const auto row = model.add_ctr(x + y >= 0., "recourse");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(test_solver::factory()).add_initial_scenario(PrimalPoint())
                  .add_separation(Robust::CCG::UnifiedSeparation().with_single_level_optimizer(test_solver::factory())));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(1.));
    CHECK(model.get_var_primal(x) == Approx(1.));
}
