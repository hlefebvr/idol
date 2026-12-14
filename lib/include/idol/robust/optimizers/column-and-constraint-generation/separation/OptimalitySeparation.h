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

    // Separation problem kept alive during one optimization run, so that the bilevel optimizer can keep its
    // internal state across calls; only its right-hand sides, coefficients and objectives are updated.
    std::unique_ptr<Model> m_model;
    std::unique_ptr<Bilevel::Description> m_description;

    OptimalitySeparation(const OptimalitySeparation& t_src);
    void update_separation_problem(const Model& t_model, const Bilevel::Description& t_description);
protected:
    void initialize() override;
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
     * In any case, the separation reports minus the bilevel lower bound as a certified upper bound, and adds a scenario
     * only if it violates the master solution. With Bilevel::MinMax::AugmentedLagrangian, the penalty is checked at
     * the current master solution whenever no violated scenario is found with the current penalty; this is a variant
     * of the published deferred verification, which checks an estimated incumbent once an estimated gap is closed.
     */
    OptimalitySeparation& with_lazy_certification(bool t_value);
};

#endif //IDOL_CCG_OPTIMALITYSEPARATION_H
