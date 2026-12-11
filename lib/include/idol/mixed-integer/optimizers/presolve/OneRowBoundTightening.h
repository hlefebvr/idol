//
// Created by Henri on 02/04/2026.
//

#ifndef IDOL_ONEROWBOUNDTIGHTENING_H
#define IDOL_ONEROWBOUNDTIGHTENING_H

#include "AbstractPresolver.h"
#include "idol/mixed-integer/modeling/expressions/LinExpr.h"
#include "idol/mixed-integer/modeling/annotations/Annotation.h"
#include <optional>

namespace idol::Presolvers {
    class OneRowBoundTightening;
}

class idol::Presolvers::OneRowBoundTightening : public AbstractPresolver {
    unsigned int m_n_total_changes = 0;
    std::optional<Annotation<bool>> m_protected_variables;
    std::optional<Annotation<bool>> m_protected_constraints;
    std::pair<unsigned int, bool> process_less_or_equal(Model& t_model, const LinExpr<Var>& t_row, double t_rhs);
public:
    OneRowBoundTightening& with_protected_variables(Annotation<bool> t_annotation) {
        m_protected_variables = std::move(t_annotation); return *this;
    }
    OneRowBoundTightening& with_protected_constraints(Annotation<bool> t_annotation) {
        m_protected_constraints = std::move(t_annotation); return *this;
    }
    Status execute(Model& t_model) override;
    void reset() override { m_n_total_changes = 0; }
    void log_after_termination() const override;
    [[nodiscard]] AbstractPresolver* clone() const override;
};

#endif //IDOL_ONEROWBOUNDTIGHTENING_H
