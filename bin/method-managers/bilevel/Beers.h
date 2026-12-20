//
// Created by Henri on 16/12/2026.
//

#ifndef IDOL_BILEVELMETHODS_BEERS_H
#define IDOL_BILEVELMETHODS_BEERS_H

#include "BilevelMethodManager.h"

namespace BilevelMethods {
    class Beers;
}

class BilevelMethods::Beers : public BilevelMethod {
public:
    [[nodiscard]] unsigned score() const override { return 1500; }
    [[nodiscard]] std::string name() const override { return "BEERS"; }
    [[nodiscard]] std::string description() const override;
    std::vector<Conditions> conditions() override;
    [[nodiscard]] std::unique_ptr<idol::OptimizerFactory> get_optimizer_factory(const BilevelMethodManager& t_parent) const override;
};

#endif //IDOL_BILEVELMETHODS_BEERS_H
