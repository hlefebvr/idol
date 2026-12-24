//
// Created by Henri on 24/12/2026.
//

#include <catch2/catch_all.hpp>
#include <optional>
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/DepthFirst.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/PseudoCost.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/StrongBranching.h"
#include "idol/mixed-integer/optimizers/callbacks/ReducedCostFixing.h"
#include "idol/mixed-integer/problems/facility-location-problem/FLP_Instance.h"
#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/Osi/Osi.h"

using namespace Catch::literals;
using namespace idol;

namespace {

    // Separates the linking inequalities y_ij <= x_i, valid in every node, as user cuts.
    class LinkingCuts : public BranchAndBoundCallbackFactory<DefaultNodeInfo> {
        std::vector<Var> m_x;
        std::vector<std::vector<Var>> m_y;
    public:
        LinkingCuts(std::vector<Var> t_x, std::vector<std::vector<Var>> t_y) : m_x(std::move(t_x)), m_y(std::move(t_y)) {}

        class Strategy : public BranchAndBoundCallback<DefaultNodeInfo> {
            const LinkingCuts& m_parent;
        public:
            explicit Strategy(const LinkingCuts& t_parent) : m_parent(t_parent) {}
        protected:
            void operator()(CallbackEvent t_event) override {
                if (t_event != InvalidSolution) { return; }
                const auto& point = node().info().primal_solution();
                for (unsigned int i = 0, n = m_parent.m_x.size() ; i < n ; ++i) {
                    for (const auto& y : m_parent.m_y[i]) {
                        if (point.get(y) > point.get(m_parent.m_x[i]) + 1e-4) {
                            add_user_cut(y - m_parent.m_x[i] <= 0);
                        }
                    }
                }
            }
        };

        BranchAndBoundCallback<DefaultNodeInfo>* operator()() override { return new Strategy(*this); }
        [[nodiscard]] BranchAndBoundCallbackFactory<DefaultNodeInfo>* clone() const override { return new LinkingCuts(*this); }
    };

    Model make_facility_location_model(Env& t_env, const std::string& t_filename, std::optional<LinkingCuts>* t_cuts = nullptr) {

        using namespace Problems::FLP;

        const auto instance = read_instance_1991_Cornuejols_et_al("../../data/facility-location-problem/" + t_filename);
        const unsigned int n_customers = instance.n_customers();
        const unsigned int n_facilities = instance.n_facilities();

        auto x = Var::make_vector(t_env, Dim<1>(n_facilities), 0., 1., Binary, 0., "x");
        auto y = Var::make_vector(t_env, Dim<2>(n_facilities, n_customers), 0., 1., Continuous, 0., "y");

        Model result(t_env);
        result.add_vector<Var, 1>(x);
        result.add_vector<Var, 2>(y);

        for (unsigned int i = 0 ; i < n_facilities ; ++i) {
            result.add_ctr(idol_Sum(j, Range(n_customers), instance.demand(j) * y[i][j]) <= instance.capacity(i) * x[i]);
        }

        for (unsigned int j = 0 ; j < n_customers ; ++j) {
            result.add_ctr(idol_Sum(i, Range(n_facilities), y[i][j]) == 1);
        }

        if (t_cuts) { t_cuts->emplace(x, y); }

        result.set_obj_expr(idol_Sum(i, Range(n_facilities), instance.fixed_cost(i) * x[i]
                            + idol_Sum(j, Range(n_customers), instance.per_unit_transportation_cost(i, j) * instance.demand(j) * y[i][j])));

        return result;
    }

    template<class BranchingRuleT, class NodeSelectionRuleT>
    void check_parallel_branch_and_bound() {

        Env env;

        const auto [filename, objective_value] = GENERATE(
                std::make_pair<std::string, double>("instance_F10_C20__0.txt", 235.114),
                std::make_pair<std::string, double>("instance_F10_C20__1.txt", 245.29),
                std::make_pair<std::string, double>("instance_F10_C20__3.txt", 333.86)
        );
        const unsigned int n_threads = GENERATE(1u, 2u, 4u);
        const unsigned int subtree_depth = GENERATE(0u, 1u);
        const bool with_user_cuts = GENERATE(false, true);

        std::optional<LinkingCuts> cuts;
        auto model = make_facility_location_model(env, filename, &cuts);

        auto branch_and_bound = BranchAndBound<DefaultNodeInfo>()
                .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
                .with_branching_rule(BranchingRuleT())
                .with_node_selection_rule(NodeSelectionRuleT())
                .with_subtree_depth(subtree_depth)
                .with_n_threads(n_threads)
                .with_time_limit(120);
        if (with_user_cuts) { branch_and_bound.add_callback(*cuts); }
        model.use(branch_and_bound);

        // A second solve checks that the relaxations of the threads are reset between solves.
        for (unsigned int k = 0 ; k < 2 ; ++k) {
            model.optimize();
            INFO(filename << " with " << n_threads << " threads, subtree depth " << subtree_depth << (with_user_cuts ? ", user cuts" : "") << ", solve " << k << ", reason " << model.get_reason() << ", bound " << model.get_best_bound() << ", obj " << model.get_best_obj());
            CHECK(model.get_status() == Optimal);
            CHECK(model.get_best_obj() == Catch::Approx(objective_value));
            CHECK(model.get_best_bound() <= model.get_best_obj() + 1e-6);
        }

    }

}

TEST_CASE("Solve Facility Location Problem instances with a parallel branch-and-bound (most infeasible, best bound)",
          "[branch-and-bound][parallel]") {
    check_parallel_branch_and_bound<MostInfeasible, BestBound>();
}

TEST_CASE("Solve Facility Location Problem instances with a parallel branch-and-bound (pseudo cost, depth first)",
          "[branch-and-bound][parallel]") {
    check_parallel_branch_and_bound<PseudoCost, DepthFirst>();
}

TEST_CASE("Solve Facility Location Problem instances with a parallel branch-and-bound (strong branching, best bound)",
          "[branch-and-bound][parallel]") {
    check_parallel_branch_and_bound<StrongBranching, BestBound>();
}

TEST_CASE("A parallel branch-and-bound rejects deferred node evaluation", "[branch-and-bound][parallel]") {

    Env env;
    auto model = make_facility_location_model(env, "instance_F10_C20__0.txt");

    auto algorithm = BranchAndBound<DefaultNodeInfo>()
            .with_node_optimizer(OPTIMIZER::ContinuousRelaxation())
            .with_branching_rule(MostInfeasible())
            .with_node_selection_rule(BestBound())
            .with_node_evaluation(NodeEvaluation::OnSelection)
            .with_n_threads(2);

    CHECK_THROWS(model.use(algorithm));
    CHECK_THROWS(BranchAndBound<DefaultNodeInfo>().with_n_threads(0));

}
