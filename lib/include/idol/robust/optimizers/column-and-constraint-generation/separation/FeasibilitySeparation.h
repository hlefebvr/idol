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
    bool m_intrinsic_dual_bounds = false;

    FeasibilitySeparation(const FeasibilitySeparation& t_src);
public:
    [[nodiscard]] bool checks_feasibility() const override { return true; }
    FeasibilitySeparation() = default;

    void operator()() override;
    [[nodiscard]] Separation* clone() const override { return new FeasibilitySeparation(*this); }

    FeasibilitySeparation& with_bilevel_optimizer(const OptimizerFactory& t_optimizer);

    /** Each unit-cost feasibility slack bounds the dual of its constraint by one. */
    FeasibilitySeparation& with_intrinsic_dual_bounds(bool t_value = true) {
        m_intrinsic_dual_bounds = t_value;
        return *this;
    }

    /**
     * Lets the bilevel optimizer stop at the first scenario with a positive minimal slack, through its best-objective
     * stop; the separation is then solved to proved optimality only when no such scenario exists. Robust feasibility
     * is certified only if the bilevel lower bound is at least minus the feasibility tolerance.
     */
    FeasibilitySeparation& with_lazy_certification(bool t_value);

    FeasibilitySeparation& with_integer_slack_variables(bool t_value);

    FeasibilitySeparation& with_bounds_on_slack_variables(bool t_value);

    /** Converts a continuous-recourse separation problem into its unit-cost feasibility-slack problem. */
    static void add_feasibility_slacks(Model& t_model, Bilevel::Description& t_description,
                                       bool t_integer_slacks = false, bool t_bound_slacks = false);

    std::pair<idol::Model, idol::Bilevel::Description> build_separation_problem() override;
};

#endif //IDOL_CCG_FEASIBILITYSEPARATION_H
