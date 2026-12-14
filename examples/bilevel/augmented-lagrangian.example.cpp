//
// Bilevel::MinMax::AugmentedLagrangian: every mode on small bilevel problems.
//
// References:
//  - A. Subramanyam (2022). A Lagrangian dual method for two-stage robust optimization with binary uncertainties.
//    Optimization and Engineering 23(4), 1831-1871.
//  - H. Lefebvre and A. Subramanyam (2025). Correction to: A Lagrangian dual method for two-stage robust
//    optimization with binary uncertainties. arXiv:2411.04307.
//
#include <iostream>
#include <string>
#include <vector>
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/Optimizers_MinMax_AugmentedLagrangian.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"

using namespace idol;

void print_bilevel_result(const std::string& t_title, const Model& t_model, const std::vector<Var>& t_leaders) {
    const auto& optimizer = t_model.optimizer().as<Optimizers::Bilevel::MinMax::AugmentedLagrangian>();
    std::cout << t_title << std::endl;
    std::cout << "  status: " << t_model.get_status() << " (" << t_model.get_reason() << ")"
              << ", objective: " << t_model.get_best_obj() << ", bound: " << t_model.get_best_bound() << std::endl;
    std::cout << "  last penalty: " << optimizer.get_last_penalty()
              << ", exact penalty: " << (optimizer.uses_exact_penalty() ? "yes" : "no")
              << ", no-good cuts: " << optimizer.get_n_no_good_cuts() << std::endl;
    if (t_model.get_n_solutions() > 0) {
        std::cout << "  leader decision:";
        for (const auto& leader : t_leaders) { std::cout << " " << leader.name() << "=" << t_model.get_var_primal(leader); }
        std::cout << std::endl;
    }
}

/**
 * Bilevel problems  min_{xi in Xi} g(xi) - Q(xi),  Q(xi) = min_y { f(xi, y) : W y + B xi >= h },  xi binary.
 */
void bilevel_examples() {

    // A.1 Knapsack interdiction with an exact penalty given by the user.
    // The leader removes one item, the follower packs a knapsack of capacity 4. Integer data and unit leader
    // columns satisfy the sufficient conditions of the correction (Theorem 1), so rho = u - l = 0 - (-18) is exact.
    {
        Env env;
        Model model(env);
        Bilevel::Description description(env);

        const std::vector<double> profit { 6., 5., 4., 3. }, weight { 3., 2., 2., 2. };
        std::vector<Var> xi, y;
        LinExpr<Var> total_profit, negative_profit, total_weight, n_interdictions;
        for (unsigned int i = 0 ; i < 4 ; ++i) {
            xi.emplace_back(model.add_var(0., 1., Binary, 0., "xi_" + std::to_string(i)));
            y.emplace_back(model.add_var(0., 1., Binary, 0., "y_" + std::to_string(i)));
            description.make_lower_level(y.back());
            description.make_lower_level(model.add_ctr(y[i] + xi[i] <= 1., "interdiction_" + std::to_string(i)));
            total_profit += profit[i] * y[i];
            negative_profit += -profit[i] * y[i];
            total_weight += weight[i] * y[i];
            n_interdictions += xi[i];
        }
        description.make_lower_level(model.add_ctr(total_weight <= 4., "capacity"));
        model.add_ctr(n_interdictions <= 1., "budget");    // leader constraint
        description.set_lower_level_obj(negative_profit);  // follower: maximize profit
        model.set_obj_expr(total_profit);                  // leader: minimize the follower's profit

        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(Gurobi())
                          .with_sub_problem_optimizer(Gurobi())
                          .with_exact_penalty(18.));       // no verification, no SOS1 needed
        model.optimize();
        print_bilevel_result("A.1 Knapsack interdiction, exact penalty given", model, xi);
    }

    // A.2 The counterexample of the correction, with a verified penalty.
    // min_xi y s.t. y in argmin { -y : y + xi <= 3/2, y binary }. The original closed form gives rho = 1, which is
    // not optimal; the penalty is doubled and then verified with a free-penalty problem modeled with SOS1.
    {
        Env env;
        Model model(env);
        Bilevel::Description description(env);

        const auto xi = model.add_var(0., 1., Binary, 0., "xi");
        const auto y = model.add_var(0., 1., Binary, 0., "y");
        description.make_lower_level(y);
        description.make_lower_level(model.add_ctr(y + xi <= 1.5, "row"));
        description.set_lower_level_obj(-1. * y);
        model.set_obj_expr(y);

        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(Gurobi())
                          .with_sub_problem_optimizer(Gurobi())
                          .with_verification_optimizer(Gurobi())   // must support SOS1
                          .with_initial_penalty(1.));              // omit to start from u - l
        model.optimize();
        print_bilevel_result("A.2 Counterexample, verified penalty", model, { xi });
    }

    // A.3 Failure interdiction with shortage: the exact penalty is deduced.
    // The leader makes at most two sites fail; a failure at site i creates one unit of demand, served by an
    // emergency unit y_i (one unit available, cost 3) or a shortage s_i (cost 10). The shortage variables are
    // slack variables of their demand constraints (one per constraint, with a cost), so rho* = 10 is exact and no
    // verification optimizer is needed.
    {
        Env env;
        Model model(env);
        Bilevel::Description description(env);

        std::vector<Var> xi, y, s;
        LinExpr<Var> n_failures, n_emergencies;
        AffExpr<Var> cost;
        for (unsigned int i = 0 ; i < 3 ; ++i) {
            xi.emplace_back(model.add_var(0., 1., Binary, 0., "xi_" + std::to_string(i)));
            y.emplace_back(model.add_var(0., 1., Binary, 0., "y_" + std::to_string(i)));
            s.emplace_back(model.add_var(0., Inf, Continuous, 0., "s_" + std::to_string(i)));
            description.make_lower_level(y.back());
            description.make_lower_level(s.back());
            description.make_lower_level(model.add_ctr(y[i] + s[i] >= xi[i], "demand_" + std::to_string(i)));
            n_failures += xi[i];
            n_emergencies += y[i];
            cost += 3. * y[i] + 10. * s[i];
        }
        description.make_lower_level(model.add_ctr(n_emergencies <= 1., "emergency_capacity"));
        model.add_ctr(n_failures <= 2., "failure_budget");
        description.set_lower_level_obj(cost);   // follower: serve demand at minimum cost
        model.set_obj_expr(-1. * cost);          // leader: maximize the follower's cost

        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(Gurobi())
                          .with_sub_problem_optimizer(Gurobi()));
        model.optimize();
        print_bilevel_result("A.3 Failure interdiction, exact penalty deduced", model, xi);
    }

    // A.4 Leader decisions without a follower response are excluded (bilevel feasibility).
    // With xi_1 = xi_2 = 1, the follower constraints y <= 1 - xi_1 and y >= xi_2 have no solution.
    {
        Env env;
        Model model(env);
        Bilevel::Description description(env);

        const auto xi_1 = model.add_var(0., 1., Binary, 0., "xi_1");
        const auto xi_2 = model.add_var(0., 1., Binary, 0., "xi_2");
        const auto y = model.add_var(0., 1., Binary, 0., "y");
        description.make_lower_level(y);
        description.make_lower_level(model.add_ctr(y + xi_1 <= 1., "upper"));
        description.make_lower_level(model.add_ctr(y - xi_2 >= 0., "lower"));
        description.set_lower_level_obj(-1. * y);
        model.set_obj_expr(y);

        model.use(Bilevel::MinMax::AugmentedLagrangian(description)
                          .with_master_optimizer(Gurobi())
                          .with_sub_problem_optimizer(Gurobi())
                          .with_exact_penalty(1.));   // the follower check is on by default
        model.optimize();
        print_bilevel_result("A.4 Follower feasibility check", model, { xi_1, xi_2 });
    }

}

int main() {

    bilevel_examples();

    return 0;
}
