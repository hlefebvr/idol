#include <catch2/catch_all.hpp>
#include <memory>
#include <utility>
#include <vector>

#include "idol/modeling.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeWithCGInfo.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/SubProblem.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/FullModelMIP.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"

using namespace idol;

namespace {

struct Observations {
    unsigned int checkpoint = 0;
    unsigned int temporary_invalid = 0;
    unsigned int temporary_incumbent = 0;
    unsigned int final_incumbent = 0;
};

class ObserveCallback : public Callback {
    Var m_var;
    std::shared_ptr<Observations> m_observations;
    bool m_submit_candidate;
public:
    ObserveCallback(Var t_var, std::shared_ptr<Observations> t_observations, bool t_submit_candidate)
        : m_var(t_var), m_observations(std::move(t_observations)), m_submit_candidate(t_submit_candidate) {}

    void operator()(CallbackEvent t_event) override {
        if (t_event == RootCheckpoint) ++m_observations->checkpoint;
        if (t_event == InvalidSolution && is_temporary_point()) {
            ++m_observations->temporary_invalid;
            if (m_submit_candidate) {
                PrimalPoint candidate;
                candidate.set(m_var, 1.);
                submit_heuristic_solution(candidate);
            }
        }
        if (t_event == IncumbentSolution && is_temporary_point()) {
            ++m_observations->temporary_incumbent;
        }
        if (t_event == IncumbentSolution && !is_temporary_point()) {
            ++m_observations->final_incumbent;
        }
    }
};

class ObserveFactory : public CallbackFactory {
    Var m_var;
    std::shared_ptr<Observations> m_observations;
    bool m_submit_candidate;
public:
    ObserveFactory(Var t_var, std::shared_ptr<Observations> t_observations, bool t_submit_candidate = true)
        : m_var(t_var), m_observations(std::move(t_observations)), m_submit_candidate(t_submit_candidate) {}

    Callback* operator()() override { return new ObserveCallback(m_var, m_observations, m_submit_candidate); }
    CallbackFactory* clone() const override { return new ObserveFactory(*this); }
};

class StopAtCheckpoint : public Callback {
public:
    void operator()(CallbackEvent t_event) override {
        if (t_event == InvalidSolution && is_temporary_point()) { terminate(); }
    }
};

class StopAtCheckpointFactory : public CallbackFactory {
public:
    Callback* operator()() override { return new StopAtCheckpoint(); }
    CallbackFactory* clone() const override { return new StopAtCheckpointFactory(*this); }
};

class StopAfterRootHeuristic : public Callback {
public:
    void operator()(CallbackEvent t_event) override {
        if (t_event == RootCheckpoint) terminate();
    }
};

class StopAfterRootHeuristicFactory : public CallbackFactory {
public:
    Callback* operator()() override { return new StopAfterRootHeuristic(); }
    CallbackFactory* clone() const override { return new StopAfterRootHeuristicFactory(*this); }
};

class StopAfterFractionalRoot : public Callback {
public:
    void operator()(CallbackEvent t_event) override {
        if (t_event == InvalidSolution && !is_temporary_point()) terminate();
    }
};

class StopAfterFractionalRootFactory : public CallbackFactory {
public:
    Callback* operator()() override { return new StopAfterFractionalRoot(); }
    CallbackFactory* clone() const override { return new StopAfterFractionalRootFactory(*this); }
};

struct NestedCallbackObservations {
    double incumbent_value = -1.;
    double relaxation_value = -1.;
};

class SubmitFromInvalid : public BranchAndBoundCallback<DefaultNodeInfo> {
    Var m_var;
public:
    explicit SubmitFromInvalid(Var t_var) : m_var(t_var) {}

    void operator()(CallbackEvent t_event) override {
        if (t_event != InvalidSolution) return;
        auto* info = new DefaultNodeInfo();
        PrimalPoint point;
        point.set(m_var, 1.);
        info->set_primal_solution(std::move(point));
        submit_heuristic_solution(info);
        terminate();
    }
};

class SubmitFromInvalidFactory : public BranchAndBoundCallbackFactory<DefaultNodeInfo> {
    Var m_var;
public:
    explicit SubmitFromInvalidFactory(Var t_var) : m_var(t_var) {}
    BranchAndBoundCallback<DefaultNodeInfo>* operator()() override { return new SubmitFromInvalid(m_var); }
    BranchAndBoundCallbackFactory<DefaultNodeInfo>* clone() const override { return new SubmitFromInvalidFactory(*this); }
};

class ObserveNestedIncumbent : public BranchAndBoundCallback<DefaultNodeInfo> {
    Var m_var;
    std::shared_ptr<NestedCallbackObservations> m_observations;
public:
    ObserveNestedIncumbent(Var t_var, std::shared_ptr<NestedCallbackObservations> t_observations)
        : m_var(t_var), m_observations(std::move(t_observations)) {}

    void operator()(CallbackEvent t_event) override {
        if (t_event == IncumbentSolution)
            m_observations->incumbent_value = node().info().primal_solution().get(m_var);
        if (t_event == InvalidSolution)
            m_observations->relaxation_value = node().info().primal_solution().get(m_var);
    }
};

class ObserveNestedIncumbentFactory : public BranchAndBoundCallbackFactory<DefaultNodeInfo> {
    Var m_var;
    std::shared_ptr<NestedCallbackObservations> m_observations;
public:
    ObserveNestedIncumbentFactory(Var t_var, std::shared_ptr<NestedCallbackObservations> t_observations)
        : m_var(t_var), m_observations(std::move(t_observations)) {}
    BranchAndBoundCallback<DefaultNodeInfo>* operator()() override {
        return new ObserveNestedIncumbent(m_var, m_observations);
    }
    BranchAndBoundCallbackFactory<DefaultNodeInfo>* clone() const override {
        return new ObserveNestedIncumbentFactory(*this);
    }
};

}

TEST_CASE("Root checkpoint calls callbacks on a temporary point and resumes", "[root-checkpoint]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    auto observations = std::make_shared<Observations>();
    auto calls = std::make_shared<unsigned int>(0);
    auto limits = std::make_shared<std::vector<std::pair<unsigned int, double>>>();

    auto node_optimizer = LambdaOptimizer([x, calls, limits](LambdaContext& t_context) {
        ++*calls;
        const auto& optimizer = t_context.get_model().optimizer();
        limits->emplace_back(optimizer.get_param_iteration_limit(), optimizer.get_param_time_limit());
        if (t_context.get_model().optimizer().get_param_iteration_limit() == 1) {
            t_context.set_status(Feasible);
            t_context.set_reason(IterLimit);
            t_context.set_best_obj(.5);
            t_context.set_best_bound(-Inf);
            t_context.set_var_primal(x, .5);
            return;
        }

        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
        t_context.set_best_obj(0.);
        t_context.set_best_bound(0.);
        t_context.set_var_primal(x, 0.);
    });
    node_optimizer.with_iteration_limit(500).with_time_limit(100.);

    const auto base = BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(ObserveFactory(x, observations))
            .with_root_checkpoint(1, 30.);
    model.use(base + node_optimizer);
    model.optimize();

    REQUIRE(*calls == 2);
    REQUIRE(limits->size() == 2);
    CHECK(limits->at(0).first == 1);
    CHECK(limits->at(0).second <= 30.);
    CHECK(limits->at(1).first == 500);
    CHECK(limits->at(1).second <= 100.);
    CHECK(limits->at(1).second > 30.);
    REQUIRE(observations->temporary_invalid == 1);
    CHECK(observations->temporary_incumbent == 0);
    REQUIRE(observations->final_incumbent >= 1);
    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(0.));
    CHECK(model.get_var_primal(x) == Catch::Approx(0.));

    auto disabled_model = model.copy();
    auto disabled_observations = std::make_shared<Observations>();
    auto disabled_calls = std::make_shared<unsigned int>(0);
    const LambdaOptimizer disabled_optimizer([x, disabled_calls](LambdaContext& t_context) {
        ++*disabled_calls;
        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
        t_context.set_best_obj(0.);
        t_context.set_best_bound(0.);
        t_context.set_var_primal(x, 0.);
    });
    disabled_model.use(BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(ObserveFactory(x, disabled_observations))
            .with_root_checkpoint(1, 30.)
            .without_root_checkpoint() + disabled_optimizer);
    disabled_model.optimize();

    CHECK(*disabled_calls == 1);
    CHECK(disabled_observations->temporary_invalid == 0);
    CHECK(disabled_model.get_status() == Optimal);
}

TEST_CASE("Root checkpoint without a primal point resumes without calling point callbacks", "[root-checkpoint]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    auto observations = std::make_shared<Observations>();
    auto calls = std::make_shared<unsigned int>(0);

    const LambdaOptimizer node_optimizer([x, calls](LambdaContext& t_context) {
        ++*calls;
        if (t_context.get_model().optimizer().get_param_iteration_limit() == 1) {
            t_context.set_status(Unknown);
            t_context.set_reason(IterLimit);
            return;
        }
        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
        t_context.set_best_obj(0.);
        t_context.set_best_bound(0.);
        t_context.set_var_primal(x, 0.);
    });

    model.use(BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(ObserveFactory(x, observations))
            .with_root_checkpoint(1, 30.) + node_optimizer);
    model.optimize();

    CHECK(*calls == 2);
    CHECK(observations->temporary_invalid == 0);
    CHECK(observations->checkpoint == 1);
    CHECK(model.get_status() == Optimal);
}

TEST_CASE("Root checkpoint can find an original-space incumbent without a relaxation point", "[root-checkpoint]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, -1., "x");
    auto calls = std::make_shared<unsigned int>(0);

    const LambdaOptimizer node_optimizer([x, calls](LambdaContext& t_context) {
        ++*calls;
        if (t_context.get_model().optimizer().get_param_iteration_limit() == 1) {
            t_context.set_status(Unknown);
            t_context.set_reason(IterLimit);
            return;
        }
        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
        t_context.set_best_obj(-1.);
        t_context.set_best_bound(-1.);
        t_context.set_var_primal(x, 1.);
    });

    model.use(BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(Heuristics::FullModelMIP<DefaultNodeInfo>()
                .with_optimizer(GLPK()).with_time_limit(1.))
            .add_callback(StopAfterRootHeuristicFactory())
            .with_root_checkpoint(1, 2.) + node_optimizer);
    model.optimize();

    CHECK(*calls == 1);
    CHECK(model.get_status() == Feasible);
    CHECK(model.get_best_obj() == Catch::Approx(-1.));
    CHECK(model.get_var_primal(x) == Catch::Approx(1.));
}

TEST_CASE("Full-model MIP requires a solver and keeps its tighter solver limit", "[root-checkpoint]") {
    CHECK_THROWS_WITH(Heuristics::FullModelMIP<DefaultNodeInfo>()(),
                      "No full-model MIP optimizer was given; call with_optimizer().");
    CHECK_THROWS_WITH(Heuristics::FullModelMIP<DefaultNodeInfo>().with_optimizer(GLPK())(),
                      "No full-model MIP time limit was given; call with_time_limit().");

    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, -1., "x");
    auto observed_time_limit = std::make_shared<double>(0.);

    auto full_model_solver = LambdaOptimizer([x, observed_time_limit](LambdaContext& context) {
        *observed_time_limit = context.get_model().optimizer().get_param_time_limit();
        context.set_status(Feasible);
        context.set_reason(TimeLimit);
        context.set_best_obj(-1.);
        context.set_best_bound(-Inf);
        context.set_var_primal(x, 1.);
    });
    full_model_solver.with_time_limit(.25);

    const LambdaOptimizer node_optimizer([](LambdaContext& context) {
        context.set_status(Unknown);
        context.set_reason(IterLimit);
    });

    model.use(BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(Heuristics::FullModelMIP<DefaultNodeInfo>()
                .with_optimizer(full_model_solver).with_time_limit(1.))
            .add_callback(StopAfterRootHeuristicFactory())
            .with_root_checkpoint(1, 2.) + node_optimizer);
    model.optimize();

    CHECK(*observed_time_limit == Catch::Approx(.25));
    CHECK(model.get_status() == Feasible);
    CHECK(model.get_best_obj() == Catch::Approx(-1.));
}

TEST_CASE("Numerical root failure can retain an independently found incumbent", "[root-checkpoint]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, -1., "x");

    const LambdaOptimizer node_optimizer([](LambdaContext& t_context) {
        t_context.set_status(Unknown);
        t_context.set_reason(Numerical);
    });

    model.use(BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(Heuristics::FullModelMIP<DefaultNodeInfo>()
                .with_optimizer(GLPK()).with_time_limit(1.)) + node_optimizer);
    model.optimize();

    CHECK(model.get_status() == Feasible);
    CHECK(model.get_best_obj() == Catch::Approx(-1.));
    CHECK(model.get_var_primal(x) == Catch::Approx(1.));
}

TEST_CASE("Original MIP heuristic also runs after a fractional root without a checkpoint", "[root-checkpoint]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, -1., "x");

    const LambdaOptimizer node_optimizer([x](LambdaContext& t_context) {
        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
        t_context.set_best_obj(-.5);
        t_context.set_best_bound(-.5);
        t_context.set_var_primal(x, .5);
    });

    model.use(BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(Heuristics::FullModelMIP<DefaultNodeInfo>()
                .with_optimizer(GLPK()).with_time_limit(1.))
            .add_callback(StopAfterFractionalRootFactory()) + node_optimizer);

    model.optimize();
    CHECK(model.get_status() == Feasible);
    CHECK(model.get_best_obj() == Catch::Approx(-1.));
    CHECK(model.get_var_primal(x) == Catch::Approx(1.));

    model.optimize();
    CHECK(model.get_status() == Feasible);
    CHECK(model.get_best_obj() == Catch::Approx(-1.));
}

TEST_CASE("Nested incumbent callbacks see the submitted node and restore the outer node", "[root-checkpoint]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, -1., "x");
    auto observations = std::make_shared<NestedCallbackObservations>();

    const LambdaOptimizer node_optimizer([x](LambdaContext& t_context) {
        t_context.set_status(Optimal);
        t_context.set_reason(Proved);
        t_context.set_best_obj(-.5);
        t_context.set_best_bound(-.5);
        t_context.set_var_primal(x, .5);
    });

    model.use(BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(SubmitFromInvalidFactory(x))
            .add_callback(ObserveNestedIncumbentFactory(x, observations)) + node_optimizer);
    model.optimize();

    CHECK(observations->incumbent_value == Catch::Approx(1.));
    CHECK(observations->relaxation_value == Catch::Approx(.5));
    CHECK(model.get_status() == Feasible);
}

TEST_CASE("Stopping at a temporary point does not prove the tree", "[root-checkpoint]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1., "x");
    auto calls = std::make_shared<unsigned int>(0);

    const LambdaOptimizer node_optimizer([x, calls](LambdaContext& t_context) {
        ++*calls;
        t_context.set_status(Feasible);
        t_context.set_reason(IterLimit);
        t_context.set_best_obj(.5);
        t_context.set_best_bound(-Inf);
        t_context.set_var_primal(x, .5);
    });

    model.use(BranchAndBound<>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(StopAtCheckpointFactory())
            .with_root_checkpoint(1, 30.) + node_optimizer);
    model.optimize();

    CHECK(*calls == 1);
    CHECK(model.get_status() == Unknown);
    CHECK(model.get_reason() == Interrupted);
    CHECK(is_neg_inf(model.get_best_bound()));
}

TEST_CASE("Root checkpoint resumes a Dantzig-Wolfe root solve", "[root-checkpoint]") {
    Env env;
    Model model(env);
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    const auto x = model.add_vars(Dim<2>(2, 2), 0., 1., Binary, 1., "x");

    const auto block_0 = model.add_ctr(x[0][0] + x[0][1] >= 1);
    const auto block_1 = model.add_ctr(x[1][0] + x[1][1] >= 1);
    block_0.set(decomposition, 0);
    block_1.set(decomposition, 1);
    model.add_ctr(x[0][0] + x[1][0] <= 1);
    model.add_ctr(x[0][1] + x[1][1] <= 1);

    auto observations = std::make_shared<Observations>();
    const auto column_generation = DantzigWolfeDecomposition(decomposition)
            .with_master_optimizer(GLPK::ContinuousRelaxation())
            .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK()));
    model.use(BranchAndBound<NodeWithCGInfo>()
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .add_callback(ObserveFactory(x[0][0], observations, false))
            .with_root_checkpoint(3, 30.) + column_generation);
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(2.));
    CHECK(observations->temporary_invalid + observations->temporary_incumbent >= 1);
}
