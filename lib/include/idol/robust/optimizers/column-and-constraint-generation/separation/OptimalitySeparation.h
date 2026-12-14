//
// Created by Henri on 21/01/2026.
//

#ifndef IDOL_CCG_OPTIMALITYSEPARATION_H
#define IDOL_CCG_OPTIMALITYSEPARATION_H
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/Separation.h"

namespace idol::Robust::CCG {
    class OptimalitySeparation;
}

class idol::Robust::CCG::OptimalitySeparation : public idol::Robust::CCG::Separation {
    std::unique_ptr<OptimizerFactory> m_bilevel_optimizer;
    std::optional<bool> m_lazy_certification;

    OptimalitySeparation(const OptimalitySeparation& t_src);
public:
    [[nodiscard]] bool certifies_optimality() const override { return true; }
    [[nodiscard]] bool requires_feasibility_certificate() const override { return true; }
    OptimalitySeparation() = default;

    void operator()() override;
    [[nodiscard]] Separation* clone() const override { return new OptimalitySeparation(*this); }

    OptimalitySeparation& with_bilevel_optimizer(const OptimizerFactory& t_optimizer);

    /**
     * Lets the bilevel optimizer stop at the first scenario that violates the current master solution, through its
     * best-objective stop; the separation is then solved to proved optimality only when no such scenario exists.
     * With Bilevel::MinMax::AugmentedLagrangian, the penalty is therefore verified only at the end of the outer loop.
     */
    OptimalitySeparation& with_lazy_certification(bool t_value);
};

#endif //IDOL_CCG_OPTIMALITYSEPARATION_H
