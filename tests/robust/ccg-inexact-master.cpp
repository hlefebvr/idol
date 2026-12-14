#include <catch2/catch_all.hpp>
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/Standard.h"
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/InexactMaster.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/general/optimizers/LambdaOptimizer/Optimizers_LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"

using namespace Catch::literals;
using namespace idol;

namespace {

struct MasterLog {
    std::vector<SolutionStatus> statuses;
    std::vector<double> relative_gaps;
    std::vector<double> time_limits;
};

// A master optimizer that behaves like an inexact MIP solver, deterministically. It enumerates the integer first-stage
// variable x and, given its relative gap g, returns the worst solution within the gap (value m with m - m* <= g |m|)
// and the bound m*. With a time limit below 0.5, it finds nothing; below 1, it stops with its worst solution and a
// weak bound m* - 1.
class ScriptedMasterOptimizer : public Optimizers::LambdaOptimizer {
    Var m_x;
    MasterLog* m_log;
public:
    ScriptedMasterOptimizer(const Model& t_model, Var t_x, MasterLog* t_log)
        : Optimizers::LambdaOptimizer(t_model, [](LambdaContext&) {}), m_x(std::move(t_x)), m_log(t_log) {}

    void validate_edit(ModelEdit, const Var* = nullptr, const Ctr* = nullptr) const override {}
protected:
    void add(const Var&) override {}
    void add(const Ctr&) override {}
    void remove(const Var&) override {}
    void remove(const Ctr&) override {}
    void update_ctr_rhs(const Ctr&) override {}

    void hook_optimize() override {

        clear_solution();

        const auto& master = parent();
        const double gap = get_tol_mip_relative_gap();
        const double time_limit = get_param_time_limit();
        m_log->relative_gaps.push_back(gap);
        m_log->time_limits.push_back(time_limit);

        if (time_limit < .5) {
            set_status(Unknown);
            set_reason(TimeLimit);
            m_log->statuses.push_back(Unknown);
            return;
        }

        struct Candidate { double value; std::vector<std::pair<Var, double>> values; };
        std::vector<Candidate> candidates;
        for (int value = (int) master.get_var_lb(m_x) ; value <= (int) master.get_var_ub(m_x) ; ++value) {
            auto copy = master.copy();
            copy.set_var_lb(m_x, value);
            copy.set_var_ub(m_x, value);
            copy.use(GLPK());
            copy.optimize();
            if (copy.get_status() != Optimal) {
                continue;
            }
            Candidate candidate { copy.get_best_obj(), {} };
            for (const auto& var : master.vars()) {
                candidate.values.emplace_back(var, copy.get_var_primal(var));
            }
            candidates.emplace_back(std::move(candidate));
        }

        if (candidates.empty()) {
            set_status(Infeasible);
            set_reason(Proved);
            m_log->statuses.push_back(Infeasible);
            return;
        }

        double optimum = Inf;
        for (const auto& candidate : candidates) { optimum = std::min(optimum, candidate.value); }

        const bool stopped = time_limit < 1.;
        const Candidate* chosen = nullptr;
        for (const auto& candidate : candidates) {
            const bool within_gap = stopped || candidate.value - optimum <= gap * std::abs(candidate.value) + 1e-9;
            if (within_gap && (!chosen || candidate.value >= chosen->value)) {
                chosen = &candidate;
            }
        }

        for (const auto& [var, value] : chosen->values) {
            set_var_primal(var, value);
        }
        set_best_obj(chosen->value);
        set_best_bound(stopped ? optimum - 1. : optimum);
        set_status(stopped ? Feasible : Optimal);
        set_reason(stopped ? TimeLimit : Proved);
        m_log->statuses.push_back(get_status());
    }
};

class ScriptedMaster : public OptimizerFactoryWithDefaultParameters<ScriptedMaster> {
    Var m_x;
    MasterLog* m_log;
public:
    ScriptedMaster(Var t_x, MasterLog& t_log) : m_x(std::move(t_x)), m_log(&t_log) {}
    [[nodiscard]] OptimizerFactory* clone() const override { return new ScriptedMaster(*this); }
protected:
    [[nodiscard]] Optimizer* create(const Model& t_model) const override { return new ScriptedMasterOptimizer(t_model, m_x, m_log); }
};

struct SeparationLog {
    std::vector<double> lower_bounds;
    std::vector<double> upper_bounds;
    std::vector<double> first_stage;
};

// min c + x + max_{u in [0, U]} min_{y >= 0} { 2y : x + y >= u }, x integer in [0, X]: the robust value of x is
// c + x + 2 max(0, U - x). The separation is exact; when the master solution is violated, it adds the scenario
// u = min(U, x + step) if it is violated, and u = U otherwise.
class AnalyticSeparation final : public Robust::CCG::Separation {
    Var m_x, m_u;
    double m_constant, m_max_u, m_step;
    SeparationLog* m_log;
public:
    AnalyticSeparation(Var t_x, Var t_u, double t_constant, double t_max_u, double t_step, SeparationLog& t_log)
        : m_x(std::move(t_x)), m_u(std::move(t_u)), m_constant(t_constant), m_max_u(t_max_u), m_step(t_step), m_log(&t_log) {}
    Separation* clone() const override { return new AnalyticSeparation(*this); }
protected:
    [[nodiscard]] double value(double t_x, double t_u) const { return m_constant + t_x + 2. * std::max(0., t_u - t_x); }

    void operator()() override {
        const double x = std::round(get_master_solution().get(m_x));
        const double master_value = get_master_solution().objective_value();
        m_log->lower_bounds.push_back(get_parent().get_best_bound());
        m_log->upper_bounds.push_back(get_parent().get_best_obj());
        m_log->first_stage.push_back(x);

        submit_upper_bound(value(x, m_max_u));
        set_status(Optimal, Proved);

        const double tolerance = get_parent().get_tol_optimality();
        if (value(x, m_max_u) <= master_value + tolerance) {
            return;
        }
        const double partial = std::min(m_max_u, x + m_step);
        PrimalPoint scenario;
        scenario.set(m_u, value(x, partial) > master_value + tolerance ? partial : m_max_u);
        add_scenario(std::move(scenario));
    }
};

struct Instance {
    Env env;
    Model model { env };
    Model uncertainty { env };
    std::unique_ptr<Robust::Description> robust;
    Bilevel::Description stages { env };
    double constant, max_x, max_u;
    Var x, y, u;
    Ctr row;

    Instance(double t_constant, double t_max_x, double t_max_u)
        : constant(t_constant), max_x(t_max_x), max_u(t_max_u),
          x(model.add_var(0., t_max_x, Integer, 1., "x")),
          y(model.add_var(0., Inf, Continuous, 2., "y")),
          u(uncertainty.add_var(0., t_max_u, Integer, 0., "u")),
          row(model.add_ctr(x + y >= 0., "row")) {
        model.set_obj_const(t_constant);
        robust = std::make_unique<Robust::Description>(uncertainty);
        robust->set_uncertain_rhs(row, u);
        stages.make_lower_level(y);
        stages.make_lower_level(row);
    }

    [[nodiscard]] double optimum() const {
        double result = Inf;
        for (double value = 0. ; value <= max_x ; ++value) {
            result = std::min(result, constant + value + 2. * std::max(0., max_u - value));
        }
        return result;
    }

    const Optimizers::Robust::ColumnAndConstraintGeneration& solve(const Robust::CCG::MasterStrategy& t_strategy,
                                                                   MasterLog& t_master_log,
                                                                   SeparationLog& t_separation_log,
                                                                   double t_step = Inf,
                                                                   const std::vector<double>& t_initial_scenarios = { 0. }) {
        auto ccg = Robust::ColumnAndConstraintGeneration(*robust, stages);
        ccg.with_master_optimizer(ScriptedMaster(x, t_master_log))
           .with_master_strategy(t_strategy)
           .add_separation(AnalyticSeparation(x, u, constant, max_u, t_step, t_separation_log));
        for (const double value : t_initial_scenarios) {
            PrimalPoint initial;
            initial.set(u, value);
            ccg.add_initial_scenario(std::move(initial));
        }
        model.use(ccg);
        model.optimize();
        return model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();
    }
};

}

TEST_CASE("The standard master strategy solves the master problem with its own tolerance", "[robust][ccg][inexact-master]") {
    Instance instance(10., 10., 10.);
    MasterLog master_log;
    SeparationLog separation_log;
    const auto& ccg = instance.solve(Robust::CCG::Standard(), master_log, separation_log);

    CHECK(instance.model.get_status() == Optimal);
    CHECK(instance.model.get_best_obj() == 20_a);
    CHECK(ccg.get_n_iterations() == 1);
    REQUIRE(master_log.relative_gaps.size() == 2);
    CHECK(master_log.relative_gaps[0] == Catch::Approx(1e-4));
}

TEST_CASE("The inexact master exploits when no violated scenario is found, then explores", "[robust][ccg][inexact-master]") {
    Instance instance(10., 10., 10.);
    MasterLog master_log;
    SeparationLog separation_log;
    const auto& ccg = instance.solve(Robust::CCG::InexactMaster().with_initial_relative_gap(.5), master_log, separation_log);
    const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

    // 1. Within the gap 0.5, the master returns x = 10 (value 20) with bound 10. No violated scenario: exploitation.
    // 2. With the gap 0.4 and the valid floor 10, the master returns x = 6 (value 16); the worst case 24 is violated
    //    while the upper bound 20 is far from 16: exploration, and the floor becomes 16.
    // 3. The master bound 20 exceeds the floor 16, so it is valid, and closes the gap.
    CHECK(instance.model.get_status() == Optimal);
    CHECK(instance.model.get_best_obj() == 20_a);
    CHECK(instance.model.get_best_bound() == 20_a);
    CHECK(strategy.get_n_exploitations() == 1);
    CHECK(strategy.get_n_valid_bounds() == 3);
    CHECK(strategy.get_relative_gap() == .4_a);
    CHECK(ccg.get_n_iterations() == 2);

    REQUIRE(master_log.relative_gaps.size() == 3);
    CHECK(master_log.relative_gaps[0] == .5_a);
    CHECK(master_log.relative_gaps[1] == .4_a);
    CHECK(master_log.relative_gaps[2] == .4_a);
    CHECK(separation_log.first_stage == std::vector<double>{ 10., 6. });
    CHECK(separation_log.lower_bounds == std::vector<double>{ 10., 10. });

    // The solution is the certified incumbent (x = 10), not the last master solution (x = 0, value 30).
    CHECK(instance.model.get_var_primal(instance.x) == 10_a);
}

TEST_CASE("A bound obtained with an aggressive floor above the optimum is not used", "[robust][ccg][inexact-master]") {
    Instance instance(10., 10., 10.);
    MasterLog master_log;
    SeparationLog separation_log;
    const auto& ccg = instance.solve(Robust::CCG::InexactMaster().with_initial_relative_gap(.5), master_log, separation_log, Inf, { 0., 8. });
    const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

    // 1. With the scenarios 0 and 8, the master returns x = 0 (value 26, bound 18). Its worst case 30 is violated and
    //    far from the master value: exploration, with the floor 26, above the optimum 20.
    // 2. The master value is then exactly the floor (Proposition 5): its bound 26 does not exceed the floor and is not
    //    a valid lower bound, so the lower bound remains 18.
    REQUIRE(separation_log.lower_bounds.size() >= 3);
    CHECK(separation_log.first_stage[0] == 0_a);
    CHECK(separation_log.lower_bounds[0] == 18_a);
    CHECK(separation_log.lower_bounds[1] == 18_a);
    CHECK(separation_log.lower_bounds[2] == 20_a);

    unsigned int n_solved = 0;
    for (const auto status : master_log.statuses) { n_solved += status == Optimal || status == Feasible; }
    CHECK(strategy.get_n_valid_bounds() == n_solved - 1);

    CHECK(instance.model.get_status() == Optimal);
    CHECK(instance.model.get_best_obj() == 20_a);
    CHECK(instance.model.get_best_bound() == 20_a);
    CHECK(instance.model.get_var_primal(instance.x) == 10_a);
}

TEST_CASE("The inexact master increases the time limit of the master problem", "[robust][ccg][inexact-master]") {
    Instance instance(10., 10., 10.);
    MasterLog master_log;
    SeparationLog separation_log;
    const auto& ccg = instance.solve(Robust::CCG::InexactMaster()
                                             .with_initial_relative_gap(.5)
                                             .with_time_limit(.3, .4), master_log, separation_log);
    const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

    // The first solve finds nothing and is repeated with more time; the second stops with a solution and a weak
    // bound, which is used since there is no floor yet; the exploitation then gives enough time.
    CHECK(instance.model.get_status() == Optimal);
    CHECK(instance.model.get_best_obj() == 20_a);
    REQUIRE(master_log.statuses.size() == 4);
    CHECK(master_log.statuses == std::vector<SolutionStatus>{ Unknown, Feasible, Optimal, Optimal });
    CHECK(master_log.time_limits[0] == .3_a);
    CHECK(master_log.time_limits[1] == .7_a);
    CHECK(master_log.time_limits[2] == 1.1_a);
    CHECK(separation_log.lower_bounds == std::vector<double>{ 9., 10. });
    CHECK(strategy.get_n_exploitations() == 1);
    CHECK(strategy.get_time_limit() == 1.1_a);
}

TEST_CASE("The inexact master converges with valid and monotone lower bounds", "[robust][ccg][inexact-master]") {
    std::mt19937 engine(4242);
    std::uniform_int_distribution<int> constant(1, 30), range(2, 14), step(1, 4), choice(0, 2);
    std::uniform_real_distribution<double> gap(.05, .9), reduction(.3, .9);

    unsigned int n_exploitations = 0, n_invalid_floors = 0, n_master_solves = 0;
    for (unsigned int run = 0 ; run < 120 ; ++run) {
        Instance instance(constant(engine), range(engine), range(engine));
        const double expected = instance.optimum();

        auto strategy = Robust::CCG::InexactMaster()
                .with_initial_relative_gap(gap(engine))
                .with_gap_reduction(reduction(engine))
                .with_aggressive_floor(choice(engine) > 0);
        if (const int frequency = choice(engine) ; frequency < 2) {
            strategy.with_exploitation_frequency(frequency);
        }
        if (choice(engine) == 0) {
            strategy.with_time_limit(.3, .3);
        }

        MasterLog master_log;
        SeparationLog separation_log;
        std::vector<double> initial_scenarios { 0. };
        if (choice(engine) > 0) {
            initial_scenarios.emplace_back(std::uniform_int_distribution<int>(1, (int) instance.max_u)(engine));
        }
        const auto& ccg = instance.solve(strategy, master_log, separation_log, step(engine), initial_scenarios);
        const auto& result = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

        INFO("run " << run);
        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == Catch::Approx(expected));
        CHECK(instance.model.get_best_bound() <= expected + 1e-6);
        for (unsigned int i = 0 ; i < separation_log.lower_bounds.size() ; ++i) {
            CHECK(separation_log.lower_bounds[i] <= expected + 1e-6);
            if (i > 0) {
                CHECK(separation_log.lower_bounds[i] >= separation_log.lower_bounds[i - 1]);
            }
        }

        unsigned int n_solved = 0;
        for (const auto status : master_log.statuses) { n_solved += status == Optimal || status == Feasible; }
        n_master_solves += n_solved;
        n_invalid_floors += n_solved - result.get_n_valid_bounds();
        n_exploitations += result.get_n_exploitations();
    }

    // The runs include master solves whose floor could not be shown valid, and exploitations.
    CHECK(n_invalid_floors > 0);
    CHECK(n_exploitations > 0);
    CHECK(n_master_solves > 0);
}

TEST_CASE("The inexact master validates its configuration and resets its state", "[robust][ccg][inexact-master]") {

    CHECK_THROWS(Robust::CCG::InexactMaster().with_initial_relative_gap(0.));
    CHECK_THROWS(Robust::CCG::InexactMaster().with_initial_relative_gap(1.));
    CHECK_THROWS(Robust::CCG::InexactMaster().with_gap_reduction(1.));
    CHECK_THROWS(Robust::CCG::InexactMaster().with_time_limit(0., 1.));
    CHECK_THROWS(Robust::CCG::InexactMaster().with_initial_relative_gap(.1).with_initial_relative_gap(.2));

    SECTION("the exploration tolerance must be below eps / (1 + eps)") {
        Instance instance(10., 10., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        CHECK_THROWS(instance.solve(Robust::CCG::InexactMaster().with_exploration_tolerance(1e-4), master_log, separation_log));
    }

    SECTION("a second run starts from the initial schedule") {
        Instance instance(10., 10., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        instance.solve(Robust::CCG::InexactMaster().with_initial_relative_gap(.5), master_log, separation_log);
        instance.model.optimize();
        const auto& strategy = instance.model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>()
                .get_master_strategy().as<Robust::CCG::InexactMaster>();
        CHECK(instance.model.get_status() == Optimal);
        CHECK(strategy.get_n_exploitations() == 1);
        REQUIRE(master_log.relative_gaps.size() == 6);
        CHECK(master_log.relative_gaps[3] == .5_a);
    }

    SECTION("the factory copies its configuration") {
        Instance instance(10., 10., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        const auto strategy = Robust::CCG::InexactMaster().with_initial_relative_gap(.5);
        auto factory = Robust::ColumnAndConstraintGeneration(*instance.robust, instance.stages)
                .with_master_strategy(strategy);
        CHECK_THROWS(factory.with_master_strategy(Robust::CCG::Standard()));
    }
}
