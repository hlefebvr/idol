//
// Created by Henri on 21/01/2026.
//

#ifndef IDOL_CCG_FEASIBILITYSEPARATION_H
#define IDOL_CCG_FEASIBILITYSEPARATION_H
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/Separation.h"

namespace idol::Robust::CCG {
    class FeasibilitySeparation;
}

class idol::Robust::CCG::FeasibilitySeparation : public idol::Robust::CCG::Separation {
    std::unique_ptr<OptimizerFactory> m_bilevel_optimizer;
    std::optional<bool> m_with_integer_slack_variables;
    std::optional<bool> m_with_slack_variable_bounding;
    std::optional<bool> m_lazy_certification;

    FeasibilitySeparation(const FeasibilitySeparation& t_src);
public:
    [[nodiscard]] bool checks_feasibility() const override { return true; }
    FeasibilitySeparation() = default;

    void operator()() override;
    [[nodiscard]] Separation* clone() const override { return new FeasibilitySeparation(*this); }

    FeasibilitySeparation& with_bilevel_optimizer(const OptimizerFactory& t_optimizer);

    /**
     * Lets the bilevel optimizer stop at the first scenario that violates the current master solution, through its
     * best-objective stop; the separation is then solved to proved optimality only when no such scenario exists.
     * With Bilevel::MinMax::AugmentedLagrangian, the penalty is therefore verified only at the end of the outer loop.
     */
    FeasibilitySeparation& with_lazy_certification(bool t_value);

    FeasibilitySeparation& with_integer_slack_variables(bool t_value);

    FeasibilitySeparation& with_bounds_on_slack_variables(bool t_value);

    std::pair<idol::Model, idol::Bilevel::Description> build_separation_problem() override;
};

#endif //IDOL_CCG_FEASIBILITYSEPARATION_H
