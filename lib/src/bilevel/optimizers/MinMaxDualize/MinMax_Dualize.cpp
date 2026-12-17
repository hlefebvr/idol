//
// Created by henri on 29.11.24.
//
#include <cassert>
#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/bilevel/optimizers/MinMaxDualize/Optimizers_MinMax_Dualize.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"

idol::Bilevel::MinMax::Dualize::Dualize() = default;

idol::Bilevel::MinMax::Dualize::Dualize(const Bilevel::Description &t_description) : m_description(&t_description) {

}

idol::Optimizer *idol::Bilevel::MinMax::Dualize::create(const idol::Model &t_model) const {

    if (!m_description) {
        throw Exception("No bilevel description has been set.");
    }

    if (!m_single_level_optimizer) {
        throw Exception("No deterministic optimizer has been set.");
    }

    const bool linearize = m_linearize.value_or(m_bound_provider != nullptr);

    if (linearize && !m_bound_provider) {
        throw Exception("Linearizing the products of the leader's variables and the duals requires bounds on the duals "
                        "(with_bound_provider).");
    }

    auto* result = new Optimizers::Bilevel::MinMax::Dualize(t_model,
                                                            *m_description,
                                                            *m_single_level_optimizer,
                                                            m_bound_provider,
                                                            linearize);

    return result;
}

idol::OptimizerFactory *idol::Bilevel::MinMax::Dualize::clone() const {
    return new Dualize(*this);
}

idol::Bilevel::MinMax::Dualize &
idol::Bilevel::MinMax::Dualize::with_single_level_optimizer(const idol::OptimizerFactory &t_deterministic_optimizer) {
    if (m_single_level_optimizer) {
        throw Exception("Single-level optimizer has already been set.");
    }
    m_single_level_optimizer.reset(t_deterministic_optimizer.clone());
    return *this;
}

idol::Bilevel::MinMax::Dualize::Dualize(const idol::Bilevel::MinMax::Dualize &t_src)
        : OptimizerFactoryWithDefaultParameters<Dualize>(t_src),
          m_description(t_src.m_description),
          m_single_level_optimizer(t_src.m_single_level_optimizer ? t_src.m_single_level_optimizer->clone() : nullptr),
          m_bound_provider(t_src.m_bound_provider ? t_src.m_bound_provider->clone() : nullptr),
          m_linearize(t_src.m_linearize) {

}

idol::Model
idol::Bilevel::MinMax::Dualize::make_model(const idol::Model &t_model, const idol::Bilevel::Description &t_description) {

    assert((t_model.get_obj_expr().affine().linear() + t_description.lower_level_obj().affine().linear()).is_zero(1e-3));

    auto& env = t_model.env();

    Reformulators::KKT reformulator(t_model, t_description);

    Model result(env);
    reformulator.add_coupling_variables(result);
    reformulator.add_coupling_constraints(result);
    reformulator.add_dual(result, false);
    result.set_obj_expr(-reformulator.get_dual_obj_expr()
                        + t_model.get_obj_expr().affine().constant()
                        + t_description.lower_level_obj().affine().constant());

    return std::move(result);
}

void idol::Bilevel::MinMax::Dualize::set_bilevel_description(const idol::Bilevel::Description &t_bilevel_description) {
    m_description = &t_bilevel_description;
}

idol::Model
idol::Bilevel::MinMax::Dualize::make_model(const idol::Model &t_model, const idol::Bilevel::Description &t_description,
                                           idol::Reformulators::KKT::BoundProvider &t_bound_provider,
                                           bool t_linearize) {

    auto& env = t_model.env();

    Reformulators::KKT reformulator(t_model, t_description);

    Model result(env);
    reformulator.add_coupling_variables(result);
    reformulator.add_coupling_constraints(result);
    reformulator.add_dual(result, false);
    result.set_obj_expr(-reformulator.get_dual_obj_expr()
                        + t_model.get_obj_expr().affine().constant()
                        + t_description.lower_level_obj().affine().constant());
    reformulator.add_bounds_on_dual_variables(result, t_bound_provider);

    if (!t_linearize) {
        return std::move(result);
    }

    const auto& obj = result.get_obj_expr();
    AffExpr linearized_objective = obj.affine();

    for (const auto& [pair, coefficient] : obj) {

        if (t_model.has(pair.first) && t_model.has(pair.second)) {
            continue;
        }

        std::optional<Var> original_var, dual_var;

        if (t_model.has(pair.first) && result.get_var_type(pair.first) == Binary) {
            original_var = pair.first;
            dual_var = pair.second;
        }

        if (t_model.has(pair.second) && result.get_var_type(pair.second) == Binary) {
            original_var = pair.second;
            dual_var = pair.first;
        }

        if (!original_var || !dual_var) {
            throw Exception("Cannot linearize products involving non-binary variables.");
        }

        const auto auxiliary_var = result.add_var(-Inf, Inf, Continuous, 0., "__prod_" + original_var->name() + "_" + dual_var->name());

        double lb = result.get_var_lb(*dual_var);
        double ub = result.get_var_ub(*dual_var);

        linearized_objective += coefficient * auxiliary_var;

        result.add_ctr(auxiliary_var <= *original_var * ub);
        result.add_ctr(auxiliary_var >= *original_var * lb);
        result.add_ctr(auxiliary_var <= *dual_var - lb * (1 - *original_var));
        result.add_ctr(auxiliary_var >= *dual_var - ub * (1 - *original_var));

    }

    result.set_obj_expr(std::move(linearized_objective));

    return std::move(result);
}

idol::Bilevel::MinMax::Dualize &idol::Bilevel::MinMax::Dualize::with_linearization(bool t_value) {

    if (m_linearize) {
        throw Exception("Linearization has already been configured.");
    }

    m_linearize = t_value;

    return *this;
}

idol::Bilevel::MinMax::Dualize &
idol::Bilevel::MinMax::Dualize::with_bound_provider(const idol::Reformulators::KKT::BoundProvider &t_bound_provider) {

    if (m_bound_provider) {
        throw Exception("Bound provider has already been set.");
    }

    m_bound_provider.reset(t_bound_provider.clone());

    return *this;
}
