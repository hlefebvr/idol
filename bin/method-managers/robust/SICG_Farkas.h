#ifndef IDOL_SICG_FARKAS_H
#define IDOL_SICG_FARKAS_H

#include "RobustMethodManager.h"

namespace RobustMethods {
    class SICG_Farkas;
}

class RobustMethods::SICG_Farkas : public RobustMethod {
public:
    [[nodiscard]] unsigned score() const override { return 200; }
    [[nodiscard]] std::string name() const override { return "SICG_Farkas"; }
    [[nodiscard]] std::string description() const override;
    std::vector<Conditions> conditions() override;
    void set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const override;
};

#endif // IDOL_SICG_FARKAS_H
