//
// Created by henri on 29.11.24.
//
#include "idol/bilevel/optimizers/MinMaxDualize/Optimizers_MinMax_Dualize.h"
#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"

idol::Optimizers::Bilevel::MinMax::Dualize::Dualize(const Model& t_parent,
                                                       const idol::Bilevel::Description &t_description,
                                                       const OptimizerFactory &t_deterministic_optimizer,
                                                       const std::unique_ptr<Reformulators::KKT::BoundProvider>& t_bound_provider,
                                                       bool t_linearize,
                                                       const std::vector<Var>& t_binary_leader_conversion,
                                                       idol::Bilevel::MinMax::Dualize::UncertaintyReformulation t_uncertainty_reformulation,
                                                       const OptimizerFactory* t_uncertainty_optimizer)
        : Algorithm(t_parent),
          m_description(t_description),
          m_deterministic_optimizer(t_deterministic_optimizer.clone()),
          m_uncertainty_optimizer(t_uncertainty_optimizer ? t_uncertainty_optimizer->clone() : nullptr),
          m_bound_provider(t_bound_provider ? t_bound_provider->clone() : nullptr),
          m_linearize(t_linearize),
          m_binary_leader_conversion(t_binary_leader_conversion),
          m_uncertainty_reformulation(t_uncertainty_reformulation) {

}

std::string idol::Optimizers::Bilevel::MinMax::Dualize::name() const {
    return "min-max-dualize";
}

double idol::Optimizers::Bilevel::MinMax::Dualize::get_var_primal(const idol::Var &t_var) const {
    throw_if_no_deterministic_model();
    if (m_recovery_model && m_recovery_model->has(t_var)) {
        return m_recovery_model->get_var_primal(t_var);
    }
    if (m_lower_level_model && m_lower_level_model->has(t_var)) {
        return m_lower_level_model->get_var_primal(t_var);
    }
    return m_deterministic_model->get_var_primal(t_var);
}

double idol::Optimizers::Bilevel::MinMax::Dualize::get_var_reduced_cost(const idol::Var &t_var) const {
    throw_if_no_deterministic_model();
    if (m_lower_level_model && m_lower_level_model->has(t_var)) {
        return m_lower_level_model->get_var_reduced_cost(t_var);
    }
    return m_deterministic_model->get_var_reduced_cost(t_var);
}

double idol::Optimizers::Bilevel::MinMax::Dualize::get_var_ray(const idol::Var &t_var) const {
    throw_if_no_deterministic_model();
    if (m_lower_level_model && m_lower_level_model->has(t_var)) {
        return m_lower_level_model->get_var_ray(t_var);
    }
    return m_deterministic_model->get_var_ray(t_var);
}

double idol::Optimizers::Bilevel::MinMax::Dualize::get_ctr_dual(const idol::Ctr &t_ctr) const {
    throw_if_no_deterministic_model();
    if (m_lower_level_model && m_lower_level_model->has(t_ctr)) {
        return m_lower_level_model->get_ctr_dual(t_ctr);
    }
    return m_deterministic_model->get_ctr_dual(t_ctr);
}

double idol::Optimizers::Bilevel::MinMax::Dualize::get_ctr_farkas(const idol::Ctr &t_ctr) const {
    throw_if_no_deterministic_model();
    if (m_lower_level_model && m_lower_level_model->has(t_ctr)) {
        return m_lower_level_model->get_ctr_farkas(t_ctr);
    }
    return m_deterministic_model->get_ctr_farkas(t_ctr);
}

unsigned int idol::Optimizers::Bilevel::MinMax::Dualize::get_n_solutions() const {
    throw_if_no_deterministic_model();
    return 1;
}

unsigned int idol::Optimizers::Bilevel::MinMax::Dualize::get_solution_index() const {
    throw_if_no_deterministic_model();
    return m_deterministic_model->get_solution_index();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::add(const idol::Var &t_var) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::add(const idol::Ctr &t_ctr) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::add(const idol::QCtr &t_ctr) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::remove(const idol::Var &t_var) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::remove(const idol::Ctr &t_ctr) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::remove(const idol::QCtr &t_ctr) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update() {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::write(const std::string &t_name) {
    create_deterministic_model_if_not_exists();
    m_deterministic_model->write(t_name);
}

void idol::Optimizers::Bilevel::MinMax::Dualize::hook_optimize() {

    create_deterministic_model_if_not_exists();
    m_recovery_model.reset();
    m_lower_level_model.reset();

    // The deterministic model is an equivalent reformulation; the recovery and lower-level solves only share
    // the tolerances.
    inherit_reformulation_parameters(*this, m_deterministic_model->optimizer());
    with_nested_resource_limits(*this, m_deterministic_model->optimizer(),
                                [&] { m_deterministic_model->optimize(); });

    if (m_uncertainty_reformulation == idol::Bilevel::MinMax::Dualize::UncertaintyReformulation::Bilevel_BEERS &&
        (get_status() == Optimal || get_status() == Feasible)) {
        const auto& recourse_dual = *m_recourse_dual_model;
        m_recovery_model = std::make_unique<Model>(parent().env());
        for (const auto& var : parent().vars()) {
            if (!m_description.is_upper(var)) { continue; }
            m_recovery_model->add(var, TempVar(parent().get_var_lb(var), parent().get_var_ub(var),
                                               Continuous, 0., LinExpr<Ctr>()));
        }
        for (const auto& ctr : parent().ctrs()) {
            if (!m_description.is_upper(ctr)) { continue; }
            for (const auto& [var, coefficient] : parent().get_ctr_row(ctr)) {
                if (!m_description.is_upper(var)) {
                    throw Exception("D-BEERS requires uncertainty constraints independent of recourse decisions.");
                }
            }
            m_recovery_model->add(ctr, TempCtr(LinExpr(parent().get_ctr_row(ctr)),
                                                    parent().get_ctr_type(ctr), parent().get_ctr_rhs(ctr)));
        }
        AffExpr<Var> objective = recourse_dual.get_obj_expr().affine().constant();
        const auto value = [&](const Var& t_var) {
            if (!m_deterministic_model->has(t_var)) {
                throw Exception("D-BEERS recovery variable absent from transformed model: " + t_var.name());
            }
            return m_deterministic_model->get_var_primal(t_var);
        };
        for (const auto& [var, coefficient] : recourse_dual.get_obj_expr().affine().linear()) {
            if (m_recovery_model->has(var)) { objective += coefficient * var; }
            else { objective += coefficient * value(var); }
        }
        for (const auto& [pair, coefficient] : recourse_dual.get_obj_expr()) {
            const bool first_uncertain = m_recovery_model->has(pair.first);
            const bool second_uncertain = m_recovery_model->has(pair.second);
            if (first_uncertain && second_uncertain) {
                throw Exception("D-BEERS recovery requires an objective affine in uncertainty.");
            }
            if (first_uncertain) { objective += coefficient * value(pair.second) * pair.first; }
            else if (second_uncertain) { objective += coefficient * value(pair.first) * pair.second; }
            else { objective += coefficient * value(pair.first) * value(pair.second); }
        }
        m_recovery_model->set_obj_expr(objective);
        m_recovery_model->use(*m_deterministic_optimizer);
        inherit_tolerances(*this, m_recovery_model->optimizer());
        with_nested_resource_limits(*this, m_recovery_model->optimizer(), [&] { m_recovery_model->optimize(); });
        if (m_recovery_model->get_status() != Optimal) {
            throw Exception("D-BEERS could not recover a certified worst-case uncertainty point.");
        }
    }

    if (m_skip_solving_lower_level) {
        return;
    }

    if (get_status() == Optimal || get_status() == Feasible) {
        solve_lower_level();
    }

}

void idol::Optimizers::Bilevel::MinMax::Dualize::set_solution_index(unsigned int t_index) {
    throw_if_no_deterministic_model();
    m_deterministic_model->set_solution_index(t_index);
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_obj() {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_rhs() {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_obj_constant() {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_mat_coeff(const idol::Ctr &t_ctr, const idol::Var &t_var) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_ctr_type(const idol::Ctr &t_ctr) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_ctr_rhs(const idol::Ctr &t_ctr) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_var_type(const idol::Var &t_var) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_var_lb(const idol::Var &t_var) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_var_ub(const idol::Var &t_var) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::update_var_obj(const idol::Var &t_var) {
    invalidate();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::invalidate() {
    m_recovery_model.reset();
    m_lower_level_model.reset();
    m_deterministic_model.reset();
    m_recourse_dual_model.reset();
    m_uncertainty_description.reset();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::throw_if_no_deterministic_model() const {
    if (!m_deterministic_model) {
        throw Exception("Not available.");
    }
}

idol::SolutionStatus idol::Optimizers::Bilevel::MinMax::Dualize::get_status() const {
    if (!m_deterministic_model) {
        return Algorithm::get_status();
    }
    return m_deterministic_model->get_status();
}

idol::SolutionReason idol::Optimizers::Bilevel::MinMax::Dualize::get_reason() const {
    if (!m_deterministic_model) {
        return Algorithm::get_reason();
    }
    return m_deterministic_model->get_reason();
}

double idol::Optimizers::Bilevel::MinMax::Dualize::get_best_obj() const {
    if (!m_deterministic_model) {
        return Algorithm::get_best_obj();
    }
    return m_deterministic_model->get_best_obj();
}

double idol::Optimizers::Bilevel::MinMax::Dualize::get_best_bound() const {
    if (!m_deterministic_model) {
        return Algorithm::get_best_bound();
    }
    return m_deterministic_model->get_best_bound();
}

void idol::Optimizers::Bilevel::MinMax::Dualize::solve_lower_level() {

    const auto& parent = this->parent();
    auto& env = parent.env();
    m_lower_level_model = std::make_unique<Model>(env);

    for (const auto& var : parent.vars()) {

        if (m_description.is_upper(var)) {
            continue;
        }

        const double lb = parent.get_var_lb(var);
        const double ub = parent.get_var_ub(var);
        const auto type = parent.get_var_type(var);
        m_lower_level_model->add(var, TempVar(lb, ub, type, 0., LinExpr<Ctr>()));

    }

    for (const auto& ctr : parent.ctrs()) {

        LinExpr<Var> lhs;
        double rhs = parent.get_ctr_rhs(ctr);

        for (const auto& [var, coeff] : parent.get_ctr_row(ctr)) {
            if (m_description.is_upper(var)) {
                rhs -= coeff * get_var_primal(var);
                continue;
            }
            lhs += coeff * var;
        }

        m_lower_level_model->add(ctr, TempCtr(std::move(lhs), parent.get_ctr_type(ctr), rhs));

    }

    m_lower_level_model->set_obj_expr(m_description.lower_level_obj());

    if (parent.qctrs().size() > 0) {
        throw Exception("Quadratic constraints are not supported.");
    }

    m_lower_level_model->use(*m_deterministic_optimizer);
    auto& optimizer = m_lower_level_model->optimizer();
    inherit_tolerances(*this, optimizer);
    with_nested_resource_limits(*this, optimizer, [&] { m_lower_level_model->optimize(); });

    if (m_lower_level_model->get_status() != Optimal) {
        set_status(Unknown);
        set_reason(m_lower_level_model->get_reason());
        return;
    }

}

void idol::Optimizers::Bilevel::MinMax::Dualize::create_deterministic_model_if_not_exists() {

    if (!m_deterministic_model) {
        if (m_uncertainty_reformulation == idol::Bilevel::MinMax::Dualize::UncertaintyReformulation::Bilevel_BEERS) {
            m_recourse_dual_model = std::make_unique<Model>(
                idol::Bilevel::MinMax::Dualize::make_model(parent(), m_description));
            auto [model, description] = idol::Bilevel::MinMax::Dualize::make_uncertainty_bilevel_model(
                parent(), m_description, *m_recourse_dual_model);
            m_deterministic_model = std::make_unique<Model>(std::move(model));
            m_uncertainty_description = std::make_unique<idol::Bilevel::Description>(std::move(description));
            auto optimizer = std::unique_ptr<OptimizerFactory>(m_uncertainty_optimizer->clone());
            optimizer->as<idol::Bilevel::OptimizerInterface>().set_bilevel_description(*m_uncertainty_description);
            m_deterministic_model->use(*optimizer);
            return;
        }
        if (m_uncertainty_reformulation != idol::Bilevel::MinMax::Dualize::UncertaintyReformulation::None) {
            m_deterministic_model = std::make_unique<Model>(
                idol::Bilevel::MinMax::Dualize::make_model(parent(), m_description,
                                                           m_uncertainty_reformulation, m_bound_provider.get()));
        } else if (m_bound_provider) {
            if (!m_binary_leader_conversion.empty()) {
                auto binary_model = parent().copy();
                for (const auto& var : m_binary_leader_conversion) {
                    if (!binary_model.has(var) || !m_description.is_upper(var) ||
                        binary_model.get_var_type(var) != Continuous ||
                        binary_model.get_var_lb(var) < 0. || binary_model.get_var_ub(var) > 1.) {
                        throw Exception("Binary leader conversion requires continuous upper-level variables bounded in [0,1].");
                    }
                    binary_model.set_var_type(var, Binary);
                }
                m_deterministic_model = std::make_unique<Model>(
                    idol::Bilevel::MinMax::Dualize::make_model(binary_model, m_description, *m_bound_provider, m_linearize));
            } else {
                m_deterministic_model = std::make_unique<Model>(
                    idol::Bilevel::MinMax::Dualize::make_model(parent(), m_description, *m_bound_provider, m_linearize));
            }
        } else {
            m_deterministic_model = std::make_unique<Model>(idol::Bilevel::MinMax::Dualize::make_model(parent(), m_description));
        }
        m_deterministic_model->use(*m_deterministic_optimizer);
    }

}
