#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"

using namespace idol;
using Catch::Approx;

TEST_CASE("CCG with MibS separation solves a problem with integer recourse", "[robust][ccg][MibS]") {

    // min_{x in [0, 2]} 2 x + max_{u in {0, 1}} min_{y in {0, 1, 2}} { y : x + y >= 1.5 u }.
    // For u = 1, the recourse is y = ceil(max(0, 1.5 - x)), so the robust objective is 2 x + 2 on [0, 0.5),
    // 2 x + 1 on [0.5, 1.5) and 2 x on [1.5, 2]: its minimum is 2, at x = 0 and at x = 0.5. With a continuous
    // recourse, the objective would be 1.5 + x on [0, 1.5], with minimum 1.5; the value 2 is due to the integrality.
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 2., Continuous, 2., "x");
    const auto y = model.add_var(0., 2., Integer, 1., "y");
    const auto row = model.add_ctr(x + y >= 0., "recourse");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");

    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, 1.5 * u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    // MibS solves the separation problem max_u min_y; GLPK checks the feasibility of the follower.
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(SCIP())
                  .add_initial_scenario(PrimalPoint())
                  .add_separation(Robust::CCG::OptimalitySeparation()
                                      .with_bilevel_optimizer(Bilevel::MibS().with_feasibility_checker(GLPK()))));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(2.));
    CHECK(model.get_best_bound() == Approx(2.));
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_scenarios() == 2);

    // Both optimal first-stage decisions, x = 0 and x = 0.5, need y = 2 - 2 x for u = 1.
    const double x_value = model.get_var_primal(x);
    CHECK((x_value == Approx(0.).margin(1e-6) || x_value == Approx(.5)));
}
