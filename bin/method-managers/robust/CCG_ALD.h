//
// Created by Henri on 14/12/2026.
//

#ifndef IDOL_CCG_ALD_H
#define IDOL_CCG_ALD_H

#include "RobustMethodManager.h"

namespace RobustMethods {
    class CCG_ALD;
}

class RobustMethods::CCG_ALD : public RobustMethod {
public:
    [[nodiscard]] unsigned score() const override { return 250; }
    [[nodiscard]] std::string name() const override { return "CCG_ALD"; }
    [[nodiscard]] std::string description() const override;
    std::vector<Conditions> conditions() override;
    void set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const override;
};

#endif //IDOL_CCG_ALD_H
