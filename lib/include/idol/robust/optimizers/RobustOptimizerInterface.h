//
// Created by henri on 16.12.26.
//

#ifndef IDOL_ROBUST_OPTIMIZERINTERFACE_H
#define IDOL_ROBUST_OPTIMIZERINTERFACE_H

#include <optional>
#include <vector>
#include "idol/general/utils/Point.h"

namespace idol::Robust {
    class Description;
    class OptimizerInterface;
}

namespace idol::Optimizers::Robust {
    class CutGenerationInterface;
}

/**
 * A factory of robust optimizers whose robust description can be set after construction, for optimizers that build a
 * robust problem and solve it with a factory given by the user (e.g., the max-min relaxation).
 */
class idol::Robust::OptimizerInterface {
public:
    virtual ~OptimizerInterface() = default;

    virtual void set_robust_description(const Description& t_description) = 0;
};

/**
 * A robust optimizer that solves its problem by generating scenarios, each giving a cut of its master problem.
 */
class idol::Optimizers::Robust::CutGenerationInterface {
public:
    struct ActiveCut {
        /** The scenario that generated the cut. */
        PrimalPoint scenario;
        /** The dual value of the cut in the last master problem, if the master problem is continuous. */
        std::optional<double> dual;
    };

    virtual ~CutGenerationInterface() = default;

    /**
     * Restricts the uncertainty set by new bounds on one of its variables, before or between optimizations. The models
     * are built on the uncertainty set of the model (e.g., big-M values derived from its bounds) and then restricted:
     * the bounds may be widened again, up to those of the model. The generated scenarios outside the bounds stop giving
     * cuts and are kept: they give cuts again when the bounds contain them.
     */
    virtual void set_uncertainty_var_bounds(const Var& t_var, double t_lb, double t_ub) = 0;

    /** The cuts of the master problem when the optimization ended. */
    [[nodiscard]] virtual std::vector<ActiveCut> active_cuts() const = 0;

    /**
     * The indices (in active_cuts) of the cuts in an irreducible infeasible subsystem of the solved master problem with
     * the objective cut off just above its optimal value; empty if unavailable (no IIS mechanism, time limit, failure).
     */
    [[nodiscard]] virtual std::optional<std::vector<unsigned int>> compute_iis_of_cuts(double t_time_limit) const { return std::nullopt; }

    /**
     * Whether the last optimization solved the exact problem. If not, the node optimizer solved a problem whose value
     * is not below the exact one: its feasible values (get_best_obj) are valid, but not its bound, which is -infinity.
     */
    [[nodiscard]] virtual bool is_exact() const { return true; }

    /** Requires the next optimizations to solve the exact problem (e.g., when their bound is needed). */
    virtual void require_exact(bool t_value) {}
};

#endif //IDOL_ROBUST_OPTIMIZERINTERFACE_H
