//
// Created by Henri on 02/04/2026.
//

#ifndef IDOL_BOUNDROUNDING_H
#define IDOL_BOUNDROUNDING_H
#include "AbstractPresolver.h"
#include "idol/mixed-integer/modeling/annotations/Annotation.h"
#include <optional>

namespace idol::Presolvers {
    class BoundRounding;
}

class idol::Presolvers::BoundRounding : public AbstractPresolver {
    unsigned int m_n_total_changes = 0;
    std::optional<Annotation<bool>> m_protected_variables;
public:
    BoundRounding& with_protected_variables(Annotation<bool> t_annotation) {
        m_protected_variables = std::move(t_annotation); return *this;
    }
    Status execute(Model& t_model) override;
    void reset() override { m_n_total_changes = 0; }
    void log_after_termination() const override;
    [[nodiscard]] AbstractPresolver* clone() const override;
};

#endif //IDOL_BOUNDROUNDING_H
