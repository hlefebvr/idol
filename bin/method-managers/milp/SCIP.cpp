//
// Created by henri on 15.12.26.
//

#include "SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"

std::string MILPMethods::SCIP::description() const {
    return "Solving Constraint Integer Programs, with SOS and nonconvex quadratic constraints [https://scipopt.org/]";
}

std::vector<MILPMethod::Conditions> MILPMethods::SCIP::conditions() {

    std::vector<Conditions> result;

    {
        Conditions conditions;
        conditions.requires_scip = true;
        result.emplace_back(conditions);
    }

    return result;
}

std::unique_ptr<idol::OptimizerFactory> MILPMethods::SCIP::get_optimizer_factory(const MILPMethodManager& t_parent, bool t_continuous_relaxation) const {

    auto scip = idol::SCIP();
    scip.with_continuous_relaxation_only(t_continuous_relaxation);

    return std::unique_ptr<idol::OptimizerFactory>(scip.clone());
}
