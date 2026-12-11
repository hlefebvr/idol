#ifndef IDOL_BILEVEL_MULTIPLIERVALIDATION_H
#define IDOL_BILEVEL_MULTIPLIERVALIDATION_H

namespace idol::Bilevel {
    class MultiplierValidationFactory;
    class MultiplierValidationInterface;
    enum class MultiplierValidationStatus;
}

enum class idol::Bilevel::MultiplierValidationStatus {
    Verified,
    Corrected,
    Inconclusive
};

class idol::Bilevel::MultiplierValidationInterface {
public:
    virtual ~MultiplierValidationInterface() = default;
    [[nodiscard]] virtual MultiplierValidationStatus validate_multiplier() = 0;
};

class idol::Bilevel::MultiplierValidationFactory {
public:
    virtual ~MultiplierValidationFactory() = default;
    [[nodiscard]] virtual bool automatic_multiplier_validation_enabled() const = 0;
};

#endif //IDOL_BILEVEL_MULTIPLIERVALIDATION_H
