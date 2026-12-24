//
// Created by henri on 14.12.26.
//

#ifndef IDOL_BILEVEL_MINMAX_AUGMENTEDLAGRANGIAN_H
#define IDOL_BILEVEL_MINMAX_AUGMENTEDLAGRANGIAN_H

#include <memory>
#include <optional>
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"

namespace idol::Bilevel {
    class Description;
}

namespace idol::Bilevel::MinMax {
    class AugmentedLagrangian;
}

/**
 * Solves zero-sum bilevel problems with binary leader decisions by a nested column-and-constraint generation
 * on an exact augmented Lagrangian reformulation of the follower problem.
 *
 * Problem class. The leader variables \f$\xi\f$ are binary and appear in the follower problem only in its
 * constraints (and linearly in its objective). The follower problem is a mixed-integer linear problem whose
 * integer variables have finite bounds. The leader objective equals the negative follower objective up to
 * leader-only terms, i.e., the problem is \f$\min_{\xi\in\Xi} g(\xi) - Q(\xi)\f$ with
 * \f$Q(\xi) = \min_y \{ f(\xi,y) : Wy + B\xi \,\square\, h \}\f$.
 *
 * Method. The leader variables in the follower constraints are replaced by a copy \f$z\in[0,1]\f$ and the
 * copy constraint \f$z=\xi\f$ is penalized by \f$\rho\|z-\xi\|_1\f$ (Subramanyam, 2022). For a fixed
 * \f$\rho\f$, dualizing the continuous follower variables yields a two-stage robust problem in which the
 * discrete follower variables play the role of uncertain parameters; it is solved by the column-and-constraint
 * generation optimizer of idol. Since this penalty may not be exact for a given \f$\rho\f$, the multiplier is
 * increased until the necessary optimality condition holds, and it is then verified by solving the
 * corresponding problem with a free multiplier, modeled with SOS1 constraints (Lefebvre and Subramanyam, 2025).
 * Optimality is reported only after this verification, or with an exact penalty. An exact penalty is either given
 * by the user or deduced when every follower constraint that contains a leader variable has its own slack variable:
 * a continuous follower variable that appears in no other follower constraint, can absorb any violation of the
 * constraint, and has a cost in the follower objective (e.g., shortage variables, or the slack variables of a
 * feasibility problem). The penalty \f$\rho^* = \max_j \sum_r (\max(c_r,0)/|a_r|)\,|B_{rj}|\f$ is then exact, with
 * \f$c_r\f$ and \f$a_r\f$ the cost and coefficient of the slack variable of constraint \f$r\f$. A verification
 * optimizer is required only when no exact penalty is available.
 *
 * Follower feasibility. By default, leader decisions for which the follower problem is infeasible are
 * detected with an exact penalized slack problem and excluded by no-good cuts, as required by bilevel
 * feasibility. This check can be turned off when every leader decision is known to admit a follower response.
 *
 * References:
 * - A. Subramanyam (2022). A Lagrangian dual method for two-stage robust optimization with binary
 *   uncertainties. Optimization and Engineering 23(4), 1831--1871.
 * - H. Lefebvre and A. Subramanyam (2025). Correction to: A Lagrangian dual method for two-stage robust
 *   optimization with binary uncertainties. arXiv:2411.04307.
 */
class idol::Bilevel::MinMax::AugmentedLagrangian
        : public OptimizerFactoryWithDefaultParameters<AugmentedLagrangian>,
          public Bilevel::OptimizerInterface {
    const Bilevel::Description* m_description = nullptr;
    std::unique_ptr<OptimizerFactory> m_master_optimizer;
    std::unique_ptr<OptimizerFactory> m_sub_problem_optimizer;
    std::unique_ptr<OptimizerFactory> m_verification_optimizer;
    std::optional<double> m_initial_penalty;
    std::optional<double> m_exact_penalty;
    std::optional<bool> m_follower_feasibility_check;
    std::optional<bool> m_penalty_verification;
    std::optional<bool> m_configuration_reuse;
    bool m_direct_continuous_recourse = false;
protected:
    [[nodiscard]] Optimizer* create(const Model& t_model) const override;
public:
    AugmentedLagrangian() = default;

    explicit AugmentedLagrangian(const Bilevel::Description& t_description);

    AugmentedLagrangian(const AugmentedLagrangian& t_src);

    [[nodiscard]] OptimizerFactory* clone() const override;

    void set_bilevel_description(const Bilevel::Description& t_bilevel_description) override;

    /** Sets the optimizer for the master problems of the inner column-and-constraint generation (MILPs). */
    AugmentedLagrangian& with_master_optimizer(const OptimizerFactory& t_optimizer);

    /** Sets the optimizer for the penalized and exact follower problems (MILPs). */
    AugmentedLagrangian& with_sub_problem_optimizer(const OptimizerFactory& t_optimizer);

    /** Sets the optimizer for the penalty verification problem; it must support SOS1 constraints. It is required
     * only when no exact penalty is given or deduced. */
    AugmentedLagrangian& with_verification_optimizer(const OptimizerFactory& t_optimizer);

    /** Sets the starting penalty; it is increased and verified as needed. Takes precedence over a deduced exact penalty. */
    AugmentedLagrangian& with_initial_penalty(double t_value);

    /** Declares a penalty known to be exact; no penalty update and no verification are performed. */
    AugmentedLagrangian& with_exact_penalty(double t_value);

    /** Enables (default) or disables the exclusion of leader decisions without a feasible follower response. */
    AugmentedLagrangian& with_follower_feasibility_check(bool t_value);

    /**
     * Enables (default) or disables the global verification of the penalty. When disabled, the penalty is still
     * adjusted locally, but the optimizer returns the exact value of the leader decision it found and an uncertified
     * estimate of the optimal value, without optimality proof. The estimate can be certified later through
     * Bilevel::DeferredCertificationInterface, which is how deferred certification in column-and-constraint
     * generation uses it.
     */
    AugmentedLagrangian& with_penalty_verification(bool t_value);

    /**
     * Enables or disables (default) seeding each solve with the follower configurations of previous solves. Each
     * configuration adds a dual block to every inner master problem, so that reusing them often costs more than it
     * saves when the optimizer is solved for many leader decisions, as in column-and-constraint generation.
     */
    AugmentedLagrangian& with_configuration_reuse(bool t_value);

    /** For a continuous follower, solves each fixed-penalty dual block directly while retaining
     *  the configured penalty verification and update logic. */
    AugmentedLagrangian& with_direct_continuous_recourse(bool t_value = true);
};

#endif //IDOL_BILEVEL_MINMAX_AUGMENTEDLAGRANGIAN_H
