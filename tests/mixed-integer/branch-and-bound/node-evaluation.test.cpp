#include <catch2/catch_all.hpp>
#include <array>

#include "idol/modeling.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaContext.h"
#include "idol/general/optimizers/LambdaOptimizer/LambdaOptimizer.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/NodeWithCGInfo.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/StrongBranching.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/Diver.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/SimpleRounding.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestEstimate.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/presolve/StandardScaling.h"

using namespace idol;

namespace {

class CountingBranchingRule : public BranchingRules::MostInfeasible<DefaultNodeInfo> {
    std::shared_ptr<unsigned int> m_calls;
public:
    CountingBranchingRule(const Optimizers::BranchAndBound<DefaultNodeInfo>& t_parent,
                         std::list<Var> t_candidates, std::shared_ptr<unsigned int> t_calls)
        : MostInfeasible(t_parent, std::move(t_candidates)), m_calls(std::move(t_calls)) {}

    std::list<DefaultNodeInfo*> create_child_nodes(const Node<DefaultNodeInfo>& t_node) override {
        ++*m_calls;
        return MostInfeasible::create_child_nodes(t_node);
    }
};

class CountingBranchingRuleFactory : public BranchingRuleFactory<DefaultNodeInfo> {
    std::shared_ptr<unsigned int> m_instances;
    std::shared_ptr<unsigned int> m_calls;
public:
    CountingBranchingRuleFactory(std::shared_ptr<unsigned int> t_instances,
                                std::shared_ptr<unsigned int> t_calls)
        : m_instances(std::move(t_instances)), m_calls(std::move(t_calls)) {}

    BranchingRule<DefaultNodeInfo>* operator()(
            const Optimizers::BranchAndBound<DefaultNodeInfo>& t_parent) const override {
        ++*m_instances;
        std::list<Var> candidates;
        for (const auto& var : t_parent.parent().vars()) {
            if (t_parent.parent().get_var_type(var) != Continuous) { candidates.push_back(var); }
        }
        return new CountingBranchingRule(t_parent, std::move(candidates), m_calls);
    }

    CountingBranchingRuleFactory* clone() const override { return new CountingBranchingRuleFactory(*this); }
};

class FavorWeakerProbe : public NodeScoreFunction {
public:
    double operator()(double t_left, double t_right) override { return -std::min(t_left, t_right); }
    FavorWeakerProbe* clone() const override { return new FavorWeakerProbe(*this); }
};

class RecordChildBound : public BranchAndBoundCallbackFactory<DefaultNodeInfo> {
    std::shared_ptr<double> m_bound;
public:
    explicit RecordChildBound(std::shared_ptr<double> t_bound) : m_bound(std::move(t_bound)) {}

    class Strategy : public BranchAndBoundCallback<DefaultNodeInfo> {
        std::shared_ptr<double> m_bound;
    public:
        explicit Strategy(std::shared_ptr<double> t_bound) : m_bound(std::move(t_bound)) {}
        void operator()(CallbackEvent t_event) override {
            if (t_event == InvalidSolution && this->node().level() == 1) {
                *m_bound = std::max(*m_bound, this->node().info().best_bound());
            }
        }
    };

    BranchAndBoundCallback<DefaultNodeInfo>* operator()() override { return new Strategy(m_bound); }
    RecordChildBound* clone() const override { return new RecordChildBound(*this); }
};

class RecordFirstIncumbent : public BranchAndBoundCallbackFactory<DefaultNodeInfo> {
    std::shared_ptr<std::optional<unsigned int>> m_solved_before_incumbent;
public:
    explicit RecordFirstIncumbent(std::shared_ptr<std::optional<unsigned int>> t_result)
        : m_solved_before_incumbent(std::move(t_result)) {}

    class Strategy : public BranchAndBoundCallback<DefaultNodeInfo> {
        std::shared_ptr<std::optional<unsigned int>> m_result;
    public:
        explicit Strategy(std::shared_ptr<std::optional<unsigned int>> t_result) : m_result(std::move(t_result)) {}
        void operator()(CallbackEvent t_event) override {
            if (t_event == IncumbentSolution && !*m_result) { *m_result = this->node_count(); }
        }
    };

    BranchAndBoundCallback<DefaultNodeInfo>* operator()() override { return new Strategy(m_solved_before_incumbent); }
    RecordFirstIncumbent* clone() const override { return new RecordFirstIncumbent(*this); }
};

}

TEST_CASE("Plunging shares the main branching rule by default", "[plunging]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0.);
    const auto y = model.add_var(0., 1., Binary, 0.);
    model.add_ctr(x + y == 1.);
    model.add_ctr(x == y);

    auto instances = std::make_shared<unsigned int>(0);
    auto calls = std::make_shared<unsigned int>(0);
    model.use(BranchAndBound()
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(CountingBranchingRuleFactory(instances, calls))
                      .with_node_selection_rule(BestBound())
                      .with_plunging_node_limit(1));
    for (unsigned int solve = 1; solve <= 2; ++solve) {
        model.optimize();
        CHECK(*calls == solve);
        CHECK(model.get_status() == Infeasible);
        CHECK(model.get_reason() == Proved);
        CHECK(model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>().n_solved_nodes() == 3);
    }
    CHECK(*instances >= 1);
}

TEST_CASE("Plunging uses a separately configured branching rule", "[plunging]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0.);
    const auto y = model.add_var(0., 1., Binary, 0.);
    model.add_ctr(x + y == 1.);
    model.add_ctr(x == y);

    auto main_instances = std::make_shared<unsigned int>(0);
    auto main_calls = std::make_shared<unsigned int>(0);
    auto plunge_instances = std::make_shared<unsigned int>(0);
    auto plunge_calls = std::make_shared<unsigned int>(0);
    model.use(BranchAndBound()
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(CountingBranchingRuleFactory(main_instances, main_calls))
                      .with_plunging_branching_rule(CountingBranchingRuleFactory(plunge_instances, plunge_calls))
                      .with_node_selection_rule(BestBound())
                      .with_plunging_node_limit(1));
    for (unsigned int solve = 1; solve <= 2; ++solve) {
        model.optimize();
        CHECK(*main_calls == 0);
        CHECK(*plunge_calls == solve);
        CHECK(model.get_status() == Infeasible);
        CHECK(model.get_reason() == Proved);
    }
    CHECK(*main_instances >= 1);
    CHECK(*plunge_instances >= 1);
}

TEST_CASE("Plunging can be disabled", "[plunging]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0.);
    const auto y = model.add_var(0., 1., Binary, 0.);
    model.add_ctr(x + y == 1.);
    model.add_ctr(x == y);

    auto main_calls = std::make_shared<unsigned int>(0);
    auto plunge_calls = std::make_shared<unsigned int>(0);
    model.use(BranchAndBound()
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(CountingBranchingRuleFactory(std::make_shared<unsigned int>(0), main_calls))
                      .with_plunging_branching_rule(CountingBranchingRuleFactory(std::make_shared<unsigned int>(0), plunge_calls))
                      .with_node_selection_rule(BestBound())
                      .with_plunging(false));
    model.optimize();

    CHECK(*plunge_calls == 0);
    CHECK(*main_calls == 1);
    CHECK(model.get_status() == Infeasible);
    CHECK(model.get_reason() == Proved);
}

TEST_CASE("Plunging rejects a rule that discards sibling regions", "[plunging]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 0.);
    const auto y = model.add_var(0., 1., Binary, 0.);
    model.add_ctr(x + y == 1.);
    model.add_ctr(x == y);

    model.use(BranchAndBound()
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(MostInfeasible())
                      .with_plunging_branching_rule(Diver<BranchingRules::MostInfeasible<DefaultNodeInfo>>())
                      .with_node_selection_rule(BestBound()));

    CHECK_THROWS_WITH(model.optimize(),
                      "Plunging requires a branching rule whose children cover the parent node.");
}

TEST_CASE("A root callback incumbent prevents plunging", "[plunging]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1.);
    const auto y = model.add_var(0., 1., Binary, 1.);
    model.add_ctr(x + y >= 1.5);

    auto main_calls = std::make_shared<unsigned int>(0);
    auto plunge_calls = std::make_shared<unsigned int>(0);
    model.use(BranchAndBound()
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(CountingBranchingRuleFactory(std::make_shared<unsigned int>(0), main_calls))
                      .with_plunging_branching_rule(CountingBranchingRuleFactory(std::make_shared<unsigned int>(0), plunge_calls))
                      .with_node_selection_rule(BestBound())
                      .add_callback(Heuristics::SimpleRounding()));
    model.optimize();

    CHECK(*plunge_calls == 0);
    CHECK(model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>().has_incumbent());
    CHECK(model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>().n_solved_nodes() == 1);
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(2.));
}

TEST_CASE("A root gap stop keeps the bound of its unexplored subtree", "[plunging]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1.);
    const auto y = model.add_var(0., 1., Binary, 1.);
    model.add_ctr(x + y >= 1.5);

    model.use(BranchAndBound()
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .with_tol_mip_absolute_gap(.6)
                      .add_callback(Heuristics::SimpleRounding()));
    model.optimize();

    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(2.));
    CHECK(model.get_best_bound() == Catch::Approx(1.5));
}

TEST_CASE("Plunging returns to the configured search after its node budget", "[plunging]") {
    for (const auto mode : { NodeEvaluation::Eager, NodeEvaluation::OnSelection }) {
        Env env;
        Model model(env);
        const auto x = model.add_var(0., 1., Binary, 1.);
        const auto y = model.add_var(0., 1., Binary, 1.);
        model.add_ctr(x + y >= 1.5);

        auto main_calls = std::make_shared<unsigned int>(0);
        auto plunge_calls = std::make_shared<unsigned int>(0);
        model.use(BranchAndBound()
                          .with_node_optimizer(GLPK::ContinuousRelaxation())
                          .with_branching_rule(CountingBranchingRuleFactory(std::make_shared<unsigned int>(0), main_calls))
                          .with_plunging_branching_rule(CountingBranchingRuleFactory(std::make_shared<unsigned int>(0), plunge_calls))
                          .with_node_selection_rule(BestBound())
                          .with_node_evaluation(mode, mode == NodeEvaluation::OnSelection ? 1 : 0)
                          .with_plunging_node_limit(1));
        model.optimize();

        INFO("mode = " << (mode == NodeEvaluation::Eager ? "Eager" : "OnSelection"));
        CHECK(*plunge_calls == 1);
        CHECK(*main_calls >= 1);
        CHECK(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Catch::Approx(2.));
        CHECK(model.get_best_bound() == Catch::Approx(2.));
    }
}

TEST_CASE("Plunging can find the first incumbent before an eager sibling solve", "[plunging]") {
    std::array<unsigned int, 2> solved_before_incumbent{};
    for (unsigned int i = 0; i < 2; ++i) {
        Env env;
        Model model(env);
        const auto x = model.add_var(0., 1., Binary, 1.);
        const auto y = model.add_var(0., 1., Binary, 1.);
        model.add_ctr(x + y >= 1.5);

        auto first_incumbent = std::make_shared<std::optional<unsigned int>>();
        model.use(BranchAndBound()
                          .with_node_optimizer(GLPK::ContinuousRelaxation())
                          .with_branching_rule(MostInfeasible())
                          .with_node_selection_rule(BestBound())
                          .with_plunging(i == 0)
                          .add_callback(RecordFirstIncumbent(first_incumbent)));
        model.optimize();

        REQUIRE(first_incumbent->has_value());
        solved_before_incumbent[i] = first_incumbent->value();
        CHECK(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Catch::Approx(2.));
    }
    CHECK(solved_before_incumbent[0] < solved_before_incumbent[1]);
}

TEST_CASE("Strong branching transfers an unchosen partition bound", "[strong-branching]") {
    Env env;
    Model model(env);
    const auto z = model.add_var(0., 1., Binary, 1.);
    const auto y = model.add_var(0., 1., Binary, 2.);
    const auto x = model.add_var(0., 1., Binary, 0.);
    model.add_ctr(x + z >= 1.5);
    model.add_ctr(x + y >= 1.5);

    auto child_bound = std::make_shared<double>(-Inf);
    model.use(BranchAndBound()
                      .with_plunging(false)
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(StrongBranching().with_node_scoring_function(FavorWeakerProbe()))
                      .with_node_selection_rule(BestBound())
                      .add_callback(RecordChildBound(child_bound)));
    model.optimize();

    CHECK(*child_bound == Catch::Approx(2.5));
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(3.));
}

TEST_CASE("Strong branching reuses proved infeasible child bounds", "[node-evaluation][strong-branching]") {
    for (const auto mode : { NodeEvaluation::Eager, NodeEvaluation::OnSelection }) {
        INFO("mode = " << (mode == NodeEvaluation::Eager ? "Eager" : "OnSelection"));
        Env env;
        Model model(env);
        const auto x = model.add_var(0., 1., Binary, 0.);
        const auto y = model.add_var(0., 1., Binary, 0.);
        model.add_ctr(x + y == 1.);
        model.add_ctr(x == y);

        auto branch_and_bound = BranchAndBound()
                                        .with_plunging(false)
                                        .with_node_optimizer(GLPK::ContinuousRelaxation())
                                        .with_branching_rule(StrongBranching())
                                        .with_node_selection_rule(BestBound());
        branch_and_bound.with_node_evaluation(mode, mode == NodeEvaluation::OnSelection ? 1 : 0);
        model.use(branch_and_bound);
        for (int solve = 0; solve < 2; ++solve) {
            model.optimize();

            CHECK(model.get_status() == Infeasible);
            CHECK(model.get_reason() == Proved);
            CHECK(is_pos_inf(model.get_best_bound()));
            CHECK(model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>().n_solved_nodes() == 1);
        }
    }
}

TEST_CASE("A probe score cannot replace a certified node bound", "[node-evaluation]") {
    DefaultNodeInfo info;
    info.inherit_best_bound(1.);
    info.set_selection_score(10.);
    CHECK(info.best_bound() == Catch::Approx(1.));
    CHECK(info.selection_score() == Catch::Approx(10.));
}

TEST_CASE("A later solve cannot weaken an inherited certified bound", "[node-evaluation]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(1., 1., Continuous, 1.);
    model.use(LambdaOptimizer([x](LambdaContext& context) {
        context.set_var_primal(x, 1.);
        context.set_status(Feasible);
        context.set_reason(IterLimit);
        context.set_best_obj(1.);
        context.set_best_bound(.5);
    }));
    model.optimize();

    DefaultNodeInfo info;
    info.inherit_best_bound(.75);
    info.save(model, model);
    CHECK(info.best_bound() == Catch::Approx(.75));
}

TEST_CASE("BestBound orders probed nodes without using their scores as bounds", "[node-evaluation]") {
    Env env;
    Model model(env);
    model.add_var(0., 1., Binary, 1.);
    model.use(BranchAndBound()
                      .with_plunging(false)
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .with_node_evaluation(NodeEvaluation::OnSelection, 1));

    auto& optimizer = model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>();
    auto* root_info = new DefaultNodeInfo;
    root_info->inherit_best_bound(1.);
    root_info->set_selection_score(10.);
    auto root = Node<DefaultNodeInfo>::create_root_node(root_info);
    auto* child_info = new DefaultNodeInfo;
    child_info->inherit_best_bound(2.);
    child_info->set_selection_score(0.);
    Node<DefaultNodeInfo> child(child_info, 1, root);

    NodeSet<Node<DefaultNodeInfo>> nodes;
    nodes.emplace(root);
    nodes.emplace(child);
    NodeSelectionRules::BestBound<DefaultNodeInfo> selection(optimizer);

    CHECK(nodes.by_objective_value().begin()->id() == 0);
    CHECK(selection(nodes)->id() == 1);
}

TEST_CASE("A certified probe bound prunes a pending sibling", "[node-evaluation]") {
    const auto probe_reason = GENERATE(IterLimit, Numerical, Proved);
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1.1);
    const auto y = model.add_var(0., 1., Binary, 1.1);
    model.add_ctr(x + y >= 1.5);

    const LambdaOptimizer node_solver([x, y, probe_reason](LambdaContext& context) {
        const auto& relaxation = context.get_model();
        const bool probe = relaxation.optimizer().get_param_iteration_limit() == 1;
        const bool left = relaxation.get_var_ub(x) == 0.;
        const bool right = relaxation.get_var_lb(x) == 1.;

        if (probe) {
            if (left && probe_reason == Proved) {
                context.set_status(Infeasible);
                context.set_reason(Proved);
            } else {
                context.set_status(Unknown);
                context.set_reason(probe_reason == Proved ? IterLimit : probe_reason);
                context.set_best_bound(left ? 2.2 : 1.65);
            }
        } else if (left) {
            context.set_status(Infeasible);
            context.set_reason(Proved);
        } else {
            context.set_var_primal(x, right ? 1. : .5);
            context.set_var_primal(y, 1.);
            context.set_status(Optimal);
            context.set_reason(Proved);
            context.set_best_obj(right ? 2.2 : 1.65);
            context.set_best_bound(right ? 2.2 : 1.65);
        }
    });
    model.use(BranchAndBound()
                      .with_plunging(false)
                      .with_node_optimizer(node_solver)
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .with_node_evaluation(NodeEvaluation::OnSelection, 1));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(2.2));
    CHECK(model.get_best_bound() == Catch::Approx(2.2));
    CHECK(model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>().n_solved_nodes() ==
          (probe_reason == Numerical ? 3 : 2));
}

TEST_CASE("Proved-infeasible probes preserve an infeasibility conclusion", "[node-evaluation]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1.);
    const auto y = model.add_var(0., 1., Binary, 1.);
    model.add_ctr(x + y == .5);

    model.use(BranchAndBound()
                      .with_plunging(false)
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .with_node_evaluation(NodeEvaluation::OnSelection, 100));
    model.optimize();

    CHECK(model.get_status() == Infeasible);
    CHECK(model.get_reason() == Proved);
    CHECK(is_pos_inf(model.get_best_bound()));
}

TEST_CASE("Deferred best-bound evaluation solves a binary model exactly", "[node-evaluation]") {
    const std::array cases = {
        std::pair{ NodeEvaluation::Eager, 0u },
        std::pair{ NodeEvaluation::OnSelection, 0u },
        std::pair{ NodeEvaluation::OnSelection, 1u },
        std::pair{ NodeEvaluation::OnSelection, 100u }
    };
    for (const auto [mode, probe_iterations] : cases) {
        Env env;
        Model model(env);
        const auto x = model.add_var(0., 1., Binary, 1.);
        const auto y = model.add_var(0., 1., Binary, 1.);
        model.add_ctr(x + y >= 1.5);

        model.use(BranchAndBound()
                          .with_plunging(false)
                          .with_node_optimizer(GLPK::ContinuousRelaxation())
                          .with_branching_rule(MostInfeasible())
                          .with_node_selection_rule(BestBound())
                          .with_node_evaluation(mode, probe_iterations));
        for (int solve = 0; solve < 2; ++solve) {
            model.optimize();

            REQUIRE(model.get_status() == Optimal);
            CHECK(model.get_best_obj() == Catch::Approx(2.));
            CHECK(model.get_best_bound() == Catch::Approx(2.));
            CHECK(model.get_var_primal(x) + model.get_var_primal(y) == Catch::Approx(2.));
            if (mode == NodeEvaluation::OnSelection && (probe_iterations == 0 || probe_iterations == 100)) {
                const auto& optimizer = model.optimizer().as<Optimizers::BranchAndBound<DefaultNodeInfo>>();
                CHECK(optimizer.n_created_nodes() > optimizer.n_solved_nodes());
            }
        }
    }
}

TEST_CASE("Deferred evaluation rejects selection rules that need solved points", "[node-evaluation]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1.);
    model.add_ctr(x >= .5);

    model.use(BranchAndBound()
                      .with_plunging(false)
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestEstimate())
                      .with_node_evaluation(NodeEvaluation::OnSelection));

    CHECK_THROWS_WITH(model.optimize(), "The node selection rule cannot select unevaluated nodes.");
}

TEST_CASE("Deferred evaluation rejects nested subtree exploration", "[node-evaluation]") {
    Env env;
    Model model(env);
    model.add_var(0., 1., Binary, 1.);

    CHECK_THROWS_WITH(model.use(BranchAndBound()
                                        .with_plunging(false)
                                        .with_node_optimizer(GLPK::ContinuousRelaxation())
                                        .with_branching_rule(MostInfeasible())
                                        .with_node_selection_rule(BestBound())
                                        .with_node_evaluation(NodeEvaluation::OnSelection)
                                        .with_subtree_depth(1)),
                      "Deferred node evaluation does not support subtree depth.");
}

TEST_CASE("A node probe requires deferred evaluation", "[node-evaluation]") {
    CHECK_THROWS_WITH(BranchAndBound().with_node_evaluation(NodeEvaluation::Eager, 1),
                      "Node evaluation probes require OnSelection mode.");
}

TEST_CASE("A gap stop retains the bound of unexplored nodes", "[node-evaluation]") {
    for (const auto mode : { NodeEvaluation::Eager, NodeEvaluation::OnSelection }) {
        Env env;
        Model model(env);
        const auto x = model.add_var(0., 1., Binary, 1.1);
        const auto y = model.add_var(0., 1., Binary, 1.1);
        model.add_ctr(x + y >= 1.5);

        model.use(BranchAndBound()
                          .with_plunging(false)
                          .with_node_optimizer(GLPK::ContinuousRelaxation())
                          .with_branching_rule(MostInfeasible())
                          .with_node_selection_rule(BestBound())
                          .with_node_evaluation(mode)
                          .with_tol_mip_absolute_gap(.6));
        model.optimize();

        REQUIRE(model.get_status() == Optimal);
        CHECK(model.get_best_obj() == Catch::Approx(2.2));
        CHECK(model.get_best_bound() == Catch::Approx(1.65));
    }
}

TEST_CASE("Deferred evaluation works with branch-and-price node information", "[node-evaluation]") {
    const unsigned int probe_iterations = GENERATE(0u, 1u);
    Env env;
    Model model(env);
    Annotation<unsigned int> decomposition(env, "decomposition", MasterId);
    const auto x = model.add_var(0., 1., Binary, 1.);
    const auto y = model.add_var(0., 1., Binary, 1.);
    x.set(decomposition, 0);
    y.set(decomposition, 1);
    model.add_ctr(x + y >= 1.5);

    const auto column_generation = DantzigWolfeDecomposition(decomposition)
            .with_master_optimizer(GLPK::ContinuousRelaxation())
            .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK()));
    model.use(BranchAndBound<NodeWithCGInfo>()
                      .with_plunging(false)
                      .with_node_optimizer(column_generation)
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .with_node_evaluation(NodeEvaluation::OnSelection, probe_iterations));
    model.optimize();

    REQUIRE(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(2.));
    CHECK(model.get_best_bound() == Catch::Approx(2.));
}

TEST_CASE("Unsupported SOS edits leave a presolved branch-and-bound model unchanged", "[model-lifecycle]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Binary, 1.);
    const auto y = model.add_var(0., 1., Binary, 1.);
    model.add_ctr(x + y >= 1.);

    model.use(BranchAndBound()
                      .with_node_optimizer(GLPK::ContinuousRelaxation())
                      .with_branching_rule(MostInfeasible())
                      .with_node_selection_rule(BestBound())
                      .add_presolver(Presolvers::StandardScaling()));
    model.optimize();
    REQUIRE(model.get_status() == Optimal);
    const auto old_objective = model.get_best_obj();

    const auto sos = SOSCtr::SOS1(env, { x, y }, { 1., 2. });
    CHECK_THROWS_WITH(model.add(sos), "SOS constraints are not supported by this optimizer.");
    CHECK_FALSE(model.has(sos));
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(old_objective));

    model.optimize();
    CHECK(model.get_status() == Optimal);
    CHECK(model.get_best_obj() == Catch::Approx(old_objective));
}
