#ifndef IDOL_CCG_CVCCG_SEPARATION_H
#define IDOL_CCG_CVCCG_SEPARATION_H

#include <memory>
#include "idol/robust/optimizers/column-and-constraint-generation/separation/Separation.h"
#include "idol/general/optimizers/OptimizerFactory.h"

namespace idol::Robust::CCG { class CVCCGSeparation; }

/**
 * Exact outer separation by CVCCG at the current first-stage decision.
 * Requires complete recourse, no uncertain matrix coefficients, and integer first-stage decisions.
 * The fixed-decision max-min relaxation equals the original worst-case recourse value.
 */
class idol::Robust::CCG::CVCCGSeparation : public Separation {
    std::unique_ptr<OptimizerFactory> m_master_optimizer;
    std::unique_ptr<OptimizerFactory> m_deterministic_optimizer;
public:
    CVCCGSeparation() = default;
    CVCCGSeparation(const CVCCGSeparation& t_src);
    [[nodiscard]] Separation* clone() const override { return new CVCCGSeparation(*this); }
    [[nodiscard]] bool certifies_optimality() const override { return true; }
    CVCCGSeparation& with_master_optimizer(const OptimizerFactory& t_optimizer);
    CVCCGSeparation& with_deterministic_optimizer(const OptimizerFactory& t_optimizer);
protected:
    void operator()() override;
};

#endif
