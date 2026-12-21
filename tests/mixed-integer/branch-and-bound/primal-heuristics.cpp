#include <catch2/catch_all.hpp>
#include <memory>

#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/Rounding.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/FeasibilityPump.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/SubProblem.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"

using namespace idol;

namespace {

Model triangle(Env& t_env) {
    Model model(t_env);
    const auto x = model.add_vars(Dim<1>(3), 0., 1., Binary, 1., "x");
    model.add_ctr(x[0] + x[1] >= 1.);
    model.add_ctr(x[0] + x[2] >= 1.);
    model.add_ctr(x[1] + x[2] >= 1.);
    return model;
}

auto tree() {
    return BranchAndBound<>()
        .with_branching_rule(MostInfeasible())
        .with_node_selection_rule(BestBound())
        .with_iteration_limit(1)
        .with_logs(false);
}

class RootIncumbentProbe : public BranchAndBoundCallbackFactory<DefaultNodeInfo> {
    std::shared_ptr<double> m_value;
public:
    explicit RootIncumbentProbe(std::shared_ptr<double> t_value) : m_value(std::move(t_value)) {}

    class Strategy : public BranchAndBoundCallback<DefaultNodeInfo> {
        std::shared_ptr<double> m_value;
        void operator()(CallbackEvent t_event) override {
            if (t_event == InvalidSolution && this->node().level() == 0) {
                *m_value = this->best_obj();
            }
        }
    public:
        explicit Strategy(std::shared_ptr<double> t_value) : m_value(std::move(t_value)) {}
    };

    BranchAndBoundCallback<DefaultNodeInfo>* operator()() override { return new Strategy(m_value); }
    BranchAndBoundCallbackFactory<DefaultNodeInfo>* clone() const override {
        return new RootIncumbentProbe(*this);
    }
};

}

TEST_CASE("Rounding finds an incumbent without a specialized node optimizer", "[primal-heuristics]") {
    Env env;
    auto model = triangle(env);
    auto root_incumbent = std::make_shared<double>(Inf);
    model.use(tree().add_callback(Heuristics::Rounding())
              .add_callback(RootIncumbentProbe(root_incumbent)) + GLPK::ContinuousRelaxation());
    model.optimize();

    REQUIRE(*root_incumbent == Catch::Approx(2.));
    REQUIRE((model.get_status() == Feasible || model.get_status() == Optimal));
    CHECK(model.get_best_obj() == Catch::Approx(2.));
    for (const auto& ctr : model.ctrs()) {
        CHECK(evaluate(model.get_ctr_row(ctr), save_primal(model)) >= model.get_ctr_rhs(ctr));
    }
}

TEST_CASE("Feasibility pump repairs a rounded assignment using the node optimizer", "[primal-heuristics]") {
    Env env;
    auto model = triangle(env);
    auto root_incumbent = std::make_shared<double>(Inf);
    model.use(tree().add_callback(Heuristics::FeasibilityPump<>().with_max_rounds(3))
              .add_callback(RootIncumbentProbe(root_incumbent))
              + GLPK::ContinuousRelaxation());
    model.optimize();

    REQUIRE(*root_incumbent == Catch::Approx(3.));
    REQUIRE((model.get_status() == Feasible || model.get_status() == Optimal));

    *root_incumbent = Inf;
    model.optimize();
    CHECK(*root_incumbent == Catch::Approx(3.));
}

TEST_CASE("Feasibility pump also uses a HiGHS node optimizer", "[primal-heuristics]") {
    Env env;
    auto model = triangle(env);
    auto root_incumbent = std::make_shared<double>(Inf);
    model.use(tree().add_callback(Heuristics::FeasibilityPump<>().with_max_rounds(3))
              .add_callback(RootIncumbentProbe(root_incumbent))
              + HiGHS::ContinuousRelaxation());
    model.optimize();

    REQUIRE(*root_incumbent == Catch::Approx(3.));
}

TEST_CASE("Feasibility pump projects a general integer target and breaks a cycle", "[primal-heuristics]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 3., Integer, 1., "x");
    model.add_ctr(x >= 1.4);
    auto root_incumbent = std::make_shared<double>(Inf);
    model.use(tree().add_callback(Heuristics::FeasibilityPump<>().with_max_rounds(3))
              .add_callback(RootIncumbentProbe(root_incumbent))
              + GLPK::ContinuousRelaxation());
    model.optimize();

    REQUIRE(*root_incumbent == Catch::Approx(2.));
    REQUIRE((model.get_status() == Feasible || model.get_status() == Optimal));
}

TEST_CASE("Feasibility pump leaves the tree unchanged when its call budget is zero", "[primal-heuristics]") {
    Env env;
    auto model = triangle(env);
    auto root_incumbent = std::make_shared<double>(Inf);
    model.use(tree().add_callback(Heuristics::FeasibilityPump<>().with_time_limit(0.))
              .add_callback(RootIncumbentProbe(root_incumbent))
              + GLPK::ContinuousRelaxation());
    model.optimize();

    CHECK(*root_incumbent == Inf);
}

TEST_CASE("Feasibility pump can seed a new Dantzig-Wolfe solve from present columns", "[primal-heuristics]") {
    Env env;
    auto model = triangle(env);
    Annotation<unsigned int> decomposition(env, "blocks", MasterId);
    for (unsigned int i = 0; i < 3; ++i) {
        model.get_var_by_index(i).set(decomposition, i);
    }

    auto dw = DantzigWolfeDecomposition(decomposition)
        .with_master_optimizer(GLPK::ContinuousRelaxation())
        .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK()));
    model.use(dw);
    model.optimize();

    const auto& source = model.optimizer().as<Optimizers::DantzigWolfeDecomposition>();
    REQUIRE(source.formulation().get_n_present_generators() > 0);

    auto target = model.copy();
    auto& target_dw = target.optimizer().as<Optimizers::DantzigWolfeDecomposition>();
    REQUIRE(target_dw.formulation().get_n_present_generators() == 0);
    Heuristics::impl::reuse_present_columns(model, target, 1e-6);
    CHECK(target_dw.formulation().get_n_present_generators() ==
          source.formulation().get_n_present_generators());

    std::unique_ptr<OptimizerFactory> factory(model.optimizer_factory().clone());
    auto restricted = model.copy();
    restricted.unuse();
    const auto x0 = model.get_var_by_index(0);
    restricted.set_var_lb(x0, 1.);
    restricted.set_var_ub(x0, 1.);
    restricted.use(*factory);
    Heuristics::impl::reuse_present_columns(model, restricted, 1e-6);
    const auto& restricted_dw = restricted.optimizer().as<Optimizers::DantzigWolfeDecomposition>();
    unsigned int compatible = 0;
    for (const auto& [column, generator] : restricted_dw.formulation().present_generators(0)) {
        CHECK(generator.get(x0) == Catch::Approx(1.));
        ++compatible;
    }
    CHECK(compatible > 0);
}

TEST_CASE("Feasibility pump repairs through a Dantzig-Wolfe node optimizer", "[primal-heuristics]") {
    Env env;
    auto model = triangle(env);
    Annotation<unsigned int> decomposition(env, "blocks", MasterId);
    for (unsigned int i = 0; i < 3; ++i) {
        model.get_var_by_index(i).set(decomposition, i);
    }
    auto root_incumbent = std::make_shared<double>(Inf);
    const auto dw = DantzigWolfeDecomposition(decomposition)
        .with_master_optimizer(GLPK::ContinuousRelaxation())
        .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK()));
    model.use(tree().add_callback(Heuristics::FeasibilityPump<>().with_max_rounds(3))
              .add_callback(RootIncumbentProbe(root_incumbent)) + dw);
    model.optimize();

    REQUIRE(*root_incumbent == Catch::Approx(3.));
    REQUIRE((model.get_status() == Feasible || model.get_status() == Optimal));
}

TEST_CASE("Feasibility pump projects a general integer variable through Dantzig-Wolfe", "[primal-heuristics]") {
    Env env;
    Model model(env);
    Annotation<unsigned int> decomposition(env, "blocks", MasterId);
    const auto x = model.add_var(0., 3., Integer, 1., "x");
    x.set(decomposition, 0);
    model.add_ctr(x >= 1.4);
    auto root_incumbent = std::make_shared<double>(Inf);
    const auto dw = DantzigWolfeDecomposition(decomposition)
        .with_master_optimizer(GLPK::ContinuousRelaxation())
        .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK()));
    model.use(tree().add_callback(Heuristics::FeasibilityPump<>().with_max_rounds(3))
              .add_callback(RootIncumbentProbe(root_incumbent)) + dw);
    model.optimize();

    REQUIRE(*root_incumbent == Catch::Approx(2.));
}
