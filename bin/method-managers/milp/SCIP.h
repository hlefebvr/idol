//
// Created by henri on 15.12.26.
//

#ifndef IDOL_MILP_METHODS_SCIP_H
#define IDOL_MILP_METHODS_SCIP_H

#include "MILPMethodManager.h"

namespace MILPMethods {
    class SCIP;
}

class MILPMethods::SCIP : public MILPMethod {
public:
    // Below the other MILP solvers, so that the default choice is unchanged: SCIP is chosen when it is the only
    // applicable solver, e.g., for SOS or quadratic constraints without Gurobi or Cplex.
    [[nodiscard]] unsigned score() const override { return 150; }
    [[nodiscard]] std::string name() const override { return "SCIP"; }
    [[nodiscard]] std::string description() const override;
    std::vector<Conditions> conditions() override;
    [[nodiscard]] std::unique_ptr<idol::OptimizerFactory> get_optimizer_factory(const MILPMethodManager& t_parent, bool t_continuous_relaxation) const override;
};

#endif //IDOL_MILP_METHODS_SCIP_H
