//
// Created by henri on 22.12.26.
//

#include <iostream>
#include "KAdaptability.h"
#include "../milp/MILPMethodManager.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/node-selection-rules/factories/BestBound.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"
#include "idol/robust/optimizers/k-adaptability/KAdaptabilityBranchAndBound.h"

std::string RobustMethods::KAdaptability::description() const {
    return "K-adaptability branch-and-bound from Subramanyam, Gounaris and Wiesemann (2020); [https://doi.org/10.1007/s12532-019-00174-2].";
}

std::vector<RobustMethod::Conditions> RobustMethods::KAdaptability::conditions() {
    Conditions conditions;
    conditions.requires_two_stage_problem = true;
    conditions.requires_decision_independent_uncertainty_set = true;
    return { conditions };
}

void RobustMethods::KAdaptability::set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const {

    const auto& args = t_manager.args();

    if (args.n_policies == static_cast<unsigned int>(-1) || args.n_policies == 0) {
        std::cerr << "K-adaptability requires --n-policies K with K >= 1." << std::endl;
        exit(1);
    }

    const auto mode = args.kadaptability_optimizer.empty() ? std::string("idol") : args.kadaptability_optimizer;
    std::cout << "-- K-adaptability with K = " << args.n_policies << ", formulation solved by " << mode << "." << std::endl;

    auto k_adaptability = idol::Robust::KAdaptabilityBranchAndBound(t_manager.robust_description(), t_manager.bilevel_description(), args.n_policies);
    k_adaptability.with_separation_optimizer(*MILPMethodManager::get_sub_milp_optimizer(args));

    if (mode == "cplex") {
        k_adaptability.with_optimizer(idol::Cplex());
    } else {
        auto branch_and_bound = idol::BranchAndBound<idol::Robust::KAdaptability::NodeInfo>();
        branch_and_bound.with_node_optimizer(*MILPMethodManager::get_sub_milp_optimizer(args, mode == "idol"));
        branch_and_bound.with_node_selection_rule(idol::BestBound());
        k_adaptability.with_optimizer(branch_and_bound);
    }

    t_model.use(k_adaptability);

}
