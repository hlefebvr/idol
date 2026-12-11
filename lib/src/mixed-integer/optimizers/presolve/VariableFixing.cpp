//
// Created by Henri on 02/04/2026.
//
#include "idol/mixed-integer/optimizers/presolve/VariableFixing.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/objects/Env.h"

namespace {

class VariableFixingTransformation final : public idol::Presolvers::Transformation {
    std::unordered_map<idol::Var, double> m_values;
    double m_tolerance;
public:
    VariableFixingTransformation(std::unordered_map<idol::Var, double> t_values, double t_tolerance)
        : m_values(std::move(t_values)), m_tolerance(t_tolerance) {}

    void recover_primal(idol::PrimalPoint& t_point) const override {
        for (const auto& [var, value] : m_values) t_point.set(var, value);
    }

    void forward_primal(idol::PrimalPoint& t_point) const override {
        for (const auto& [var, value] : m_values) {
            if (!idol::equals(t_point.get(var), value, m_tolerance))
                throw idol::Exception("Submitted point disagrees with a variable fixed by presolve.");
            t_point.remove(var);
        }
    }

    void forward_cut(idol::TempCtr& t_cut) const override {
        auto row = t_cut.lhs();
        for (const auto& [var, value] : m_values) {
            if (!row.has_index(var)) continue;
            t_cut.rhs() -= row.get(var) * value;
            row.remove(var);
        }
        t_cut.set_lhs(std::move(row));
    }

    bool eliminates(const idol::Var& t_var) const override { return m_values.contains(t_var); }

    double recover_reduced_cost(const idol::Var& t_var, double t_value) const override {
        if (m_values.contains(t_var))
            throw idol::Exception("Reduced costs of variables eliminated by presolve are not available.");
        return t_value;
    }

    double recover_primal_ray(const idol::Var& t_var, double t_value) const override {
        return m_values.contains(t_var) ? 0. : t_value;
    }

    double recover_dual(const idol::Ctr&, double t_value) const override { return t_value; }
    double recover_farkas(const idol::Ctr&, double t_value) const override { return t_value; }
};

}

idol::Presolvers::Status idol::Presolvers::VariableFixing::execute(Model& t_model) {

    const auto& env = t_model.env();
    const double tol_feasibility = env.get_tol_feasibility();

    if (t_model.get_obj_expr().has_quadratic() || t_model.qctrs().size() != 0 || t_model.sosctrs().size() != 0)
        throw Exception("Variable fixing does not support quadratic or SOS structures.");

    std::list<Var> to_be_fixed;
    for (const auto& var : t_model.vars()) {
        if (is_interrupted()) return Status::Interrupted;
        if (m_protected_variables && var.get(*m_protected_variables)) continue;
        const double lb = t_model.get_var_lb(var);
        const double ub = t_model.get_var_ub(var);
        if (equals(lb, ub, tol_feasibility)) {
            to_be_fixed.push_back(var);
        }
    }

    std::unordered_map<Var, double> fixed_values;
    for (const auto& var : to_be_fixed) {

        if (is_interrupted()) return Status::Interrupted;

        const auto& column = t_model.get_var_column(var);
        const double value = t_model.get_var_ub(var);

        t_model.set_obj_const(t_model.get_obj_expr().affine().constant() + t_model.get_var_obj(var) * value);

        for (const auto& [ctr, coefficient] : column) {
            const double rhs = t_model.get_ctr_rhs(ctr);
            t_model.set_ctr_rhs(ctr, rhs - coefficient * value);
        }

        t_model.remove(var);
        fixed_values.emplace(var, value);

        ++m_n_total_changes;

    }

    m_transformation = std::make_unique<VariableFixingTransformation>(std::move(fixed_values), tol_feasibility);
    for (const auto& ctr : t_model.ctrs()) {
        if (!t_model.get_ctr_row(ctr).empty()) continue;
        if (!is(0., t_model.get_ctr_type(ctr), t_model.get_ctr_rhs(ctr), tol_feasibility))
            return Status::Infeasible;
    }
    if (to_be_fixed.empty()) {
        m_transformation.reset();
        return Status::Unchanged;
    }
    return Status::Modified;
}

void idol::Presolvers::VariableFixing::log_after_termination() const {
    AbstractPresolver::log_after_termination();
    std::cout << "Variable fixing: " << m_n_total_changes;
}

idol::Presolvers::AbstractPresolver* idol::Presolvers::VariableFixing::clone() const {
    return new VariableFixing(*this);
}
