//
// Created by henri on 15.12.26.
//

#ifndef IDOL_BILEVEL_DEFERREDCERTIFICATION_H
#define IDOL_BILEVEL_DEFERREDCERTIFICATION_H

#include <memory>
#include "idol/general/utils/types.h"

namespace idol {
    class Optimizer;
}

namespace idol::Bilevel {
    struct DeferredCertificate;
    class DeferredCertificationContext;
    class DeferredCertificationInterface;
}

/**
 * The outcome of a deferred certification: a status, a reason, and a certified lower bound on the bilevel
 * problem that was solved without certification (minimization convention).
 */
struct idol::Bilevel::DeferredCertificate {
    SolutionStatus status = Loaded;   ///< Optimal if the saved solve is certified, Feasible otherwise
    SolutionReason reason = NotSpecified; ///< Why the certification stopped (e.g., a time limit)
    double best_bound = -1e20;        ///< Certified lower bound on the optimal value of the saved bilevel problem
};

/**
 * What is needed to certify a solve later, independently of the optimizer that produced it.
 */
class idol::Bilevel::DeferredCertificationContext {
public:
    virtual ~DeferredCertificationContext() = default;

    /** Certifies the saved solve within the resource limits of t_parent. */
    virtual DeferredCertificate certify(const Optimizer& t_parent) = 0;
};

/**
 * Implemented by bilevel optimizers that can return an uncertified estimate and certify it later.
 */
class idol::Bilevel::DeferredCertificationInterface {
public:
    virtual ~DeferredCertificationInterface() = default;

    /** True if the last solve ended with an uncertified estimate. */
    [[nodiscard]] virtual bool has_estimated_bound() const = 0;

    /** An uncertified estimate of the optimal value of the last solve, not a valid bound in general. */
    [[nodiscard]] virtual double get_estimated_bound() const = 0;

    /** Saves the context needed to certify the last solve later. */
    [[nodiscard]] virtual std::unique_ptr<DeferredCertificationContext> save_certification_context() const = 0;

    /** Uses what a certification learned (e.g., algorithmic parameters) as a warm start for the next solves. */
    virtual void update_from_certification(const DeferredCertificationContext& t_context) = 0;
};

#endif //IDOL_BILEVEL_DEFERREDCERTIFICATION_H
