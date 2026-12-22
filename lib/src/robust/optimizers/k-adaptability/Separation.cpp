//
// Created by henri on 22.12.26.
//

#include "idol/robust/optimizers/k-adaptability/Separation.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include <sstream>
#include "idol/mixed-integer/modeling/models/Model.h"

idol::Robust::KAdaptability::Separation::Separation(const Formulation& t_formulation,
                                                    const OptimizerFactory& t_optimizer_factory,
                                                    double t_tolerance)
    : m_formulation(t_formulation),
      m_optimizer_factory(t_optimizer_factory.clone()),
      m_tolerance(t_tolerance) {

}

unsigned int idol::Robust::KAdaptability::Separation::add_to_pool(PrimalPoint t_scenario) {
    m_pool.emplace_back(std::move(t_scenario));
    return m_pool.size() - 1;
}

std::vector<std::list<idol::AffExpr<idol::Var>>> idol::Robust::KAdaptability::Separation::policy_violations(const Point<Var>& t_point) const {
    std::vector<std::list<AffExpr<Var>>> result;
    result.reserve(m_formulation.n_policies());
    for (unsigned int k = 0 ; k < m_formulation.n_policies() ; ++k) {
        result.emplace_back(m_formulation.violations(k, t_point));
    }
    return result;
}

double idol::Robust::KAdaptability::Separation::violation(const std::vector<std::list<AffExpr<Var>>>& t_policy_violations,
                                                         const Point<Var>& t_scenario) {
    double result = Inf;
    for (const auto& violations : t_policy_violations) {
        double policy_violation = -Inf;
        for (const auto& violation : violations) {
            policy_violation = std::max(policy_violation, evaluate(violation, t_scenario));
        }
        result = std::min(result, policy_violation);
    }
    return result;
}

double idol::Robust::KAdaptability::Separation::violation(const Point<Var>& t_point, const Point<Var>& t_scenario) const {
    return violation(policy_violations(t_point), t_scenario);
}

std::optional<unsigned int> idol::Robust::KAdaptability::Separation::most_violated_in_pool(const Point<Var>& t_point, double t_tolerance) const {

    const auto violations = policy_violations(t_point);

    std::optional<unsigned int> result;
    double largest_violation = t_tolerance;
    for (unsigned int i = 0, n = m_pool.size() ; i < n ; ++i) {
        const double scenario_violation = violation(violations, m_pool[i]);
        if (scenario_violation > largest_violation) {
            largest_violation = scenario_violation;
            result = i;
        }
    }

    return result;
}

std::optional<unsigned int> idol::Robust::KAdaptability::Separation::find_violated_scenario(const Point<Var>& t_point, double t_time_limit) {

    if (auto index = most_violated_in_pool(t_point, m_tolerance)) {
        return index;
    }

    auto [scenario, violation] = worst_case_scenario(t_point, t_time_limit);
    if (violation <= m_tolerance) {
        return {};
    }

    return add_to_pool(std::move(scenario));
}

const idol::Map<idol::Var, std::pair<double, double>>& idol::Robust::KAdaptability::Separation::uncertainty_bounds() {

    if (m_uncertainty_bounds) {
        return *m_uncertainty_bounds;
    }

    const auto& uncertainty_set = m_formulation.robust_description().uncertainty_set();
    m_uncertainty_bounds.emplace();

    // Variable bounds when finite, otherwise the extreme values of the variable over the (bounded) uncertainty set.
    const auto extreme_value = [&](const Var& t_var, double t_sign) {
        auto model = uncertainty_set.copy();
        model.set_obj_expr(t_sign * t_var);
        model.use(*m_optimizer_factory);
        model.optimize();
        if (model.get_status() != Optimal) {
            throw Exception("K-adaptability requires a bounded uncertainty set.");
        }
        return t_sign * model.get_best_obj();
    };

    for (const auto& var : uncertainty_set.vars()) {
        double lb = uncertainty_set.get_var_lb(var);
        double ub = uncertainty_set.get_var_ub(var);
        if (is_neg_inf(lb)) { lb = extreme_value(var, 1.); }
        if (is_pos_inf(ub)) { ub = extreme_value(var, -1.); }
        m_uncertainty_bounds->emplace(var, std::make_pair(lb, ub));
    }

    return *m_uncertainty_bounds;
}

std::pair<idol::PrimalPoint, double> idol::Robust::KAdaptability::Separation::worst_case_scenario(const Point<Var>& t_point, double t_time_limit) {

    const auto& bounds = uncertainty_bounds();
    const auto violations = policy_violations(t_point);

    auto model = m_formulation.robust_description().uncertainty_set().copy();
    const auto tau = model.add_var(-Inf, Inf, Continuous, -1., "tau");

    for (unsigned int k = 0 ; k < m_formulation.n_policies() ; ++k) {

        LinExpr<Var> sum_of_choices;
        AffExpr<Var> chosen_violation;

        for (const auto& violation : violations[k]) {

            const auto choice = model.add_var(0., 1., Binary, 0., "choice");
            sum_of_choices += choice;
            chosen_violation.linear() += violation.constant() * choice;

            for (const auto& [u, coefficient] : violation.linear()) {
                // product = u * choice
                const auto& [lb, ub] = bounds.at(u);
                const auto product = model.add_var(std::min(lb, 0.), std::max(ub, 0.), Continuous, 0., "product");
                model.add_ctr(product >= lb * choice);
                model.add_ctr(product <= ub * choice);
                model.add_ctr(product >= u - ub * (1 - choice));
                model.add_ctr(product <= u - lb * (1 - choice));
                chosen_violation.linear() += coefficient * product;
            }

        }

        model.add_ctr(sum_of_choices == 1);
        model.add_ctr(tau <= chosen_violation);

    }

    model.use(*m_optimizer_factory);
    model.optimizer().set_param_time_limit(t_time_limit);
    model.optimize();

    const auto status = model.get_status();
    if (status != Optimal) {
        if (model.get_reason() == TimeLimit) {
            throw SeparationTimeLimit();
        }
        std::stringstream message;
        message << "The K-adaptability separation problem could not be solved to optimality, status: " << status << ".";
        throw Exception(message.str());
    }

    PrimalPoint scenario;
    for (const auto& u : m_formulation.robust_description().uncertainty_set().vars()) {
        scenario.set(u, model.get_var_primal(u));
    }

    return { std::move(scenario), -model.get_best_obj() };
}

idol::PrimalPoint idol::Robust::KAdaptability::Separation::any_scenario(double t_time_limit) const {

    auto model = m_formulation.robust_description().uncertainty_set().copy();
    model.set_obj_expr(QuadExpr<Var>());
    model.use(*m_optimizer_factory);
    model.optimizer().set_param_time_limit(t_time_limit);
    model.optimize();

    if (model.get_status() != Optimal && model.get_status() != Feasible) {
        throw Exception("No point of the uncertainty set could be found.");
    }

    PrimalPoint result;
    for (const auto& u : m_formulation.robust_description().uncertainty_set().vars()) {
        result.set(u, model.get_var_primal(u));
    }
    return result;
}
