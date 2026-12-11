//
// Created by Henri on 22/04/2026.
//

#ifndef IDOL_BILEVEL_PADM_H
#define IDOL_BILEVEL_PADM_H

#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"
#include "idol/mixed-integer/optimizers/padm/PADM.h"

namespace idol::Bilevel {
    class PADM;
}

class idol::Bilevel::PADM : public OptimizerFactoryWithDefaultParameters<PADM>, public Bilevel::OptimizerInterface {
    const Description* m_description = nullptr;
    std::unique_ptr<OptimizerFactory> m_single_level_optimizer;
    ADM::Style m_style = ADM::GaussSeidel;
protected:
    Optimizer *create(const Model &t_model) const override;
public:
    PADM() = default;

    explicit PADM(const Bilevel::Description& t_description);

    PADM(const PADM& t_src);

    void set_bilevel_description(const Description &t_bilevel_description) override;

    [[nodiscard]] OptimizerFactory *clone() const override;

    PADM& with_single_level_optimizer(const OptimizerFactory& t_deterministic_optimizer);

    /** Selects the update style of the internal PADM solver. */
    PADM& with_style(ADM::Style t_style);

    PADM& operator+=(const OptimizerFactory& t_optimizer) { return with_single_level_optimizer(t_optimizer); }
};

#endif //IDOL_BILEVEL_PADM_H
