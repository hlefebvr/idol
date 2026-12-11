//
// Created by Henri on 02/04/2026.
//

#ifndef IDOL_VARIABLEFIXING_H
#define IDOL_VARIABLEFIXING_H

#include "AbstractPresolver.h"
#include "idol/mixed-integer/modeling/expressions/LinExpr.h"
#include "idol/mixed-integer/modeling/annotations/Annotation.h"
#include <optional>

namespace idol::Presolvers {
    class VariableFixing;
}

class idol::Presolvers::VariableFixing : public AbstractPresolver {
    unsigned int m_n_total_changes = 0;
    std::optional<Annotation<bool>> m_protected_variables;
    std::unique_ptr<Transformation> m_transformation;
public:
    VariableFixing() = default;
    VariableFixing(const VariableFixing& t_src) : m_protected_variables(t_src.m_protected_variables) {}
    VariableFixing& with_protected_variables(Annotation<bool> t_annotation) {
        m_protected_variables = std::move(t_annotation); return *this;
    }
    Status execute(Model& t_model) override;
    void reset() override { m_n_total_changes = 0; m_transformation.reset(); }
    [[nodiscard]] std::unique_ptr<Transformation> take_transformation() override { return std::move(m_transformation); }
    void log_after_termination() const override;
    [[nodiscard]] AbstractPresolver* clone() const override;
};

#endif //IDOL_VARIABLEFIXING_H
