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
    std::vector<double> absolute_gaps;
    std::vector<double> time_limits;
    std::vector<double> floors;          // right-hand side of the floor constraint, -Inf without floor
    std::vector<unsigned int> n_ctrs;

    // Whether two consecutive solves were given exactly the same master problem and parameters.
    [[nodiscard]] bool has_repeated_solve() const {
        for (unsigned int i = 1 ; i < statuses.size() ; ++i) {
            if (relative_gaps[i] == relative_gaps[i - 1] && absolute_gaps[i] == absolute_gaps[i - 1]
                && time_limits[i] == time_limits[i - 1] && floors[i] == floors[i - 1] && n_ctrs[i] == n_ctrs[i - 1]) {
                return true;
            }
        }
        return false;
    }
};

// A master optimizer that behaves like an inexact MIP solver, deterministically. It enumerates the integer first-stage
// variable x and, given its relative gap g, returns the worst solution within the gap (value m with m - m* <= g |m|)
// and the bound m*. Like a MIP solver, it also stops if m - m* <= a, where a is its absolute gap. With a time limit
// below 0.5, it finds nothing; below 1, it stops with its worst solution and a weak bound m* - 1.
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
        const double absolute_gap = get_tol_mip_absolute_gap();
        const double time_limit = get_param_time_limit();
        m_log->relative_gaps.push_back(gap);
        m_log->absolute_gaps.push_back(absolute_gap);
        m_log->time_limits.push_back(time_limit);
        double floor = -Inf;
        for (const auto& ctr : master.ctrs()) {
            if (ctr.name() == "inexact_master_floor") {
                floor = master.get_ctr_rhs(ctr);
            }
        }
        m_log->floors.push_back(floor);
        m_log->n_ctrs.push_back(master.ctrs().size());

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
            const bool within_gap = stopped || candidate.value - optimum <= std::max(gap * std::abs(candidate.value), absolute_gap) + 1e-9;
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
    std::vector<double> certified_first_stage;          // deferred certifications
    std::vector<double> lower_bounds_at_certification;
};

struct SeparationOptions {
    double step = Inf;              // partial scenarios u = x + step
    double upper_bound_offset = 0.; // a loose (but valid) upper bound: value + offset
    bool deferred = false;          // submit estimates, certified later
    bool interrupt_certification = false;
};

// min c + x + max_{u in [0, U]} min_{y >= 0} { 2y : x + y >= u }, x integer in [0, X]: the robust value of x is
// c + x + 2 max(0, U - x). The separation is exact; when the master solution is violated, it adds the scenario
// u = min(U, x + step) if it is violated, and u = U otherwise.
// With the deferred option, the robust value is submitted as an uncertified estimate, and certified on request.
class AnalyticSeparation final : public Robust::CCG::Separation {
    Var m_x, m_u;
    double m_constant, m_max_u;
    SeparationOptions m_options;
    SeparationLog* m_log;
    double m_best_estimate = Inf;
    double m_best_x = -1.;
public:
    AnalyticSeparation(Var t_x, Var t_u, double t_constant, double t_max_u, SeparationOptions t_options, SeparationLog& t_log)
        : m_x(std::move(t_x)), m_u(std::move(t_u)), m_constant(t_constant), m_max_u(t_max_u), m_options(t_options), m_log(&t_log) {}
    Separation* clone() const override { return new AnalyticSeparation(*this); }
protected:
    [[nodiscard]] double value(double t_x, double t_u) const { return m_constant + t_x + 2. * std::max(0., t_u - t_x); }

    void initialize() override { m_best_estimate = Inf; m_best_x = -1.; }

    Certification certify_best_estimate() override {
        m_log->certified_first_stage.push_back(m_best_x);
        m_log->lower_bounds_at_certification.push_back(get_parent().get_best_bound());
        Certification result;
        if (m_options.interrupt_certification) {
            result.status = Feasible;
            result.reason = TimeLimit;
            return result;
        }
        result.status = Optimal;
        result.reason = Proved;
        result.upper_bound = value(m_best_x, m_max_u);
        return result;
    }

    void operator()() override {
        const double x = std::round(get_master_solution().get(m_x));
        const double master_value = get_master_solution().objective_value();
        m_log->lower_bounds.push_back(get_parent().get_best_bound());
        m_log->upper_bounds.push_back(get_parent().get_best_obj());
        m_log->first_stage.push_back(x);

        const double robust_value = value(x, m_max_u);
        if (m_options.deferred) {
            submit_estimated_upper_bound(robust_value);
            if (robust_value < m_best_estimate) {
                m_best_estimate = robust_value;
                m_best_x = x;
            }
            set_status(Feasible, NotSpecified);
        } else {
            submit_upper_bound(robust_value + m_options.upper_bound_offset);
            set_status(Optimal, Proved);
        }

        const double tolerance = get_parent().get_tol_optimality();
        if (value(x, m_max_u) <= master_value + tolerance) {
            return;
        }
        const double partial = std::min(m_max_u, x + m_options.step);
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
                                                                   const SeparationOptions& t_options = {},
                                                                   const std::vector<double>& t_initial_scenarios = { 0. },
                                                                   const ScriptedMaster* t_master = nullptr) {
        auto ccg = Robust::ColumnAndConstraintGeneration(*robust, stages);
        ccg.with_master_optimizer(t_master ? *t_master : ScriptedMaster(x, t_master_log))
           .with_master_strategy(t_strategy)
           .add_separation(AnalyticSeparation(x, u, constant, max_u, t_options, t_separation_log));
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

TEST_CASE("The standard master strategy solves the master problem with the tolerance CCG gives it", "[robust][ccg][inexact-master]") {
    Instance instance(10., 10., 10.);
    MasterLog master_log;
    SeparationLog separation_log;
    const auto& ccg = instance.solve(Robust::CCG::Standard(), master_log, separation_log);

    CHECK(instance.model.get_status() == Optimal);
    CHECK(instance.model.get_best_obj() == 20_a);
    CHECK(ccg.get_n_iterations() == 1);
    REQUIRE(master_log.relative_gaps.size() == 2);
    CHECK(master_log.relative_gaps[0] == Catch::Approx(instance.model.optimizer().get_tol_mip_relative_gap() / 10.));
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
    const auto& ccg = instance.solve(Robust::CCG::InexactMaster().with_initial_relative_gap(.5), master_log, separation_log, {}, { 0., 8. });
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
    std::uniform_int_distribution<int> constant(-30, 30), range(2, 14), step(1, 4), choice(0, 2);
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
        SeparationOptions options;
        options.step = step(engine);

        // Master tolerances that are tighter than, looser than (relative), or looser than (absolute) those of CCG.
        static const std::pair<double, double> master_tolerances[] = { { 1e-6, 1e-7 }, { 1e-2, 1e-5 }, { 1e-4, 1. } };
        const auto [master_relative_gap, master_absolute_gap] = master_tolerances[choice(engine)];
        ScriptedMaster master(instance.x, master_log);
        master.with_tol_mip_relative_gap(master_relative_gap).with_tol_mip_absolute_gap(master_absolute_gap);

        const auto& ccg = instance.solve(strategy, master_log, separation_log, options, initial_scenarios, &master);
        const auto& result = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

        INFO("run " << run << ", constant " << instance.constant << ", master gaps " << master_relative_gap << " " << master_absolute_gap);
        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == Catch::Approx(expected).margin(1e-6));
        CHECK(instance.model.get_best_bound() <= expected + 1e-6);

        // Certified bounds are valid and monotone throughout.
        for (unsigned int i = 0 ; i < separation_log.lower_bounds.size() ; ++i) {
            CHECK(separation_log.lower_bounds[i] <= expected + 1e-6);
            CHECK(separation_log.upper_bounds[i] >= expected - 1e-6);
            if (i > 0) {
                CHECK(separation_log.lower_bounds[i] >= separation_log.lower_bounds[i - 1]);
                CHECK(separation_log.upper_bounds[i] <= separation_log.upper_bounds[i - 1]);
            }
        }

        // No master problem is solved twice in a row with the same data and parameters, and the parameters of the
        // master optimizer are restored.
        CHECK_FALSE(master_log.has_repeated_solve());
        const auto& master_optimizer = ccg.get_formulation().master().optimizer();
        CHECK(master_optimizer.get_tol_mip_relative_gap() == master_relative_gap);
        CHECK(master_optimizer.get_tol_mip_absolute_gap() == master_absolute_gap);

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

TEST_CASE("The inexact master tightens the gaps beyond loose master tolerances", "[robust][ccg][inexact-master]") {

    SECTION("relative gap of the master optimizer looser than that of CCG") {
        // With the scenarios 0 and 10, the master value of x is 120 - x, minimal at x = 10. Within a relative gap
        // of 0.01, the master optimizer may return x = 9 (value 111), which is never improved by a new scenario.
        Instance instance(100., 10., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        ScriptedMaster master(instance.x, master_log);
        master.with_tol_mip_relative_gap(1e-2);
        const auto& ccg = instance.solve(Robust::CCG::InexactMaster(), master_log, separation_log, {}, { 0., 10. }, &master);
        const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == 110_a);
        CHECK(instance.model.get_var_primal(instance.x) == 10_a);
        CHECK(master_log.relative_gaps.back() < 1e-2);
        CHECK(strategy.get_relative_gap() >= instance.model.optimizer().get_tol_mip_relative_gap() / 2. - 1e-12);
        CHECK(ccg.get_formulation().master().optimizer().get_tol_mip_relative_gap() == 1e-2);
        CHECK_FALSE(master_log.has_repeated_solve());
    }

    SECTION("absolute gap of the master optimizer, with an optimal value of zero") {
        // The master value of x is 10 - x, minimal (zero) at x = 10. With an absolute gap of 1.5, the master optimizer
        // may return x = 9 (value 1) whatever its relative gap.
        Instance instance(-10., 10., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        ScriptedMaster master(instance.x, master_log);
        master.with_tol_mip_absolute_gap(1.5);
        const auto& ccg = instance.solve(Robust::CCG::InexactMaster(), master_log, separation_log, {}, { 0., 10. }, &master);
        const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == Catch::Approx(0.).margin(1e-9));
        CHECK(instance.model.get_var_primal(instance.x) == 10_a);
        CHECK(master_log.absolute_gaps.front() == 1.5_a);
        CHECK(master_log.absolute_gaps.back() < 1.);
        CHECK(strategy.get_n_exploitations() >= 2);
        CHECK(ccg.get_formulation().master().optimizer().get_tol_mip_absolute_gap() == 1.5_a);
    }

    SECTION("negative objective values") {
        Instance instance(-30., 10., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        ScriptedMaster master(instance.x, master_log);
        master.with_tol_mip_relative_gap(.05);
        instance.solve(Robust::CCG::InexactMaster().with_initial_relative_gap(.5), master_log, separation_log, {}, { 0. }, &master);

        CHECK(instance.model.get_status() == Optimal);
        CHECK(instance.model.get_best_obj() == -20_a);
        CHECK(instance.model.get_best_bound() == Catch::Approx(-20.).margin(1e-6));
    }
}

TEST_CASE("The inexact master stops exploiting when no progress is possible", "[robust][ccg][inexact-master]") {

    SECTION("exploitation up to the accuracy limit, with a separation that cannot close the gap") {
        // The separation reports the valid but loose upper bound value + 1, so that the gap never closes. Without
        // violated scenario, the strategy exploits until the master problem is solved at its target accuracy, then
        // the run stops without proof.
        Instance instance(10., 10., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        SeparationOptions options;
        options.upper_bound_offset = 1.;
        const auto& ccg = instance.solve(Robust::CCG::InexactMaster(), master_log, separation_log, options, { 0., 10. });
        const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

        CHECK(instance.model.get_status() == Feasible);
        CHECK(instance.model.get_reason() == NotSpecified);
        CHECK(instance.model.get_best_obj() == 21_a);
        CHECK(instance.model.get_best_bound() == 20_a);

        // The number of exploitations is the number of reductions needed to reach both target gaps.
        const double ccg_relative_gap = instance.model.optimizer().get_tol_mip_relative_gap();
        const double relative_target = std::min(ccg_relative_gap / 10., ccg_relative_gap / 2.);
        const double absolute_target = std::min(master_log.absolute_gaps.front(), instance.model.optimizer().get_tol_mip_absolute_gap() / 2.);
        unsigned int expected = 0;
        for (double relative = .02, absolute = master_log.absolute_gaps.front() ; relative > relative_target || absolute > absolute_target ; ++expected) {
            relative = std::max(relative * .8, relative_target);
            absolute = std::max(absolute * .8, absolute_target);
        }
        CHECK(strategy.get_n_exploitations() == expected);
        CHECK(master_log.statuses.size() == expected + 1);
        CHECK(strategy.get_relative_gap() == Catch::Approx(relative_target));
        CHECK_FALSE(master_log.has_repeated_solve());
    }

    SECTION("no exploitation is triggered when it would change nothing") {
        // The master problem is solved at the target accuracy from the start, with a valid floor: even with an
        // exploitation frequency of 0, and when the master value is close to the upper bound, there is nothing to
        // exploit.
        unsigned int n_runs = 0;
        for (const double constant : { -12., 0., 10. }) {
            for (const double range : { 4., 8., 12. }) {
                for (const double step : { 1., 2., Inf }) {
                    Instance instance(constant, range, range - 1.);
                    MasterLog master_log;
                    SeparationLog separation_log;
                    ScriptedMaster master(instance.x, master_log);
                    master.with_tol_mip_relative_gap(1e-6).with_tol_mip_absolute_gap(1e-7);
                    SeparationOptions options;
                    options.step = step;
                    const auto& ccg = instance.solve(Robust::CCG::InexactMaster()
                                                             .with_initial_relative_gap(1e-6)
                                                             .with_aggressive_floor(false)
                                                             .with_exploitation_frequency(0),
                                                     master_log, separation_log, options, { 0. }, &master);
                    const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

                    INFO("constant " << constant << ", range " << range << ", step " << step);
                    CHECK(instance.model.get_status() == Optimal);
                    CHECK(instance.model.get_best_obj() == Catch::Approx(instance.optimum()).margin(1e-6));
                    CHECK(strategy.get_n_exploitations() == 0);
                    ++n_runs;
                }
            }
        }
        CHECK(n_runs == 27);
    }
}

TEST_CASE("The inexact master is preferred to an early deferred certification", "[robust][ccg][inexact-master]") {

    // The first master solutions are poor (x = 15, value 25; then x = 9). Without violated scenario, the master
    // problem is solved more accurately instead of certifying the estimate; the estimated incumbent x = 10 is certified
    // once, when the lower bound reaches its estimate.
    Instance instance(10., 15., 10.);
    MasterLog master_log;
    SeparationLog separation_log;
    SeparationOptions options;
    options.deferred = true;
    const auto& ccg = instance.solve(Robust::CCG::InexactMaster().with_initial_relative_gap(.6), master_log, separation_log, options);
    const auto& strategy = ccg.get_master_strategy().as<Robust::CCG::InexactMaster>();

    CHECK(instance.model.get_status() == Optimal);
    CHECK(instance.model.get_best_obj() == 20_a);
    CHECK(instance.model.get_var_primal(instance.x) == 10_a);
    CHECK(ccg.get_n_certifications() == 1);
    REQUIRE(separation_log.certified_first_stage.size() == 1);
    CHECK(separation_log.certified_first_stage[0] == 10_a);
    CHECK(separation_log.lower_bounds_at_certification[0] == 20_a);
    CHECK(strategy.get_n_exploitations() > 1);

    // The first separation reports no violated scenario for x = 15 while the estimated gap is open: no certification.
    CHECK(separation_log.first_stage[0] == 15_a);

    // No estimate is ever reported as a certified upper bound.
    for (const double upper_bound : separation_log.upper_bounds) {
        CHECK(is_pos_inf(upper_bound));
    }
}

TEST_CASE("Interrupted master solves and certifications end the inexact run without proof", "[robust][ccg][inexact-master]") {

    SECTION("the master optimizer stops at its own time limit") {
        // The strategy limit grows from 0.3 to the limit of the master optimizer, 0.7, at which the master problem is
        // stopped: this ends the run.
        Instance instance(10., 10., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        ScriptedMaster master(instance.x, master_log);
        master.with_time_limit(.7);
        const auto& ccg = instance.solve(Robust::CCG::InexactMaster().with_time_limit(.3, .4), master_log, separation_log, {}, { 0. }, &master);

        CHECK(master_log.statuses == std::vector<SolutionStatus>{ Unknown, Feasible });
        CHECK(instance.model.get_status() == Unknown);
        CHECK(instance.model.get_reason() == TimeLimit);
        CHECK(is_pos_inf(instance.model.get_best_obj()));
        CHECK(instance.model.get_best_bound() <= 20.);
        CHECK(ccg.get_formulation().master().optimizer().get_param_time_limit() == .7_a);
    }

    SECTION("a deferred certification is interrupted") {
        Instance instance(10., 15., 10.);
        MasterLog master_log;
        SeparationLog separation_log;
        SeparationOptions options;
        options.deferred = true;
        options.interrupt_certification = true;
        const auto& ccg = instance.solve(Robust::CCG::InexactMaster().with_initial_relative_gap(.6), master_log, separation_log, options);

        CHECK(ccg.get_n_certifications() == 1);
        CHECK(instance.model.get_status() == Unknown);
        CHECK(instance.model.get_reason() == TimeLimit);
        CHECK(is_pos_inf(instance.model.get_best_obj()));
        CHECK(instance.model.get_best_bound() <= 20. + 1e-6);
    }
}
