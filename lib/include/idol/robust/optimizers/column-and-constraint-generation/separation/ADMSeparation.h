#ifndef IDOL_CCG_ADM_SEPARATION_H
#define IDOL_CCG_ADM_SEPARATION_H

#include <memory>
#include "idol/robust/optimizers/column-and-constraint-generation/separation/Separation.h"
#include "idol/general/optimizers/OptimizerFactory.h"

namespace idol::Robust::CCG { class ADMSeparation; }

/** Proposes violated scenarios by alternating uncertainty and recourse-dual blocks. Never certifies a bound. */
class idol::Robust::CCG::ADMSeparation : public Separation {
    std::unique_ptr<OptimizerFactory> m_sub_optimizer;
public:
    ADMSeparation() = default;
    ADMSeparation(const ADMSeparation& t_src);
    [[nodiscard]] Separation* clone() const override { return new ADMSeparation(*this); }
    ADMSeparation& with_sub_problem_optimizer(const OptimizerFactory& t_optimizer);
protected:
    void operator()() override;
};

#endif
