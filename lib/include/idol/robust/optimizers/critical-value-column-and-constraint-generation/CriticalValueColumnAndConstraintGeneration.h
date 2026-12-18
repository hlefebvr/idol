//
// Created by Henri on 15/04/2026.
//

#ifndef IDOL_CRITICALVALUECOLUMNANDCONSTRAINTGENERATION_H
#define IDOL_CRITICALVALUECOLUMNANDCONSTRAINTGENERATION_H

#include <idol/general/optimizers/OptimizerFactory.h>
#include <memory>
#include <optional>
#include "idol/robust/optimizers/RobustOptimizerInterface.h"

namespace idol::Robust {
    class Description;
    class CriticalValueColumnAndConstraintGeneration;
}

class idol::Robust::CriticalValueColumnAndConstraintGeneration : public OptimizerFactoryWithDefaultParameters<CriticalValueColumnAndConstraintGeneration>, public Robust::OptimizerInterface {
    const Description* m_description = nullptr;
    std::unique_ptr<OptimizerFactory> m_master_optimizer_factory;
    std::unique_ptr<OptimizerFactory> m_deterministic_optimizer_factory;
    std::optional<bool> m_use_indicator;
protected:
    [[nodiscard]] Optimizer* create(const Model& t_model) const override;
    CriticalValueColumnAndConstraintGeneration(const CriticalValueColumnAndConstraintGeneration& t_src);
public:
    CriticalValueColumnAndConstraintGeneration() = default;

    CriticalValueColumnAndConstraintGeneration(const Robust::Description& t_description);

    void set_robust_description(const Description& t_description) override;

    [[nodiscard]] OptimizerFactory* clone() const override;

    CriticalValueColumnAndConstraintGeneration& with_master_optimizer(const OptimizerFactory& t_optimizer);
    CriticalValueColumnAndConstraintGeneration& with_deterministic_optimizer(const OptimizerFactory& t_optimizer);
    CriticalValueColumnAndConstraintGeneration& with_indicator(bool t_value);
};

#endif //IDOL_CRITICALVALUECOLUMNANDCONSTRAINTGENERATION_H