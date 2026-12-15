#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/Osi/Osi.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestEstimate.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/StrongBranching.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.h"
#include "idol/mixed-integer/optimizers/presolve/StandardScaling.h"
#include "idol/mixed-integer/optimizers/presolve/VariableFixing.h"
#include "idol/mixed-integer/optimizers/presolve/BoundRounding.h"
#include "idol/mixed-integer/optimizers/callbacks/CallbackFactory.h"
#include "idol/mixed-integer/optimizers/callbacks/Callback.h"

using namespace idol;

namespace {
struct PresolveCallbackState { bool added = false; double first_x = -1.; };
struct PresolveHeuristicState { bool submitted = false; bool observed_original = false; };
struct PresolveUserCutState { bool added = false; bool observed_original = false; };

class PresolveCoordinateCallback final : public Callback {
    std::shared_ptr<PresolveCallbackState> m_state;
    Var m_x;
public:
    PresolveCoordinateCallback(std::shared_ptr<PresolveCallbackState> t_state, Var t_x)
        : m_state(std::move(t_state)), m_x(t_x) {}
    void operator()(CallbackEvent t_event) override {
        if (t_event != IncumbentSolution || m_state->added) return;
        m_state->first_x = primal_solution().get(m_x);
        add_lazy_cut(m_x >= 6.);
        m_state->added = true;
    }
};

class PresolveCoordinateCallbackFactory final : public CallbackFactory {
    std::shared_ptr<PresolveCallbackState> m_state;
    Var m_x;
public:
    PresolveCoordinateCallbackFactory(std::shared_ptr<PresolveCallbackState> t_state, Var t_x)
        : m_state(std::move(t_state)), m_x(t_x) {}
    Callback* operator()() override { return new PresolveCoordinateCallback(m_state, m_x); }
    CallbackFactory* clone() const override { return new PresolveCoordinateCallbackFactory(*this); }
};

class PresolveHeuristicCallback final : public Callback {
    std::shared_ptr<PresolveHeuristicState> m_state;
    Var m_x;
    Var m_y;
public:
    PresolveHeuristicCallback(std::shared_ptr<PresolveHeuristicState> t_state, Var t_x, Var t_y)
        : m_state(std::move(t_state)), m_x(t_x), m_y(t_y) {}
    void operator()(CallbackEvent t_event) override {
        if (t_event == InvalidSolution && !m_state->submitted) {
            m_state->observed_original = equals(primal_solution().get(m_x), 5., 1e-7);
            PrimalPoint candidate;
            candidate.set(m_x, 5.);
            candidate.set(m_y, 1.);
            candidate.set_objective_value(-100.);
            submit_heuristic_solution(candidate);
            m_state->submitted = true;
        }
    }
};

class PresolveHeuristicCallbackFactory final : public CallbackFactory {
    std::shared_ptr<PresolveHeuristicState> m_state;
    Var m_x;
    Var m_y;
public:
    PresolveHeuristicCallbackFactory(std::shared_ptr<PresolveHeuristicState> t_state, Var t_x, Var t_y)
        : m_state(std::move(t_state)), m_x(t_x), m_y(t_y) {}
    Callback* operator()() override { return new PresolveHeuristicCallback(m_state, m_x, m_y); }
    CallbackFactory* clone() const override { return new PresolveHeuristicCallbackFactory(*this); }
};

class PresolveUserCutCallback final : public Callback {
    std::shared_ptr<PresolveUserCutState> m_state;
    Var m_x;
    Var m_y;
    Var m_fixed;
public:
    PresolveUserCutCallback(std::shared_ptr<PresolveUserCutState> t_state, Var t_x, Var t_y, Var t_fixed)
        : m_state(std::move(t_state)), m_x(t_x), m_y(t_y), m_fixed(t_fixed) {}
    void operator()(CallbackEvent t_event) override {
        if (t_event != InvalidSolution || m_state->added) return;
        m_state->observed_original = equals(primal_solution().get(m_x), 5., 1e-7);
        add_user_cut(m_x + m_y + m_fixed <= 7.);
        m_state->added = true;
    }
};

class PresolveUserCutCallbackFactory final : public CallbackFactory {
    std::shared_ptr<PresolveUserCutState> m_state;
    Var m_x;
    Var m_y;
    Var m_fixed;
public:
    PresolveUserCutCallbackFactory(std::shared_ptr<PresolveUserCutState> t_state, Var t_x, Var t_y, Var t_fixed)
        : m_state(std::move(t_state)), m_x(t_x), m_y(t_y), m_fixed(t_fixed) {}
    Callback* operator()() override { return new PresolveUserCutCallback(m_state, m_x, m_y, m_fixed); }
    CallbackFactory* clone() const override { return new PresolveUserCutCallbackFactory(*this); }
};
}

TEST_CASE("Basic bounded LP", "[basic][solver][lp]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., Inf, Continuous, 0., "x");
    const auto y = model.add_var(0., Inf, Continuous, 0., "y");
    model.add_ctr(x + y <= 4.);
    model.add_ctr(x <= 2.);
    model.add_ctr(y <= 3.);
    model.set_obj_expr(-3 * x - 2 * y);
    model.use(OPTIMIZER());
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(-10.));
    CHECK(model.get_var_primal(x) == Catch::Approx(2.));
    CHECK(model.get_var_primal(y) == Catch::Approx(2.));
}

TEST_CASE("Basic binary MILP", "[basic][solver][binary-milp]") {
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(3), 0., 1., Binary, 0., "x");
    model.add_ctr(x[0] + x[1] + 2 * x[2] <= 2.);
    model.set_obj_expr(-3 * x[0] - 2 * x[1] - 4 * x[2]);
    model.use(OPTIMIZER());
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(-5.));
    CHECK(model.get_var_primal(x[0]) == Catch::Approx(1.));
    CHECK(model.get_var_primal(x[1]) == Catch::Approx(1.));
    CHECK(model.get_var_primal(x[2]) == Catch::Approx(0.));
}

TEST_CASE("Basic general-integer MILP", "[basic][solver][integer-milp]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 2., Integer, 0., "x");
    const auto y = model.add_var(0., 2., Continuous, 0., "y");
    model.add_ctr(2 * x + y <= 5.);
    model.set_obj_expr(-3 * x - y);
    model.use(OPTIMIZER());
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(-7.));
    CHECK(model.get_var_primal(x) == Catch::Approx(2.));
    CHECK(model.get_var_primal(y) == Catch::Approx(1.));
}

TEST_CASE("Basic infeasible model", "[basic][solver][infeasible]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(-Inf, Inf, Continuous, 0., "x");
    model.add_ctr(x >= 1.);
    model.add_ctr(x <= 0.);
    model.use(OPTIMIZER());
    model.optimize();
    CHECK(model.get_status() == Infeasible);
}

TEST_CASE("Default node save uses original variable types for integrality infeasibility", "[basic][solver][branch-and-bound][node-info]") {
    Env env;
    Model original(env);
    const auto integer = original.add_var(0., 10., Integer, 0., "integer");
    const auto binary = original.add_var(0., 1., Binary, 0., "binary");
    const auto continuous = original.add_var(0., 10., Continuous, 0., "continuous");

    Model relaxation = original.copy();
    relaxation.set_var_type(integer, Continuous);
    relaxation.set_var_type(binary, Continuous);
    relaxation.add_ctr(integer == 2.25);
    relaxation.add_ctr(binary == 0.8);
    relaxation.add_ctr(continuous == 3.4);
    relaxation.use(OPTIMIZER());
    relaxation.optimize();
    REQUIRE(relaxation.get_status() == Optimal);

    DefaultNodeInfo info;
    info.save(original, relaxation);
    CHECK(info.sum_of_infeasibilities() == Catch::Approx(0.45));
}

template<class NodeSelectionRuleT, class BranchingRuleT>
void solve_with_branch_and_bound(const NodeSelectionRuleT& t_node_selection, const BranchingRuleT& t_branching_rule) {
    Env env;
    Model model(env);
    const auto x = model.add_vars(Dim<1>(3), 0., 1., Binary, 0., "x");
    model.add_ctr(x[0] + 2 * x[1] + 2.5 * x[2] <= 4.);
    model.add_ctr(x[0] + x[1] >= 1.);
    model.set_obj_expr(-x[0] - x[1] - 2 * x[2]);
    model.use(BranchAndBound<DefaultNodeInfo>()
            .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
            .with_node_selection_rule(t_node_selection)
            .with_branching_rule(t_branching_rule));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(-3.));
    CHECK(model.get_var_primal(x[0]) == Catch::Approx(1.));
    CHECK(model.get_var_primal(x[1]) == Catch::Approx(0.));
    CHECK(model.get_var_primal(x[2]) == Catch::Approx(1.));
}

TEST_CASE("BranchAndBound runs with BestEstimate and default node information", "[basic][solver][branch-and-bound][best-estimate]") {
    solve_with_branch_and_bound(BestEstimate(), MostInfeasible());
}

TEST_CASE("BranchAndBound runs with StrongBranching and default node information", "[basic][solver][branch-and-bound][strong-branching]") {
    solve_with_branch_and_bound(BestBound(), StrongBranching());
}

TEST_CASE("BranchAndBound postsolves scaling and variable fixing", "[basic][solver][branch-and-bound][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 16., Continuous, 8., "x");
    const auto fixed = model.add_var(1., 1., Binary, 3., "fixed");
    const auto demand = model.add_ctr(8. * x + fixed >= 41.);
    model.set_obj_const(2.);
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::VariableFixing())
                  .add_presolver(Presolvers::StandardScaling().with_column_scaling(true)));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(45.));
    CHECK(model.get_var_primal(x) == Catch::Approx(5.));
    CHECK(model.get_var_primal(fixed) == Catch::Approx(1.));
    CHECK(model.has(x));
    CHECK(model.has(fixed));
    CHECK(model.get_ctr_rhs(model.get_ctr_by_index(0)) == Catch::Approx(41.));
    CHECK(model.get_mat_coeff(demand, x) == Catch::Approx(8.));
    CHECK(model.get_mat_coeff(demand, fixed) == Catch::Approx(1.));
    CHECK(model.get_var_type(x) == Continuous);
    CHECK(model.get_var_lb(x) == Catch::Approx(0.));
    CHECK(model.get_var_ub(x) == Catch::Approx(16.));

    model.optimize();
    CHECK(model.get_var_primal(x) == Catch::Approx(5.));
    model.set_ctr_rhs(demand, 49.);
    CHECK(model.get_status() == Loaded);
    model.optimize();
    CHECK(model.get_best_obj() == Catch::Approx(53.));
    CHECK(model.get_var_primal(x) == Catch::Approx(6.));

    model.set_var_obj(x, 4.);
    model.optimize();
    CHECK(model.get_best_obj() == Catch::Approx(29.));
    model.set_mat_coeff(demand, x, 4.);
    model.optimize();
    CHECK(model.get_var_primal(x) == Catch::Approx(12.));
    CHECK(model.get_best_obj() == Catch::Approx(53.));
    model.set_var_type(x, Integer);
    model.optimize();
    CHECK(model.get_var_primal(x) == Catch::Approx(12.));
    const auto bonus = model.add_var(0., 1., Continuous, -2., "bonus");
    model.optimize();
    CHECK(model.get_best_obj() == Catch::Approx(51.));
    model.remove(bonus);
    const auto cap = model.add_ctr(x <= 12.);
    model.optimize();
    CHECK(model.get_best_obj() == Catch::Approx(53.));
    model.remove(cap);
    model.set_obj_const(3.);
    model.optimize();
    CHECK(model.get_best_obj() == Catch::Approx(54.));
}

TEST_CASE("BranchAndBound clears old results and reuses an edited relaxation", "[basic][solver][branch-and-bound][lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Integer, 1., "x");
    const auto minimum = model.add_ctr(2. * x >= 5.);
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible()));

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Catch::Approx(3.));
    CHECK(model.get_best_obj() == Catch::Approx(3.));

    model.set_var_obj(x, 2.);
    model.set_ctr_rhs(minimum, 7.);
    CHECK(model.get_status() == Loaded);
    CHECK(model.get_n_solutions() == 0);
    CHECK_THROWS(model.get_var_primal(x));

    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Catch::Approx(4.));
    CHECK(model.get_best_obj() == Catch::Approx(8.));
    CHECK(model.get_best_bound() == Catch::Approx(8.));

    model.set_mat_coeff(minimum, x, 1.);
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Catch::Approx(7.));
    CHECK(model.get_best_obj() == Catch::Approx(14.));

    Model reference(env);
    const auto reference_x = reference.add_var(0., 10., Integer, 2.);
    reference.add_ctr(reference_x >= 7.);
    reference.use(OPTIMIZER());
    reference.optimize();
    REQUIRE(reference.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(reference.get_best_obj()));

#ifdef NODE_OPTIMIZER_REJECTS_QUADRATIC
    const QCtr unsupported(env, TempQCtr(x * x - 1., LessOrEqual));
    CHECK_THROWS(model.add(unsupported));
    CHECK_FALSE(model.has(unsupported));
    CHECK_THROWS(model.set_obj_expr(x * x));
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Catch::Approx(7.));
#endif
}

TEST_CASE("BranchAndBound callbacks use original coordinates after presolve", "[basic][solver][branch-and-bound][presolve-callback]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 16., Continuous, 8., "x");
    const auto fixed = model.add_var(1., 1., Binary, 3., "fixed");
    model.add_ctr(8. * x + fixed >= 41.);
    const auto state = std::make_shared<PresolveCallbackState>();
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::VariableFixing())
                  .add_presolver(Presolvers::StandardScaling().with_column_scaling(true))
                  .add_callback(PresolveCoordinateCallbackFactory(state, x)));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(state->added);
    CHECK(state->first_x == Catch::Approx(5.));
    CHECK(model.get_var_primal(x) == Catch::Approx(6.));
    CHECK(model.get_var_primal(fixed) == Catch::Approx(1.));
}

TEST_CASE("BranchAndBound accepts original-coordinate incumbents after presolve", "[basic][solver][branch-and-bound][presolve-callback]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 16., Continuous, 8., "x");
    const auto y = model.add_var(0., 2., Integer, 1., "y");
    model.add_ctr(8. * x >= 40.);
    model.add_ctr(y >= .5);
    const auto state = std::make_shared<PresolveHeuristicState>();
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::StandardScaling().with_column_scaling(true))
                  .add_callback(PresolveHeuristicCallbackFactory(state, x, y)));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(state->submitted);
    CHECK(state->observed_original);
    CHECK(model.get_best_obj() == Catch::Approx(41.));
    CHECK(model.get_var_primal(x) == Catch::Approx(5.));
    CHECK(model.get_var_primal(y) == Catch::Approx(1.));
}

TEST_CASE("BranchAndBound maps user cuts with scaled and eliminated variables", "[basic][solver][branch-and-bound][presolve-callback]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 0., "x");
    const auto y = model.add_var(0., 2., Integer, -1., "y");
    const auto fixed = model.add_var(1., 1., Binary, 0., "fixed");
    model.add_ctr(8. * x == 40.);
    model.add_ctr(2. * y <= 3.);
    const auto state = std::make_shared<PresolveUserCutState>();
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::VariableFixing())
                  .add_presolver(Presolvers::StandardScaling().with_column_scaling(true))
                  .add_callback(PresolveUserCutCallbackFactory(state, x, y, fixed)));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(state->added);
    CHECK(state->observed_original);
    CHECK(model.get_var_primal(x) == Catch::Approx(5.));
    CHECK(model.get_var_primal(y) == Catch::Approx(1.));
    CHECK(model.get_var_primal(fixed) == Catch::Approx(1.));
}

TEST_CASE("BranchAndBound reports presolve-proven infeasibility", "[basic][solver][branch-and-bound][presolve]") {
    Env env;
    Model model(env);
    model.add_var(.2, .8, Integer);
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::BoundRounding()));
    model.optimize();
    CHECK(model.get_status() == Infeasible);
    CHECK(model.get_reason() == Proved);
    CHECK(is_pos_inf(model.get_best_bound()));
    CHECK(model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>().n_solved_nodes() == 0);
}

TEST_CASE("BranchAndBound accounts for the time limit during presolve", "[basic][solver][branch-and-bound][presolve]") {
    Env env;
    Model model(env);
    model.add_var(0., 1., Integer);
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::BoundRounding())
                  .with_time_limit(0.));
    model.optimize();
    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == TimeLimit);
    CHECK(model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>().n_solved_nodes() == 0);
}

#ifdef WRAPPER_HAS_RAY
TEST_CASE("BranchAndBound postsolves a scaled primal ray", "[basic][solver][branch-and-bound][presolve-ray]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., Inf, Continuous, -8., "x");
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation().with_infeasible_or_unbounded_info(true))
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::StandardScaling().with_column_scaling(true)));
    model.optimize();
    REQUIRE(model.get_status() == Unbounded);
    const double ray = model.get_var_ray(x);
    CHECK(ray >= -1e-7);
    CHECK(-8. * ray < -1e-7);
}
#endif

TEST_CASE("BranchAndBound postsolves scaled root duals and reduced costs", "[basic][solver][branch-and-bound][presolve-dual]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., Inf, Continuous, 8., "x");
    const auto y = model.add_var(0., Inf, Continuous, 1., "y");
    const auto demand = model.add_ctr(8. * x >= 40.);
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::StandardScaling().with_column_scaling(true)));
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    const double dual = model.get_ctr_dual(demand);
    const double reduced_cost_x = model.get_var_reduced_cost(x);
    const double reduced_cost_y = model.get_var_reduced_cost(y);
    CHECK(dual >= -1e-7);
    CHECK(8. - 8. * dual - reduced_cost_x == Catch::Approx(0.).margin(1e-7));
    CHECK(1. - reduced_cost_y == Catch::Approx(0.).margin(1e-7));
    CHECK(dual * (8. * model.get_var_primal(x) - 40.) == Catch::Approx(0.).margin(1e-7));
}

#ifdef WRAPPER_HAS_FARKAS
TEST_CASE("BranchAndBound postsolves a scaled Farkas certificate", "[basic][solver][branch-and-bound][presolve-farkas]") {
    Env env;
    Model model(env);
    const auto u = model.add_var(0., Inf, Continuous, 0., "u");
    const auto v = model.add_var(0., Inf, Continuous, 0., "v");
    const auto w = model.add_var(0., Inf, Continuous, 0., "w");
    const auto c1 = model.add_ctr(8. * u - 16. * v - 8. * w >= 24.);
    const auto c2 = model.add_ctr(-16. * u + 8. * v - 8. * w >= 16.);
    model.use(BranchAndBound<DefaultNodeInfo>()
                  .with_node_optimizer(OPTIMIZER::ContinuousRelaxation().with_infeasible_or_unbounded_info(true))
                  .with_node_selection_rule(BestBound())
                  .with_branching_rule(MostInfeasible())
                  .add_presolver(Presolvers::StandardScaling().with_column_scaling(true)));
    model.optimize();
    REQUIRE(model.get_status() == Infeasible);
    const double p = model.get_ctr_farkas(c1);
    const double q = model.get_ctr_farkas(c2);
    CHECK(8. * p - 16. * q <= 1e-7);
    CHECK(-16. * p + 8. * q <= 1e-7);
    CHECK(-8. * p - 8. * q <= 1e-7);
    CHECK(24. * p + 16. * q > 1e-7);
}
#endif
