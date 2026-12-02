//
// Created by Henri on 11/06/2026.
//

#ifndef IDOL_STANDARDSCALING_H
#define IDOL_STANDARDSCALING_H

#include "AbstractPresolver.h"
#include "idol/mixed-integer/modeling/annotations/Annotation.h"
#include "idol/mixed-integer/modeling/constraints/Ctr.h"
#include <optional>
#include <unordered_map>

namespace idol::Presolvers {
    class StandardScaling;
}

/**
 * Implements power-of-two row and continuous-column equilibration.
 *
 * Row scaling is enabled by default and column scaling is disabled by default. The convention is
 * `x = D z`, `scaled_A = R A D`, `scaled_b = R b`, and `scaled_c = D c`. `Info::get_row_scale`
 * returns the row divisor `s`, so `R_ii = 1 / s`; `Info::get_column_scale` returns `D_jj`.
 * Missing entries have factor one. Integer and binary variables are never column-scaled.
 */
class idol::Presolvers::StandardScaling : public AbstractPresolver {
public:
    class Info {
        friend class StandardScaling;
        std::unordered_map<Var, double> m_column_scales;
        std::unordered_map<Ctr, double> m_row_scales;
    public:
        [[nodiscard]] double get_column_scale(const Var& t_var) const;
        [[nodiscard]] double get_row_scale(const Ctr& t_ctr) const;
    };
private:
    unsigned int m_n_rescaled = 0;
    bool m_scale_rows = true;
    bool m_scale_columns = false;
    std::optional<Annotation<bool>> m_protected_variables;
    std::optional<Annotation<bool>> m_protected_constraints;
    std::unique_ptr<Transformation> m_transformation;
public:
    StandardScaling() = default;
    StandardScaling(const StandardScaling& t_src)
        : m_scale_rows(t_src.m_scale_rows),
          m_scale_columns(t_src.m_scale_columns),
          m_protected_variables(t_src.m_protected_variables),
          m_protected_constraints(t_src.m_protected_constraints) {}

    StandardScaling& with_row_scaling(bool t_value) { m_scale_rows = t_value; return *this; }
    StandardScaling& with_column_scaling(bool t_value) { m_scale_columns = t_value; return *this; }
    StandardScaling& with_protected_variables(Annotation<bool> t_annotation) {
        m_protected_variables = std::move(t_annotation); return *this;
    }
    StandardScaling& with_protected_constraints(Annotation<bool> t_annotation) {
        m_protected_constraints = std::move(t_annotation); return *this;
    }

    Status execute(Model& t_model) override;
    void reset() override { m_n_rescaled = 0; m_transformation.reset(); }
    [[nodiscard]] std::unique_ptr<Transformation> take_transformation() override { return std::move(m_transformation); }
    [[nodiscard]] bool is_repeatable() const override { return false; }

    void log_after_termination() const override;

    [[nodiscard]] AbstractPresolver* clone() const override { return new StandardScaling(*this); }
};

#endif //IDOL_STANDARDSCALING_H
