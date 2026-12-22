//
// Created by henri on 22.12.26.
//

#ifndef IDOL_OPTIMIZERFACTORYWITHUNIVERSALCALLBACKS_H
#define IDOL_OPTIMIZERFACTORYWITHUNIVERSALCALLBACKS_H

namespace idol {
    class CallbackFactory;
    class OptimizerFactoryWithUniversalCallbacks;
}

/**
 * A factory of optimizers that run universal callbacks (idol::Callback): an algorithm that needs lazy constraints in a
 * MILP it solves (e.g., a cut generation inside the branch-and-bound of the MILP solver) accepts any optimizer factory
 * implementing this interface (Cplex, Gurobi, SCIP, GLPK).
 */
class idol::OptimizerFactoryWithUniversalCallbacks {
public:
    virtual ~OptimizerFactoryWithUniversalCallbacks() = default;

    /** Adds a callback, created for every optimizer this factory creates. */
    virtual OptimizerFactoryWithUniversalCallbacks& add_callback(const CallbackFactory& t_callback) = 0;

    /** Declares that callbacks may add lazy constraints (a no-op for solvers that always accept them). */
    virtual OptimizerFactoryWithUniversalCallbacks& with_lazy_cut(bool t_value) = 0;
};

#endif //IDOL_OPTIMIZERFACTORYWITHUNIVERSALCALLBACKS_H
