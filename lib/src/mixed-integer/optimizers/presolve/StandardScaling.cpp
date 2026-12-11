//
// Created by Henri on 11/06/2026.
//
#include "idol/mixed-integer/optimizers/presolve/StandardScaling.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/objects/Env.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"

namespace {

double bounded_power_of_two_inverse(double t_norm) {
    constexpr int max_exponent = 15;
    if (idol::is_zero(t_norm, idol::Tolerance::Sparsity)) return 1.;
    int exponent = 0;
    std::frexp(t_norm, &exponent);
    exponent = std::clamp(exponent - 1, -max_exponent, max_exponent);
    return std::ldexp(1., -exponent);
}

bool finite_scaled_value(double t_value, double t_factor) {
    const double result = t_value * t_factor;
    return std::isfinite(result) && std::abs(result) < idol::Inf;
}

class ScalingTransformation final : public idol::Presolvers::Transformation {
    std::unordered_map<idol::Var, double> m_columns;
    std::unordered_map<idol::Ctr, double> m_row_divisors;
public:
    ScalingTransformation(std::unordered_map<idol::Var, double> t_columns,
                          std::unordered_map<idol::Ctr, double> t_row_divisors)
        : m_columns(std::move(t_columns)), m_row_divisors(std::move(t_row_divisors)) {}

    void recover_primal(idol::PrimalPoint& t_point) const override {
        for (const auto& [var, factor] : m_columns)
            if (t_point.has_index(var)) t_point.set(var, factor * t_point.get(var));
    }

    void forward_primal(idol::PrimalPoint& t_point) const override {
        for (const auto& [var, factor] : m_columns)
            if (t_point.has_index(var)) t_point.set(var, t_point.get(var) / factor);
    }

    void forward_cut(idol::TempCtr& t_cut) const override {
        auto row = t_cut.lhs();
        for (const auto& [var, factor] : m_columns)
            if (row.has_index(var)) row.set(var, factor * row.get(var));
        t_cut.set_lhs(std::move(row));
    }

    double recover_reduced_cost(const idol::Var& t_var, double t_value) const override {
        const auto iterator = m_columns.find(t_var);
        return iterator == m_columns.end() ? t_value : t_value / iterator->second;
    }

    double recover_primal_ray(const idol::Var& t_var, double t_value) const override {
        const auto iterator = m_columns.find(t_var);
        return iterator == m_columns.end() ? t_value : iterator->second * t_value;
    }

    double recover_dual(const idol::Ctr& t_ctr, double t_value) const override {
        const auto iterator = m_row_divisors.find(t_ctr);
        return iterator == m_row_divisors.end() ? t_value : t_value / iterator->second;
    }

    double recover_farkas(const idol::Ctr& t_ctr, double t_value) const override {
        return recover_dual(t_ctr, t_value);
    }
};

}

double idol::Presolvers::StandardScaling::Info::get_column_scale(const Var& t_var) const {
    const auto iterator = m_column_scales.find(t_var);
    return iterator == m_column_scales.end() ? 1. : iterator->second;
}

double idol::Presolvers::StandardScaling::Info::get_row_scale(const Ctr& t_ctr) const {
    const auto iterator = m_row_scales.find(t_ctr);
    return iterator == m_row_scales.end() ? 1. : iterator->second;
}

idol::Presolvers::Status idol::Presolvers::StandardScaling::execute(Model& t_model) {
    if (m_scale_columns && (t_model.get_obj_expr().has_quadratic() ||
                            t_model.qctrs().size() != 0 || t_model.sosctrs().size() != 0))
        throw Exception("Column scaling does not support quadratic or SOS structures.");

    auto info = t_model.has_presolve_info<StandardScaling>()
                    ? std::make_shared<Info>(t_model.presolve_info<StandardScaling>())
                    : std::make_shared<Info>();
    std::unordered_map<Var, double> columns;
    std::unordered_map<Ctr, double> row_divisors;

    if (m_scale_columns) {
        for (const auto& var : t_model.vars()) {
            if (is_interrupted()) return Status::Interrupted;
            if (t_model.get_var_type(var) != Continuous ||
                (m_protected_variables && var.get(*m_protected_variables))) continue;
            bool touches_protected_row = false;
            double norm = std::abs(t_model.get_var_obj(var));
            for (const auto& [ctr, coefficient] : t_model.get_var_column(var)) {
                if (m_protected_constraints && ctr.get(*m_protected_constraints) &&
                    !is_zero(coefficient, Tolerance::Sparsity)) {
                    touches_protected_row = true;
                    break;
                }
                norm = std::max(norm, std::abs(coefficient));
            }
            if (touches_protected_row) continue;
            const double factor = bounded_power_of_two_inverse(norm);
            if (factor == 1.) continue;
            const double objective = t_model.get_var_obj(var);
            bool safe = finite_scaled_value(objective, factor)
                        && (is_zero(objective, Tolerance::Sparsity)
                            || !is_zero(objective * factor, Tolerance::Sparsity));
            for (const auto& [ctr, coefficient] : t_model.get_var_column(var)) {
                const double scaled = coefficient * factor;
                safe = safe && finite_scaled_value(coefficient, factor)
                            && (is_zero(coefficient, Tolerance::Sparsity)
                                || !is_zero(scaled, Tolerance::Sparsity));
            }
            if (!is_neg_inf(t_model.get_var_lb(var)))
                safe = safe && finite_scaled_value(t_model.get_var_lb(var), 1. / factor);
            if (!is_pos_inf(t_model.get_var_ub(var)))
                safe = safe && finite_scaled_value(t_model.get_var_ub(var), 1. / factor);
            if (!safe) continue;
            auto column = t_model.get_var_column(var);
            column *= factor;
            t_model.set_var_column(var, std::move(column));
            t_model.set_var_obj(var, factor * t_model.get_var_obj(var));
            if (!is_neg_inf(t_model.get_var_lb(var)))
                t_model.set_var_lb(var, t_model.get_var_lb(var) / factor);
            if (!is_pos_inf(t_model.get_var_ub(var)))
                t_model.set_var_ub(var, t_model.get_var_ub(var) / factor);
            columns.emplace(var, factor);
            info->m_column_scales[var] = info->get_column_scale(var) * factor;
            ++m_n_rescaled;
        }
    }

    if (m_scale_rows) {
        for (const auto& ctr : t_model.ctrs()) {
            if (is_interrupted()) return Status::Interrupted;
            if (m_protected_constraints && ctr.get(*m_protected_constraints)) continue;
            const auto& row = t_model.get_ctr_row(ctr);
            double norm = std::abs(t_model.get_ctr_rhs(ctr));
            for (const auto& [var, coefficient] : row)
                norm = std::max(norm, std::abs(coefficient));
            const double multiplier = bounded_power_of_two_inverse(norm);
            if (multiplier == 1.) continue;
            bool safe = finite_scaled_value(t_model.get_ctr_rhs(ctr), multiplier);
            for (const auto& [var, coefficient] : row) {
                const double scaled = coefficient * multiplier;
                safe = safe && finite_scaled_value(coefficient, multiplier)
                            && (is_zero(coefficient, Tolerance::Sparsity)
                                || !is_zero(scaled, Tolerance::Sparsity));
            }
            if (!safe) continue;
            const double divisor = 1. / multiplier;
            t_model.set_ctr_row(ctr, row * multiplier);
            t_model.set_ctr_rhs(ctr, t_model.get_ctr_rhs(ctr) * multiplier);
            row_divisors.emplace(ctr, divisor);
            info->m_row_scales[ctr] = info->get_row_scale(ctr) * divisor;
            ++m_n_rescaled;
        }
    }

    t_model.set_presolve_info<StandardScaling>(info_access(), std::move(info));
    if (columns.empty() && row_divisors.empty()) return Status::Unchanged;
    m_transformation = std::make_unique<ScalingTransformation>(std::move(columns), std::move(row_divisors));
    return Status::Modified;
}

void idol::Presolvers::StandardScaling::log_after_termination() const {
    AbstractPresolver::log_after_termination();

    std::cout << "Standard scaling: " << m_n_rescaled;
}
