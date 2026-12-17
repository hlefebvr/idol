//
// Created by Henri on 14/12/2026.
//

#ifndef IDOL_CCG_ALD_H
#define IDOL_CCG_ALD_H

#include "RobustMethodManager.h"

namespace RobustMethods {
    class CCG_ALD;
    class CCG_ALD_Systematic;
    class CCG_ALD_Lazy;
    class CCG_ALD_Deferred;
}

class RobustMethods::CCG_ALD : public RobustMethod {
public:
    enum class Certification { Systematic, Lazy, Deferred };
private:
    Certification m_certification;
public:
    explicit CCG_ALD(Certification t_certification = Certification::Lazy) : m_certification(t_certification) {}
    [[nodiscard]] unsigned score() const override { return 250; }
    [[nodiscard]] std::string name() const override { return "CCG_ALD"; }
    [[nodiscard]] std::string description() const override;
    std::vector<Conditions> conditions() override;
    void set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const override;
};

class RobustMethods::CCG_ALD_Systematic : public CCG_ALD {
public:
    CCG_ALD_Systematic() : CCG_ALD(Certification::Systematic) {}
    [[nodiscard]] unsigned score() const override { return 200; }
    [[nodiscard]] std::string name() const override { return "CCG_ALD_Systematic"; }
};

class RobustMethods::CCG_ALD_Lazy : public CCG_ALD {
public:
    CCG_ALD_Lazy() : CCG_ALD(Certification::Lazy) {}
    [[nodiscard]] unsigned score() const override { return 200; }
    [[nodiscard]] std::string name() const override { return "CCG_ALD_Lazy"; }
};

class RobustMethods::CCG_ALD_Deferred : public CCG_ALD {
public:
    CCG_ALD_Deferred() : CCG_ALD(Certification::Deferred) {}
    [[nodiscard]] unsigned score() const override { return 200; }
    [[nodiscard]] std::string name() const override { return "CCG_ALD_Deferred"; }
};

#endif //IDOL_CCG_ALD_H
