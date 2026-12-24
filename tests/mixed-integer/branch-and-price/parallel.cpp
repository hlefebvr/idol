#include <catch2/catch_all.hpp>
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/callbacks/heuristics/IntegerMaster.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/FarkasPricing.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/infeasibility-strategies/ArtificialCosts.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/Neame.h"
#include "idol/modeling.h"
#include <typeinfo>
#include "idol/mixed-integer/problems/generalized-assignment-problem/GAP_Instance.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/HiGHS.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/Osi/Osi.h"

using namespace Catch::literals;
using namespace idol;

TEST_CASE("Solve Generalized Assignment Problem instances by branch-and-price with several threads",
          "[branch-and-bound][assignment][parallel]") {

    using namespace Problems::GAP;

    Env env;

    const auto [filename, objective_value] = GENERATE(
            std::make_pair<std::string, double>("GAP_instance0.txt", -233.),
            std::make_pair<std::string, double>("GAP_instance1.txt", -22.),
            std::make_pair<std::string, double>("GAP_instance2.txt", -40.)
    );
    const unsigned int n_threads = GENERATE(1, 2, 4);
    const unsigned int subtree_depth = GENERATE(0, 1);
    const bool branching_on_sub_problem = GENERATE(true, false);
    const bool farkas_pricing = std::string(typeid(OPTIMIZER).name()).find("HiGHS") == std::string::npos ? GENERATE(true, false) : GENERATE(false); // HiGHS gives no Farkas certificate
    const bool integer_master_heuristic = GENERATE(false, true);
    const double smoothing_factor = GENERATE(0., .5);

    const auto instance = read_instance("../../data/generalized-assignment-problem/" + filename);
    const unsigned int n_agents = instance.n_agents();
    const unsigned int n_jobs = instance.n_jobs();

    Annotation decomposition(env, "by_machines", MasterId);

    Model model(env);
    auto x = Var::make_vector(env, Dim<2>(n_agents, n_jobs), 0., 1., Binary, 0., "x");
    model.add_vector<Var, 2>(x);

    for (unsigned int i = 0 ; i < n_agents ; ++i) {
        Ctr capacity(env, idol_Sum(j, Range(n_jobs), instance.resource_consumption(i, j) * x[i][j]) <= instance.capacity(i), "capacity_" + std::to_string(i));
        capacity.set(decomposition, i);
        model.add(capacity);
    }

    for (unsigned int j = 0 ; j < n_jobs ; ++j) {
        model.add_ctr(idol_Sum(i, Range(n_agents), x[i][j]) == 1, "assignment_" + std::to_string(j));
    }

    model.set_obj_expr(idol_Sum(i, Range(n_agents), idol_Sum(j, Range(n_jobs), instance.cost(i, j) * x[i][j])));

    std::unique_ptr<DantzigWolfe::InfeasibilityStrategyFactory> infeasibility_strategy(farkas_pricing ?
        (DantzigWolfe::InfeasibilityStrategyFactory*) new DantzigWolfe::FarkasPricing() :
        (DantzigWolfe::InfeasibilityStrategyFactory*) new DantzigWolfe::ArtificialCosts()
    );

    const auto column_generation = DantzigWolfeDecomposition(decomposition)
            .with_master_optimizer(OPTIMIZER::ContinuousRelaxation())
            .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(OPTIMIZER()))
            .with_hard_branching(branching_on_sub_problem)
            .with_infeasibility_strategy(*infeasibility_strategy)
            .with_dual_price_smoothing_stabilization(DantzigWolfe::Neame(smoothing_factor))
            .with_logs(false);

    model.use(
            BranchAndBound<DefaultNodeInfo>()
                    .with_node_optimizer(column_generation)
                    .with_branching_rule(MostInfeasible())
                    .with_node_selection_rule(BestBound())
                    .with_subtree_depth(subtree_depth)
                    .with_n_threads(n_threads)
                    .with_time_limit(120)
                    .conditional(integer_master_heuristic, [](auto& t_bab) {
                        t_bab.add_callback(Heuristics::IntegerMaster().with_optimizer(OPTIMIZER().with_presolve(false)));
                    })
                    .with_logs(false)
    );

    WHEN("The instance \"" + filename + "\" is solved with " + std::to_string(n_threads) + " threads, subtree depth "
         + std::to_string(subtree_depth) + (farkas_pricing ? ", Farkas pricing" : ", artificial costs")
         + (branching_on_sub_problem ? ", branching on the sub-problems" : ", branching on the master")
         + (integer_master_heuristic ? ", the integer master heuristic" : "")
         + " and smoothing factor " + std::to_string(smoothing_factor)) {

        for (unsigned int solve = 0 ; solve < 2 ; ++solve) {
            model.optimize();
            CHECK(model.get_status() == Optimal);
            CHECK(model.get_best_obj() == Catch::Approx(objective_value));
            CHECK(model.get_best_bound() <= model.get_best_obj() + 1e-6);
        }

    }

}
