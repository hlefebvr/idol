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
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"

using namespace idol;
using Catch::Approx;

namespace {

// A bilevel optimizer for separation problems whose answer is prescribed by a function of the separation model.
class PrescribedBilevelOptimizer : public LambdaOptimizer, public Bilevel::OptimizerInterface {
public:
    explicit PrescribedBilevelOptimizer(const std::function<void(LambdaContext&)>& t_lambda) : LambdaOptimizer(t_lambda) {}
    PrescribedBilevelOptimizer(const PrescribedBilevelOptimizer& t_src) : LambdaOptimizer(t_src) {}
    void set_bilevel_description(const Bilevel::Description&) override {}
    [[nodiscard]] OptimizerFactory* clone() const override { return new PrescribedBilevelOptimizer(*this); }
};

// Separation with prescribed uncertified estimates for deferred certification. On the instance below, the master
// solutions are x = 0, 1, 2, 3 in turn, and the robust value of x is 6 - x.
struct DeferredRecord {
    unsigned int n_calls = 0;
    std::vector<double> certified_x;              // estimated incumbent targeted by each certification
    std::vector<double> best_obj_at_certification; // certified UB of CCG when certification starts
    std::vector<unsigned int> calls_at_certification;
    std::vector<unsigned int> scenarios_at_certification;
    bool interrupt = false;
};

class DeferredTestSeparation final : public Robust::CCG::Separation {
    Var m_x, m_u;
    DeferredRecord* m_record;
    double m_best_estimate = Inf;
    double m_best_x = -1.;
public:
    DeferredTestSeparation(Var t_x, Var t_u, DeferredRecord& t_record) : m_x(std::move(t_x)), m_u(std::move(t_u)), m_record(&t_record) {}
    Separation* clone() const override { return new DeferredTestSeparation(*this); }
protected:
    void initialize() override { m_best_estimate = Inf; m_best_x = -1.; }
    void operator()() override {
        ++m_record->n_calls;
        const double x = std::round(get_master_solution().get(m_x));
        static const double estimates[] = { 9., 3., 5., 3. };
        const double estimate = estimates[(int) x];
        submit_estimated_upper_bound(estimate);
        if (estimate < m_best_estimate) {
            m_best_estimate = estimate;
            m_best_x = x;
        }
        set_status(Feasible, NotSpecified);
        if (x < 3.) {
            PrimalPoint scenario;
            scenario.set(m_u, x + 1.);
            add_scenario(std::move(scenario));
        }
    }
    Certification certify_best_estimate() override {
        m_record->certified_x.push_back(m_best_x);
        m_record->best_obj_at_certification.push_back(get_parent().get_best_obj());
        m_record->calls_at_certification.push_back(m_record->n_calls);
        m_record->scenarios_at_certification.push_back(get_formulation().n_added_scenarios());
        Certification result;
        if (m_record->interrupt) {
            result.status = Feasible;
            result.reason = TimeLimit;
            return result;
        }
        result.status = Optimal;
        result.reason = Proved;
        result.upper_bound = 6. - m_best_x;
        m_best_estimate = *result.upper_bound;
        return result;
    }
};

// min x + max_{u in {0,1}} min_{y >= 0} { 2y : x + y >= u },  x binary; the optimum is 1, at x = 1.
struct GapInstance {
    Env env;
    Model model { env };
    Model uncertainty { env };
    std::unique_ptr<Robust::Description> robust;
    Bilevel::Description stages { env };
    Var x, y, u;
    Ctr row;

    GapInstance()
        : x(model.add_var(0., 1., Binary, 1., "x")),
          y(model.add_var(0., Inf, Continuous, 2., "y")),
          u(uncertainty.add_var(0., 1., Binary, 0., "u")),
          row(model.add_ctr(x + y >= 0., "row")) {
        robust = std::make_unique<Robust::Description>(uncertainty);
        robust->set_uncertain_rhs(row, u);
        stages.make_lower_level(y);
        stages.make_lower_level(row);
    }
};

// Separation answer with the exact worst case, a prescribed gap and the corresponding scenario.
PrescribedBilevelOptimizer gapped_separation(const GapInstance& t_instance, double t_gap) {
    const auto y = t_instance.y;
    const auto u = t_instance.u;
    const auto row = t_instance.row;
    return PrescribedBilevelOptimizer([=](LambdaContext& t_context) {
        // The separation problem reads x + y >= u with x fixed, i.e., y - u >= -x.
        const double x = -t_context.get_model().get_ctr_rhs(row);
        const double recourse = std::max(0., 1. - x);
        const double value = -(x + 2. * recourse);
        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
        t_context.set_best_obj(value);
        t_context.set_best_bound(value - t_gap);
        t_context.set_var_primal(u, 1.);
        t_context.set_var_primal(y, recourse);
    });
}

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

TEST_CASE("CCG retains iteration points in the existing solution index", "[robust][ccg]") {
    GapInstance instance;
    instance.model.set_obj_const(3.);
    auto ccg = Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages);
    ccg.with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
       .add_separation(EnumeratedSeparation(instance.x, instance.u, true))
       .with_iteration_solution_pool();
    instance.model.use(ccg);

    for (int solve = 0; solve < 2; ++solve) {
        instance.model.optimize();
        REQUIRE(instance.model.get_status() == Optimal);
        REQUIRE(instance.model.get_n_solutions() >= 2);
        const auto count = instance.model.get_n_solutions();
        const auto& optimizer = instance.model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
        CHECK(optimizer.selected_solution_is_incumbent());
        CHECK(instance.model.get_var_primal(instance.x) == Approx(1.));
        instance.model.set_solution_index(1);
        CHECK_FALSE(optimizer.selected_solution_is_incumbent());
        CHECK(optimizer.get_selected_iteration_solution().status() == Optimal);
        CHECK(instance.model.get_var_primal(instance.x) == Approx(0.));
        CHECK_THROWS(instance.model.set_solution_index(count));
        instance.model.set_solution_index(0);
        CHECK(instance.model.get_var_primal(instance.x) == Approx(1.));
    }
}

TEST_CASE("CCG honors objective and bound stops without claiming optimality", "[robust][ccg]") {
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

    // Iteration 0 certifies x=0 with value 5 and bound 3; iteration 1 raises the bound to 4.
    // Without stops, CCG proves the optimum 4 at x=1.
    const auto make_ccg = [&]() {
        auto ccg = Robust::ColumnAndConstraintGeneration(robust, stages);
        ccg.with_master_optimizer(GLPK()).add_initial_scenario(PrimalPoint())
           .add_separation(EnumeratedSeparation(x, u, true));
        return ccg;
    };

    SECTION("an incumbent at the objective stop ends the solve") {
        model.use(make_ccg().with_best_obj_stop(5.));
        model.optimize();
        CHECK(model.get_status() == Feasible);
        CHECK(model.get_reason() == ObjLimit);
        CHECK(model.get_best_obj() == Approx(5.));
        CHECK(model.get_best_bound() == Approx(3.));
        CHECK(model.get_var_primal(x) == Approx(0.));
    }

    SECTION("a proved bound at the bound stop ends the solve") {
        model.use(make_ccg().with_best_bound_stop(3.5));
        model.optimize();
        CHECK(model.get_status() == Feasible);
        CHECK(model.get_reason() == ObjLimit);
        CHECK(model.get_best_obj() == Approx(5.));
        CHECK(model.get_best_bound() == Approx(4.));
    }

    SECTION("unreached stops do not change the proof") {
        model.use(make_ccg().with_best_obj_stop(3.5).with_best_bound_stop(10.));
        model.optimize();
        CHECK(model.get_status() == Optimal);
        CHECK(model.get_reason() == Proved);
        CHECK(model.get_best_obj() == Approx(4.));
        CHECK(model.get_best_bound() == Approx(4.));
    }
}

TEST_CASE("CCG submits the separation bound and does not repeat scenarios under a separation gap", "[robust][ccg]") {

    SECTION("an exact separation proves the optimum") {
        GapInstance instance;
        instance.model.use(Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                                   .with_master_optimizer(GLPK())
                                   .add_separation(Robust::CCG::OptimalitySeparation()
                                           .with_bilevel_optimizer(gapped_separation(instance, 0.))));
        instance.model.optimize();
        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == Approx(1.));
        CHECK(instance.model.get_best_bound() == Approx(1.));
    }

    SECTION("a separation gap leaves the certified gap open without a fabricated bound") {
        GapInstance instance;
        instance.model.use(Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                                   .with_master_optimizer(GLPK())
                                   .add_separation(Robust::CCG::OptimalitySeparation()
                                           .with_bilevel_optimizer(gapped_separation(instance, .5)))
                                   .with_iteration_limit(20));
        instance.model.optimize();

        const auto& ccg = instance.model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
        // The certified upper bound is minus the separation's lower bound: 1 + 0.5 at x = 1.
        CHECK(instance.model.get_status() == Feasible);
        CHECK(instance.model.get_reason() == NotSpecified);
        CHECK(instance.model.get_best_obj() == Approx(1.5));
        CHECK(instance.model.get_best_bound() == Approx(1.));
        CHECK(ccg.get_n_scenarios() <= 2);
        CHECK(ccg.get_n_iterations() < 20);
    }
}

TEST_CASE("CCG does not infer an upper bound from a separator that only reports no violation", "[robust][ccg]") {
    GapInstance instance;
    instance.model.use(Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                               .with_master_optimizer(GLPK())
                               .add_initial_scenario(PrimalPoint())
                               .add_separation(FeasibilityOnlySeparation()));
    instance.model.optimize();

    CHECK(instance.model.get_status() != Optimal);
    CHECK(is_pos_inf(instance.model.get_best_obj()));
}

TEST_CASE("Feasibility separation distinguishes small violations from certified feasibility", "[robust][ccg]") {

    // min x + max_{u in {0,1}} min_y { 0 : y >= 5e-6 u, y in [0, 0] }: the scenario u = 1 is infeasible by 5e-6,
    // between the feasibility tolerance (1e-6) and the absolute MIP gap (1e-5).
    const auto make_instance = [](GapInstance& t_instance) {
        t_instance.model.set_var_ub(t_instance.y, 0.);
        t_instance.model.set_var_obj(t_instance.y, 0.);
        t_instance.model.set_mat_coeff(t_instance.row, t_instance.x, 0.);
        t_instance.robust->set_uncertain_rhs(t_instance.row, 5e-6 * t_instance.u);
    };

    SECTION("a lower bound below the tolerance does not certify feasibility") {
        GapInstance instance;
        make_instance(instance);
        const auto u = instance.u;
        const auto separation = PrescribedBilevelOptimizer([u](LambdaContext& t_context) {
            // Incumbent u = 0 with zero slack; lower bound -5e-6, within the absolute MIP gap.
            t_context.set_status(Optimal);
            t_context.set_reason(Proved);
            t_context.set_best_obj(0.);
            t_context.set_best_bound(-5e-6);
            t_context.set_var_primal(u, 0.);
        });
        instance.model.use(Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                                   .with_master_optimizer(GLPK())
                                   .add_separation(Robust::CCG::FeasibilitySeparation()
                                           .with_bilevel_optimizer(separation)
                                           .with_bounds_on_slack_variables(false)));
        instance.model.optimize();
        CHECK(instance.model.get_status() != Optimal);
    }

    SECTION("an incumbent below the tolerance proves robust infeasibility") {
        GapInstance instance;
        make_instance(instance);
        const auto u = instance.u;
        const auto separation = PrescribedBilevelOptimizer([u](LambdaContext& t_context) {
            t_context.set_status(Optimal);
            t_context.set_reason(Proved);
            t_context.set_best_obj(-5e-6);
            t_context.set_best_bound(-5e-6);
            t_context.set_var_primal(u, 1.);
        });
        instance.model.use(Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                                   .with_master_optimizer(GLPK())
                                   .add_separation(Robust::CCG::FeasibilitySeparation()
                                           .with_bilevel_optimizer(separation)
                                           .with_bounds_on_slack_variables(false)));
        instance.model.optimize();
        CHECK(instance.model.get_status() == Infeasible);
        CHECK(instance.model.get_reason() == Proved);
    }
}

// min x + max_{u in {0,...,3}} min_{y >= 0} { 2y : x + y >= u }, x integer in [0, 3]: the robust value is 6 - x.
struct DeferredInstance {
    Env env;
    Model model { env };
    Model uncertainty { env };
    std::unique_ptr<Robust::Description> robust;
    Bilevel::Description stages { env };
    Var x, y, u;
    Ctr row;

    DeferredInstance()
        : x(model.add_var(0., 3., Integer, 1., "x")),
          y(model.add_var(0., Inf, Continuous, 2., "y")),
          u(uncertainty.add_var(0., 3., Integer, 0., "u")),
          row(model.add_ctr(x + y >= 0., "row")) {
        robust = std::make_unique<Robust::Description>(uncertainty);
        robust->set_uncertain_rhs(row, u);
        stages.make_lower_level(y);
        stages.make_lower_level(row);
    }

    void use(DeferredRecord& t_record) {
        PrimalPoint initial;
        initial.set(u, 0.);
        model.use(Robust::ColumnAndConstraintGeneration(*robust, stages)
                          .with_master_optimizer(GLPK())
                          .add_initial_scenario(initial)
                          .add_separation(DeferredTestSeparation(x, u, t_record)));
    }
};

TEST_CASE("CCG certifies the best estimated incumbent when the estimated gap closes", "[robust][ccg]") {

    SECTION("a too optimistic estimate is replaced, then the best estimate is certified") {
        DeferredInstance instance;
        DeferredRecord record;
        instance.use(record);
        instance.model.optimize();

        const auto& ccg = instance.model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
        REQUIRE(record.certified_x.size() == 2);

        // The estimated gap closes after the master solve at x = 3 (LB = 3, estimate 3 at x = 1), before separating it:
        // the certification targets x = 1, not the last master solution, and no estimate was exposed as certified.
        CHECK(record.certified_x[0] == Approx(1.));
        CHECK(record.calls_at_certification[0] == 3);
        CHECK(is_pos_inf(record.best_obj_at_certification[0]));

        // The certified value 5 replaces the estimate; scenarios are preserved and the algorithm continues.
        CHECK(record.best_obj_at_certification[1] == Approx(5.));
        CHECK(record.scenarios_at_certification[1] == record.scenarios_at_certification[0]);
        CHECK(record.certified_x[1] == Approx(3.));

        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == Approx(3.));
        CHECK(instance.model.get_best_bound() == Approx(3.));
        CHECK(instance.model.get_var_primal(instance.x) == Approx(3.));
        CHECK(ccg.get_n_certifications() == 2);
    }

    SECTION("an interrupted certification stops without proof") {
        DeferredInstance instance;
        DeferredRecord record;
        record.interrupt = true;
        instance.use(record);
        instance.model.optimize();

        CHECK(record.certified_x.size() == 1);
        CHECK(instance.model.get_status() == Unknown);
        CHECK(instance.model.get_reason() == TimeLimit);
        CHECK(is_pos_inf(instance.model.get_best_obj()));
    }
}

namespace {

// Always returns the worst scenario u = 3 with a loose upper bound (robust value + 1), whether violated or not.
class StubbornSeparation final : public Robust::CCG::Separation {
    Var m_x, m_u;
public:
    StubbornSeparation(Var t_x, Var t_u) : m_x(std::move(t_x)), m_u(std::move(t_u)) {}
    Separation* clone() const override { return new StubbornSeparation(*this); }
protected:
    void operator()() override {
        const double x = std::round(get_master_solution().get(m_x));
        submit_upper_bound(x + 2. * std::max(0., 3. - x) + 1.);
        PrimalPoint scenario;
        scenario.set(m_u, 3.);
        add_scenario(std::move(scenario));
        set_status(Optimal, Proved);
    }
};

}

TEST_CASE("A scenario that does not change the master problem is not repeated", "[robust][ccg]") {

    // min x + max_{u in {0..3}} min { 2y : x + y >= u, y >= 0 }, x integer in [0, 3]. With Benders cuts, the cut of
    // u = 3 is tight at x = 3 from the second iteration on: returning u = 3 again changes nothing, and since the upper
    // bound is loose, the run must stop without proof instead of solving the same master problem again.
    DeferredInstance instance;
    PrimalPoint initial;
    initial.set(instance.u, 0.);
    instance.model.use(Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                               .with_master_optimizer(GLPK())
                               .with_scenario_strategy(Robust::CCG::BendersCuts())
                               .with_iteration_limit(50)
                               .add_initial_scenario(initial)
                               .add_separation(StubbornSeparation(instance.x, instance.u)));
    instance.model.optimize();

    const auto& ccg = instance.model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
    CHECK(instance.model.get_status() == Feasible);
    CHECK(instance.model.get_reason() == NotSpecified);
    CHECK(ccg.get_n_iterations() <= 2);
    CHECK(instance.model.get_best_bound() == Approx(3.));
    CHECK(instance.model.get_best_obj() == Approx(4.));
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

TEST_CASE("CCG pool keeps master points when robust infeasibility is proved", "[robust][ccg]") {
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
                  .add_separation(EnumeratedSeparation(x, u, false))
                  .with_iteration_solution_pool());
    model.optimize();
    CHECK(model.get_status() == Infeasible);
    REQUIRE(model.get_n_solutions() == 1);
    const auto& optimizer = model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
    CHECK_FALSE(optimizer.selected_solution_is_incumbent());
    CHECK(optimizer.get_selected_iteration_solution().status() == Optimal);
    CHECK(model.get_var_primal(x) == Approx(0.));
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
