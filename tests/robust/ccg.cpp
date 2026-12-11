#include <catch2/catch_all.hpp>

#include <algorithm>
#include <vector>

#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"

using namespace idol;
using Catch::Approx;

namespace {

// Exhaustive adversarial oracle for U = {0, 1}. Its answer is independent of
// the CCG master, so these tests check the master against direct enumeration.
class EnumeratedSeparation final : public Robust::CCG::Separation {
    Var m_x;
    Var m_u;
    bool m_has_recourse;
public:
    EnumeratedSeparation(Var t_x, Var t_u, bool t_has_recourse)
        : m_x(std::move(t_x)), m_u(std::move(t_u)), m_has_recourse(t_has_recourse) {}

    Separation* clone() const override { return new EnumeratedSeparation(*this); }
    bool certifies_optimality() const override { return true; }

protected:
    void operator()() override {
        const double x = get_master_solution().get(m_x);
        const double worst_value = m_has_recourse ? 3. + x + 2. * std::max(0., 1. - x) : x;
        if (m_has_recourse || x >= 1. - get_parent().get_tol_feasibility()) {
            submit_upper_bound(worst_value);
        }
        set_status(Optimal, Proved);

        const double master_value = get_master_solution().objective_value();
        if (m_has_recourse ? master_value < worst_value - get_parent().get_tol_feasibility()
                           : x < 1. - get_parent().get_tol_feasibility()) {
            PrimalPoint scenario;
            scenario.set(m_u, 1.);
            add_scenario(std::move(scenario));
        }
    }
};

class FeasibilityOnlySeparation final : public Robust::CCG::Separation {
public:
    Separation* clone() const override { return new FeasibilityOnlySeparation(*this); }
protected:
    void operator()() override { set_status(Optimal, Proved); }
};

class TwoScenarioOptimalitySeparation final : public Robust::CCG::Separation {
    Var m_uncertainty;
    unsigned int m_calls = 0;
public:
    explicit TwoScenarioOptimalitySeparation(Var t_uncertainty)
        : m_uncertainty(std::move(t_uncertainty)) {}

    Separation* clone() const override { return new TwoScenarioOptimalitySeparation(*this); }
    bool certifies_optimality() const override { return true; }
protected:
    void operator()() override {
        if (m_calls++ == 0) {
            PrimalPoint scenario;
            scenario.set(m_uncertainty, 1.);
            add_scenario(std::move(scenario));
        } else {
            submit_upper_bound(get_master_solution().objective_value());
        }
        set_status(Optimal, Proved);
    }
};

class UncertainObjectiveSeparation final : public Robust::CCG::Separation {
    Var m_x;
    Var m_u;
public:
    UncertainObjectiveSeparation(Var t_x, Var t_u) : m_x(std::move(t_x)), m_u(std::move(t_u)) {}
    Separation* clone() const override { return new UncertainObjectiveSeparation(*this); }
    bool certifies_optimality() const override { return true; }
protected:
    void operator()() override {
        const double x = get_master_solution().get(m_x);
        const double worst_value = -x; // max_{u in {0,1}} (-2+u)x
        submit_upper_bound(worst_value);
        set_status(Optimal, Proved);
        if (get_master_solution().objective_value() < worst_value - get_parent().get_tol_optimality()) {
            PrimalPoint scenario;
            scenario.set(m_u, 1.);
            add_scenario(std::move(scenario));
        }
    }
};

class FailedSeparation final : public Robust::CCG::Separation {
    SolutionStatus m_status;
    SolutionReason m_reason;
public:
    FailedSeparation(SolutionStatus t_status, SolutionReason t_reason)
        : m_status(t_status), m_reason(t_reason) {}
    Separation* clone() const override { return new FailedSeparation(*this); }
protected:
    void operator()() override { set_status(m_status, m_reason); }
};

class StoppedFeasibilitySeparation final : public Robust::CCG::Separation {
public:
    Separation* clone() const override { return new StoppedFeasibilitySeparation(*this); }
    bool checks_feasibility() const override { return true; }
protected:
    void operator()() override { set_status(Feasible, TimeLimit); }
};

class CountingOptimalitySeparation final : public Robust::CCG::Separation {
    unsigned int* m_calls;
public:
    explicit CountingOptimalitySeparation(unsigned int& t_calls) : m_calls(&t_calls) {}
    Separation* clone() const override { return new CountingOptimalitySeparation(*this); }
    bool certifies_optimality() const override { return true; }
    bool requires_feasibility_certificate() const override { return true; }
protected:
    void operator()() override {
        ++*m_calls;
        set_status(Optimal, Proved);
        submit_upper_bound(get_master_solution().objective_value());
    }
};

class DeferredValidationSeparation final : public Robust::CCG::Separation {
    unsigned int* m_validation_calls;
    bool m_inconclusive;
public:
    DeferredValidationSeparation(unsigned int& t_validation_calls, bool t_inconclusive = false)
        : m_validation_calls(&t_validation_calls), m_inconclusive(t_inconclusive) {}

    Separation* clone() const override { return new DeferredValidationSeparation(*this); }
    bool certifies_optimality() const override { return true; }

    Robust::CCG::ValidationResult validate() override {
        ++*m_validation_calls;
        if (m_inconclusive) {
            return Robust::CCG::ValidationResult::Inconclusive;
        }
        return *m_validation_calls == 1
            ? Robust::CCG::ValidationResult::Corrected
            : Robust::CCG::ValidationResult::Verified;
    }

protected:
    void operator()() override { set_status(Optimal, Proved); }
};

class TwoStepSeparation final : public Robust::CCG::Separation {
    Var m_u;
    unsigned int m_calls = 0;
public:
    explicit TwoStepSeparation(Var t_u) : m_u(std::move(t_u)) {}
    Separation* clone() const override { return new TwoStepSeparation(*this); }
    bool certifies_optimality() const override { return true; }
protected:
    void operator()() override {
        if (m_calls++ == 0) {
            // The first-stage point x=0 has recourse y=1 at u=1, so 2 is a
            // certified robust upper bound even though the master saw u=0.
            submit_upper_bound(2.);
            set_status(Optimal, Proved);
            PrimalPoint scenario;
            scenario.set(m_u, 1.);
            add_scenario(std::move(scenario));
        } else {
            set_status(Unknown, TimeLimit);
        }
    }
};

std::size_t count_strong_duality_constraints(const Model& t_model) {
    const auto is_strong_duality = [](const auto& t_constraint) {
        return t_constraint.name().find("__strong_duality") == 0;
    };
    return static_cast<std::size_t>(std::count_if(t_model.ctrs().begin(),
                                                   t_model.ctrs().end(),
                                                   is_strong_duality))
           + static_cast<std::size_t>(std::count_if(t_model.qctrs().begin(),
                                                    t_model.qctrs().end(),
                                                    is_strong_duality));
}

} // namespace

TEST_CASE("CCG generates an uncertain RHS row with no recourse variable", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Continuous, 1., "x");
    const auto row = model.add_ctr(x >= 0., "robust_row");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);

    PrimalPoint initial;
    auto ccg = Robust::ColumnAndConstraintGeneration(robust, stages);
    ccg.with_master_optimizer(GLPK()).add_initial_scenario(initial)
       .add_separation(EnumeratedSeparation(x, u, false));
    model.use(ccg);
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Approx(1.));
    CHECK(model.get_best_obj() == Approx(1.));
    CHECK(model.get_best_bound() == Approx(1.));
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_scenarios() == 2);
    CHECK_THROWS(model.get_var_primal(u));

    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(1.));
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_scenarios() == 2);
}

TEST_CASE("CCG retries after corrected validation and does not certify inconclusive validation",
          "[robust][ccg]") {
    SECTION("correction continues CCG until validation succeeds") {
        Env env;
        Model model(env), uncertainty(env);
        model.add_var(0., 1., Continuous, 1., "x");
        Robust::Description robust(uncertainty);
        Bilevel::Description stages(env);
        unsigned int validation_calls = 0;

        model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                      .with_master_optimizer(GLPK())
                      .add_initial_scenario(PrimalPoint())
                      .add_separation(DeferredValidationSeparation(validation_calls)));
        model.optimize();

        CHECK(model.get_status() == Optimal);
        CHECK(validation_calls == 2);
    }

    SECTION("inconclusive validation preserves a non-certified status") {
        Env env;
        Model model(env), uncertainty(env);
        model.add_var(0., 1., Continuous, 1., "x");
        Robust::Description robust(uncertainty);
        Bilevel::Description stages(env);
        unsigned int validation_calls = 0;

        model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                      .with_master_optimizer(GLPK())
                      .add_initial_scenario(PrimalPoint())
                      .add_separation(DeferredValidationSeparation(validation_calls, true)));
        model.optimize();

        CHECK(model.get_status() == Unknown);
        CHECK(validation_calls == 1);
    }
}

TEST_CASE("CCG matches enumeration with recourse and an objective constant", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto y = model.add_var(0., Inf, Continuous, 2., "y");
    model.set_obj_const(3.);
    const auto row = model.add_ctr(x + y >= 0., "recourse_row");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    PrimalPoint initial;
    auto ccg = Robust::ColumnAndConstraintGeneration(robust, stages);
    ccg.with_master_optimizer(GLPK()).add_initial_scenario(initial)
       .add_separation(EnumeratedSeparation(x, u, true));
    model.use(ccg);
    model.optimize();

    // Enumerating u=0,1 gives min_{x in {0,1}} 3+x+2 max(0,1-x) = 4.
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_var_primal(x) == Approx(1.));
    CHECK(model.get_best_obj() == Approx(4.));
    CHECK(model.get_best_bound() == Approx(4.));
    CHECK_THROWS(model.get_var_primal(y));
}

TEST_CASE("CCG passes multi-follower strong duality to the master at every scenario iteration",
          "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto y = model.add_var(0., 1., Continuous, 1., "y");
    const auto z = model.add_var(0., 1., Continuous, 1., "z");
    const auto lower_constraint_y = model.add_ctr(y >= 0.);
    const auto lower_constraint_z = model.add_ctr(z >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");

    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(lower_constraint_y);
    z.set(stages.lower_level(), 1);
    lower_constraint_z.set(stages.lower_level(), 1);
    stages.set_lower_level_obj(y + z);
    model.set_obj_expr(y + z);

    Robust::Description robust(uncertainty);
    std::vector<std::size_t> strong_duality_constraint_counts;
    const auto inspecting_optimizer = LambdaOptimizer([&](LambdaContext& t_context) {
        const auto& reformulated_model = t_context.get_model();
        strong_duality_constraint_counts.emplace_back(count_strong_duality_constraints(reformulated_model));
        for (const auto& var : reformulated_model.vars()) {
            t_context.set_var_primal(var, 0.);
        }
        t_context.set_best_obj(0.);
        t_context.set_best_bound(0.);
        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
    });
    auto master_optimizer = Bilevel::StrongDuality()
            .with_single_level_optimizer(inspecting_optimizer)
            .with_single_leader_multi_follower();

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(master_optimizer)
                  .add_initial_scenario(PrimalPoint())
                  .add_separation(TwoScenarioOptimalitySeparation(u)));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    REQUIRE(strong_duality_constraint_counts.size() == 2);
    CHECK(strong_duality_constraint_counts[0] == 2);
    CHECK(strong_duality_constraint_counts[1] == 4);
    CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_scenarios() == 2);
}

TEST_CASE("CCG keeps a certified first-stage incumbent at an iteration limit", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto y = model.add_var(0., 1., Continuous, 2., "y");
    model.set_obj_const(3.);
    const auto row = model.add_ctr(x + y >= 0., "recourse_row");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(EnumeratedSeparation(x, u, true))
                  .with_iteration_limit(0));
    model.optimize();

    CHECK(model.get_status() == Feasible);
    CHECK(model.get_reason() == IterLimit);
    CHECK(model.get_best_obj() == Approx(5.));
    CHECK(model.get_best_bound() == Approx(3.));
    CHECK(model.get_var_primal(x) == Approx(0.));
    CHECK(model.get_n_solutions() == 1);

    model.optimize();
    CHECK(model.get_status() == Feasible);
    CHECK(model.get_best_obj() == Approx(5.));
    CHECK(model.get_var_primal(x) == Approx(0.));
}

TEST_CASE("CCG master represents uncertain first-stage objective coefficients", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, -2., "x");
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_obj(x, u);
    Bilevel::Description stages(env);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(UncertainObjectiveSeparation(x, u)));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Approx(-1.));
    CHECK(model.get_var_primal(x) == Approx(1.));
}

TEST_CASE("CCG rejects a scenario outside its uncertainty set", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Continuous, 1., "x");
    const auto row = model.add_ctr(x >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);

    PrimalPoint invalid;
    invalid.set(u, 2.);
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(invalid)
                  .add_separation(EnumeratedSeparation(x, u, false)));
    CHECK_THROWS(model.optimize());
}
TEST_CASE("CCG proves robust infeasibility after a violating scenario", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 0., Continuous, 1., "x");
    const auto row = model.add_ctr(x >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0., "u");
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(EnumeratedSeparation(x, u, false)));
    model.optimize();

    CHECK(model.get_status() == Infeasible);
    CHECK(model.get_n_solutions() == 0);
    CHECK_THROWS(model.get_var_primal(x));
}

TEST_CASE("CCG rejects decision-dependent uncertainty", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    uncertainty.add(x);
    Robust::Description robust(uncertainty);
    Bilevel::Description stages(env);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK())
                  .add_separation(EnumeratedSeparation(x, x, false)));
    try {
        model.optimize();
        FAIL("Decision-dependent uncertainty was accepted.");
    } catch (const Exception& error) {
        CHECK(std::string(error.what()) == "Decision-dependent uncertainty is not supported by column-and-constraint generation.");
    }
}

TEST_CASE("Feasibility separation alone cannot prove a recourse objective", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1.);
    const auto y = model.add_var(0., 1., Continuous, 1.);
    const auto row = model.add_ctr(x + y >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0.);
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(FeasibilityOnlySeparation()));
    model.optimize();

    CHECK(model.get_status() != Optimal);
    CHECK(model.get_n_solutions() == 0);
    CHECK_THROWS(model.get_var_primal(x));
}

TEST_CASE("CCG validates scenario rows and rejects duplicates before insertion", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Continuous, 1.);
    const auto row = model.add_ctr(x >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0.);
    uncertainty.add_ctr(u <= 0.);
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);

    SECTION("uncertainty-set row") {
        PrimalPoint invalid;
        invalid.set(u, 1.);
        model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                      .with_master_optimizer(GLPK()).add_initial_scenario(invalid)
                      .add_separation(EnumeratedSeparation(x, u, false)));
        CHECK_THROWS(model.optimize());
    }

    SECTION("duplicate initial scenario") {
        model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                      .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                      .add_initial_scenario(PrimalPoint()).with_check_for_repeated_scenarios(true)
                      .add_separation(EnumeratedSeparation(x, u, false)));
        CHECK_THROWS(model.optimize());
        CHECK(model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>().get_n_scenarios() == 1);
    }
}

TEST_CASE("CCG rejects an upper-level coupling row without a first-stage variable", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto y = model.add_var(0., 2., Continuous, 1., "y");
    const auto follower_constraint = model.add_ctr(y >= 0.);
    model.add_ctr(y >= 1.); // Upper-level row involving only a follower variable.

    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(follower_constraint);
    stages.set_lower_level_obj(y);
    model.set_obj_expr(y);

    Robust::Description robust(uncertainty);
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK())
                  .add_initial_scenario(PrimalPoint())
                  .add_separation(FeasibilityOnlySeparation()));

    CHECK_THROWS_WITH(model.optimize(),
                      "Coupling constraints make no sense for two-stage robust problems and are not supported for robust bilevel problems.");
}

TEST_CASE("CCG rejects quadratic constraints in the robust model", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto y = model.add_var(0., 1., Continuous, 0., "y");
    model.add_qctr(y * y, LessOrEqual);
    Bilevel::Description stages(env);
    Robust::Description robust(uncertainty);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK())
                  .add_initial_scenario(PrimalPoint())
                  .add_separation(FeasibilityOnlySeparation()));
    CHECK_THROWS_WITH(model.optimize(), "Quadratic constraints are not supported by CCG.");
}

TEST_CASE("CCG rejects SOS constraints in the robust model", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto y = model.add_var(0., 1., Continuous, 0., "y");
    const auto z = model.add_var(0., 1., Continuous, 0., "z");
    model.add(SOSCtr::SOS1(env, {y, z}, {1., 2.}));
    Bilevel::Description stages(env);
    Robust::Description robust(uncertainty);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK())
                  .add_initial_scenario(PrimalPoint())
                  .add_separation(FeasibilityOnlySeparation()));
    CHECK_THROWS_WITH(model.optimize(), "SOS constraints are not supported by CCG.");
}

TEST_CASE("CCG rejects quadratic uncertainty-set constraints", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Continuous, 1.);
    const auto row = model.add_ctr(x >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0.);
    uncertainty.add_qctr(u * u, LessOrEqual);
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(FeasibilityOnlySeparation()));
    CHECK_THROWS_WITH(model.optimize(), "Quadratic uncertainty-set constraints are not supported by CCG.");
}

TEST_CASE("CCG rejects SOS uncertainty-set constraints", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Continuous, 1.);
    const auto row = model.add_ctr(x >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0.);
    const auto v = uncertainty.add_var(0., 1., Binary, 0.);
    uncertainty.add(SOSCtr::SOS1(env, {u, v}, {1., 2.}));
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(FeasibilityOnlySeparation()));
    CHECK_THROWS_WITH(model.optimize(), "SOS uncertainty-set constraints are not supported by CCG.");
}

TEST_CASE("A stopped or unbounded scenario master does not certify a robust solution", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Continuous, 1.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0.);
    Robust::Description robust(uncertainty);
    Bilevel::Description stages(env);

    const auto child_status = GENERATE(Feasible, Unbounded);
    const auto master = LambdaOptimizer([child_status](LambdaContext& context) {
        context.set_status(child_status);
        context.set_reason(child_status == Feasible ? NodeLimit : Proved);
        context.set_best_bound(child_status == Feasible ? 0. : -Inf);
        context.set_best_obj(child_status == Feasible ? 0. : -Inf);
    });
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(master)
                  .add_separation(EnumeratedSeparation(x, u, false)));
    model.optimize();

    CHECK(model.get_status() == Unknown);
    CHECK(model.get_n_solutions() == 0);
    CHECK_THROWS(model.get_var_primal(x));
    if (child_status == Feasible) {
        CHECK(model.get_best_bound() == Approx(0.));
        CHECK(model.get_reason() == NodeLimit);
    }
}

TEST_CASE("An infeasible adversarial model is not robust infeasibility", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Continuous, 1.);
    const auto row = model.add_ctr(x >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0.);
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(FailedSeparation(Infeasible, Proved)));
    model.optimize();

    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == NotSpecified);
    CHECK(model.get_n_solutions() == 0);
}

TEST_CASE("A stopped feasibility separator cannot authorize optimality separation", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1.);
    const auto y = model.add_var(0., 1., Continuous, 1.);
    const auto row = model.add_ctr(x + y >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0.);
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    unsigned int optimality_calls = 0;
    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(StoppedFeasibilitySeparation())
                  .add_separation(CountingOptimalitySeparation(optimality_calls)));
    model.optimize();

    CHECK(optimality_calls == 0);
    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == TimeLimit);
    CHECK(model.get_n_solutions() == 0);
}

TEST_CASE("CCG retains a certified incumbent after a later adversarial timeout", "[robust][ccg]") {
    Env env;
    Model model(env), uncertainty(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    const auto y = model.add_var(0., 1., Continuous, 2., "y");
    const auto row = model.add_ctr(x + y >= 0.);
    const auto u = uncertainty.add_var(0., 1., Binary, 0.);
    Robust::Description robust(uncertainty);
    robust.set_uncertain_rhs(row, u);
    Bilevel::Description stages(env);
    stages.make_lower_level(y);
    stages.make_lower_level(row);

    model.use(Robust::ColumnAndConstraintGeneration(robust, stages)
                  .with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
                  .add_separation(TwoStepSeparation(u)));
    model.optimize();

    CHECK(model.get_status() == Feasible);
    CHECK(model.get_reason() == TimeLimit);
    CHECK(model.get_best_obj() == Approx(2.));
    CHECK(model.get_best_bound() == Approx(1.));
    CHECK(model.get_var_primal(x) == Approx(0.));
    CHECK(model.get_n_solutions() == 1);
}
