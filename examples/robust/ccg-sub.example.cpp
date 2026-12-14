//
// Column-and-constraint generation for two-stage robust problems with binary uncertainty, following
// Subramanyam (2022) with the correction of Lefebvre and Subramanyam (2025).
//
// The adversarial problems of CCG are zero-sum bilevel problems in which the uncertainty is the leader. With binary
// uncertainty, they are solved by Bilevel::MinMax::AugmentedLagrangian, which penalizes a copy of the uncertainty in
// the second-stage problem by rho ||z - u||_1 and solves the result by a nested CCG. The penalty rho must be exact
// for the adversarial value to be exact; this example verifies it in two ways:
//  1. at every adversarial problem, so that every upper bound of the outer CCG is proved;
//  2. only at the end of the outer CCG (lazy certification), as recommended by the correction.
//
// References:
//  - A. Subramanyam (2022). A Lagrangian dual method for two-stage robust optimization with binary uncertainties.
//    Optimization and Engineering 23(4), 1831-1871.
//  - H. Lefebvre and A. Subramanyam (2025). Correction to: A Lagrangian dual method for two-stage robust
//    optimization with binary uncertainties. arXiv:2411.04307.
//
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

using namespace idol;

/**
 * Back-ups and one emergency unit.
 *
 * First stage: a back-up x_i at site i costs 4. Uncertainty: at most two of the three sites fail (u_i = 1).
 * Second stage: each failed site is covered by its back-up or by the emergency unit y_i, at cost 3; a single
 * emergency unit is available:
 *
 *   min  4 (x_1 + x_2 + x_3) + max_{u in U} min_y { 3 (y_1 + y_2 + y_3) : x_i + y_i >= u_i, y_1 + y_2 + y_3 <= 1 },
 *   U = { u in {0,1}^3 : u_1 + u_2 + u_3 <= 2 }.
 *
 * With a single back-up, the two other sites may fail together and cannot both be covered: the problem has no
 * complete recourse. The optimal cost is 11, with two back-ups and one use of the emergency unit.
 */
struct Instance {
    Env env;
    Model model { env };
    Model uncertainty_set { env };
    std::unique_ptr<Robust::Description> robust;
    Bilevel::Description stages { env };
    std::vector<Var> x;

    Instance() {

        std::vector<Var> u;
        std::vector<Ctr> demand;
        LinExpr<Var> n_emergencies, n_failures;

        for (unsigned int i = 0 ; i < 3 ; ++i) {
            x.push_back(model.add_var(0, 1, Binary, 4, "x_" + std::to_string(i)));
            u.push_back(uncertainty_set.add_var(0, 1, Binary, 0, "u_" + std::to_string(i)));
            n_failures += u[i];

            // Second-stage variables and constraints are declared as the lower level of the description.
            const auto y = model.add_var(0, 1, Binary, 3, "y_" + std::to_string(i));
            stages.make_lower_level(y);
            n_emergencies += y;

            demand.push_back(model.add_ctr(x[i] + y >= 0, "demand_" + std::to_string(i)));
            stages.make_lower_level(demand[i]);
        }

        stages.make_lower_level(model.add_ctr(n_emergencies <= 1, "emergency_capacity"));
        uncertainty_set.add_ctr(n_failures <= 2);

        // The right-hand side of demand_i is u_i.
        robust = std::make_unique<Robust::Description>(uncertainty_set);
        for (unsigned int i = 0 ; i < 3 ; ++i) {
            robust->set_uncertain_rhs(demand[i], u[i]);
        }

    }
};

/**
 * When the penalty of the optimality separation is verified with problem T (SOS1 constraints).
 *  - Systematic: at every optimality separation, so every upper bound of CCG is certified.
 *  - Lazy (idol's variant): each separation stops at the first scenario that violates the current master solution;
 *    T is solved, at the current master solution, only when no such scenario is found with the current penalty.
 *  - Deferred (Lefebvre and Subramanyam, 2025): separations are not verified and return an estimated upper bound;
 *    T is solved for the best estimated incumbent once the estimated gap closes. If the estimate was too optimistic,
 *    the certified value replaces it, the penalty is increased, and CCG continues with its existing master problem.
 */
enum class Certification { Systematic, Lazy, Deferred };

/**
 * Builds the CCG optimizer. Both adversarial problems are solved by Bilevel::MinMax::AugmentedLagrangian.
 *
 * - FeasibilitySeparation looks for a scenario in which the second stage has no solution. It adds a slack variable to
 *   every second-stage constraint and maximizes the minimal total slack. Since each constraint has its own slack
 *   variable, the optimizer deduces an exact penalty and needs no verification; and since every scenario has a
 *   response, its follower feasibility check is disabled.
 * - OptimalitySeparation looks for a scenario with the largest second-stage cost. It runs only after the first-stage
 *   decision has passed the feasibility check, so the follower feasibility check is disabled as well. Its penalty is
 *   not known to be exact: it is increased until the copy agrees with the scenario, and verified as above.
 */
Robust::ColumnAndConstraintGeneration make_ccg(const Instance& t_instance, Certification t_certification) {

    const auto feasibility_solver = Bilevel::MinMax::AugmentedLagrangian()
            .with_master_optimizer(Gurobi())
            .with_sub_problem_optimizer(Gurobi())
            .with_follower_feasibility_check(false);

    auto optimality_solver = Bilevel::MinMax::AugmentedLagrangian()
            .with_master_optimizer(Gurobi())
            .with_sub_problem_optimizer(Gurobi())
            .with_verification_optimizer(Gurobi())
            .with_follower_feasibility_check(false);

    auto optimality_separation = Robust::CCG::OptimalitySeparation();
    if (t_certification == Certification::Lazy) {
        optimality_separation.with_lazy_certification(true);
    } else if (t_certification == Certification::Deferred) {
        optimality_solver.with_penalty_verification(false);
        optimality_separation.with_deferred_certification(true);
    }
    optimality_separation.with_bilevel_optimizer(optimality_solver);

    auto ccg = Robust::ColumnAndConstraintGeneration(*t_instance.robust, t_instance.stages);

    // The master problem must distinguish infeasibility from unboundedness to prove robust infeasibility.
    ccg.with_master_optimizer(Gurobi().with_infeasible_or_unbounded_info(true));

    ccg.add_separation(Robust::CCG::FeasibilitySeparation()
                               .with_bilevel_optimizer(feasibility_solver)
                               .with_lazy_certification(t_certification == Certification::Lazy));

    ccg.add_separation(optimality_separation);

    return ccg;
}

void solve_and_print(const std::string& t_title, Certification t_certification) {

    Instance instance;
    instance.model.use(make_ccg(instance, t_certification));
    instance.model.optimize();

    const auto& model = instance.model;
    const auto& ccg = model.optimizer().as<Optimizers::Robust::ColumnAndConstraintGeneration>();

    std::cout << t_title << std::endl;
    std::cout << "  status: " << model.get_status() << " (" << model.get_reason() << ")"
              << ", objective: " << model.get_best_obj() << ", bound: " << model.get_best_bound()
              << ", iterations: " << ccg.get_n_iterations() << ", scenarios: " << ccg.get_n_scenarios()
              << ", deferred certifications: " << ccg.get_n_certifications() << std::endl;
    std::cout << "  back-ups:";
    for (const auto& var : instance.x) {
        std::cout << " " << var.name() << "=" << model.get_var_primal(var);
    }
    std::cout << std::endl;

}

int main() {

    solve_and_print("Systematic certification", Certification::Systematic);
    solve_and_print("Lazy certification", Certification::Lazy);
    solve_and_print("Deferred certification", Certification::Deferred);

    return 0;
}
