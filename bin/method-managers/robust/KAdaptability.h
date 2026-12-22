//
// Created by henri on 22.12.26.
//

#ifndef IDOL_CL_KADAPTABILITY_H
#define IDOL_CL_KADAPTABILITY_H

#include "RobustMethodManager.h"

namespace RobustMethods {
    class KAdaptability;
}

class RobustMethods::KAdaptability : public RobustMethod {
public:
    [[nodiscard]] unsigned score() const override { return 0; }
    [[nodiscard]] std::string name() const override { return "k-adaptability"; }
    [[nodiscard]] std::string description() const override;
    std::vector<Conditions> conditions() override;
    void set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const override;
};

#endif //IDOL_CL_KADAPTABILITY_H
