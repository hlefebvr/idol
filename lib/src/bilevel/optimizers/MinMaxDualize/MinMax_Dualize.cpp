//
// Created by henri on 29.11.24.
//
#include <cassert>
#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/bilevel/optimizers/MinMaxDualize/Optimizers_MinMax_Dualize.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"

namespace {

idol::QuadExpr<idol::Var> leader_only_offset(const idol::Model& t_model,
                                              const idol::Bilevel::Description& t_description) {
    auto offset = t_model.get_obj_expr() + t_description.lower_level_obj();
    for (const auto& [var, coefficient] : offset.affine().linear()) {
        if (coefficient != 0. && t_description.is_lower(var)) {
            throw idol::Exception("MinMax::Dualize requires opposing follower objectives up to leader-only terms.");
        }
    }
    for (const auto& [pair, coefficient] : offset) {
        if (coefficient != 0. && (t_description.is_lower(pair.first) || t_description.is_lower(pair.second))) {
            throw idol::Exception("MinMax::Dualize requires opposing follower objectives up to leader-only terms.");
        }
    }
    return offset;
}

}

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

    const bool linearize = m_linearize.value_or(m_bound_provider != nullptr &&
                                                m_uncertainty_reformulation == UncertaintyReformulation::None);

    if (linearize && !m_bound_provider) {
        throw Exception("Linearizing the products of the leader's variables and the duals requires bounds on the duals "
                        "(with_bound_provider).");
    }
    if (m_uncertainty_reformulation == UncertaintyReformulation::Bilevel_BEERS && !m_uncertainty_optimizer) {
        throw Exception("D-BEERS requires an uncertainty bilevel optimizer.");
    }

    auto* result = new Optimizers::Bilevel::MinMax::Dualize(t_model,
                                                            *m_description,
                                                            *m_single_level_optimizer,
                                                            m_bound_provider,
                                                            linearize,
                                                            m_binary_leader_conversion,
                                                            m_uncertainty_reformulation,
                                                            m_uncertainty_optimizer.get());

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
          m_uncertainty_optimizer(t_src.m_uncertainty_optimizer ? t_src.m_uncertainty_optimizer->clone() : nullptr),
          m_bound_provider(t_src.m_bound_provider ? t_src.m_bound_provider->clone() : nullptr),
          m_linearize(t_src.m_linearize),
          m_binary_leader_conversion(t_src.m_binary_leader_conversion),
          m_uncertainty_reformulation(t_src.m_uncertainty_reformulation) {

}

idol::Bilevel::MinMax::Dualize& idol::Bilevel::MinMax::Dualize::with_binary_leader_conversion(const std::vector<Var>& t_variables) {
    m_binary_leader_conversion = t_variables;
    return *this;
}

idol::Model
idol::Bilevel::MinMax::Dualize::make_model(const idol::Model &t_model, const idol::Bilevel::Description &t_description) {

    auto& env = t_model.env();

    Reformulators::KKT reformulator(t_model, t_description);

    Model result(env);
    reformulator.add_coupling_variables(result);
    reformulator.add_coupling_constraints(result);
    reformulator.add_dual(result, false);
    result.set_obj_expr(leader_only_offset(t_model, t_description) - reformulator.get_dual_obj_expr());

    return std::move(result);
}

void idol::Bilevel::MinMax::Dualize::set_bilevel_description(const idol::Bilevel::Description &t_bilevel_description) {
    m_description = &t_bilevel_description;
}

idol::Bilevel::MinMax::Dualize& idol::Bilevel::MinMax::Dualize::with_uncertainty_reformulation(
        UncertaintyReformulation t_value) {
    m_uncertainty_reformulation = t_value;
    return *this;
}

idol::Bilevel::MinMax::Dualize& idol::Bilevel::MinMax::Dualize::with_uncertainty_optimizer(
        const OptimizerFactory& t_optimizer) {
    if (m_uncertainty_optimizer) { throw Exception("An uncertainty optimizer was already set."); }
    m_uncertainty_optimizer.reset(t_optimizer.clone());
    return *this;
}

std::pair<idol::Model, idol::Bilevel::Description>
idol::Bilevel::MinMax::Dualize::make_uncertainty_bilevel_model(
        const Model& t_model, const Bilevel::Description& t_description) {
    auto recourse_dual = make_model(t_model, t_description);
    return make_uncertainty_bilevel_model(t_model, t_description, recourse_dual);
}

std::pair<idol::Model, idol::Bilevel::Description>
idol::Bilevel::MinMax::Dualize::make_uncertainty_bilevel_model(
        const Model& t_model, const Bilevel::Description& t_description, const Model& recourse_dual) {
    const auto uncertainty_var = [&](const Var& t_var) {
        return t_model.has(t_var) && t_description.is_upper(t_var);
    };
    const auto uncertainty_ctr = [&](const Ctr& t_ctr) {
        return t_model.has(t_ctr) && t_description.is_upper(t_ctr);
    };
    Reformulators::KKT uncertainty_dual(recourse_dual, recourse_dual.get_obj_expr(),
                                         uncertainty_var, uncertainty_ctr,
                                         [](const QCtr&) { return false; });
    Model result(t_model.env());
    uncertainty_dual.add_coupling_variables(result);
    uncertainty_dual.add_coupling_constraints(result);
    uncertainty_dual.add_dual_variables(result);
    uncertainty_dual.add_dual_constraints(result);
    result.set_obj_expr(uncertainty_dual.get_dual_obj_expr());

    Bilevel::Description description(t_model.env());
    for (const auto& var : result.vars()) {
        if (!recourse_dual.has(var)) { description.make_lower_level(var); }
    }
    for (const auto& ctr : result.ctrs()) {
        if (!recourse_dual.has(ctr)) { description.make_lower_level(ctr); }
    }
    description.set_lower_level_obj(-uncertainty_dual.get_dual_obj_expr());
    return { std::move(result), std::move(description) };
}

idol::Model idol::Bilevel::MinMax::Dualize::make_model(
        const Model& t_model, const Bilevel::Description& t_description,
        UncertaintyReformulation t_reformulation,
        Reformulators::KKT::BoundProvider* t_bound_provider) {
    if (t_reformulation == UncertaintyReformulation::None) {
        return make_model(t_model, t_description);
    }
    if (t_reformulation == UncertaintyReformulation::Bilevel_BEERS) {
        throw Exception("Use make_uncertainty_bilevel_model for D-BEERS.");
    }
    if (t_reformulation == UncertaintyReformulation::KKT_BigM && !t_bound_provider) {
        throw Exception("D-KKT-BigM requires bounds on uncertainty duals and slacks.");
    }
    for (const auto& var : t_model.vars()) {
        if (t_description.is_upper(var) && t_model.get_var_type(var) != Continuous) {
            throw Exception("The uncertainty-optimality reformulation requires continuous uncertainty.");
        }
    }
    if (t_model.qctrs().size() > 0) {
        throw Exception("The uncertainty-optimality reformulation requires linear constraints.");
    }
    // The recourse LP dual is min_{u,lambda} -Q_dual(u,lambda). For each lambda,
    // minimize its objective over the uncertainty polytope. KKT or strong duality
    // certifies that inner LP; its dual objective removes every u*lambda product.
    auto recourse_dual = make_model(t_model, t_description);
    const auto uncertainty_var = [&](const Var& t_var) {
        return t_model.has(t_var) && t_description.is_upper(t_var);
    };
    const auto uncertainty_ctr = [&](const Ctr& t_ctr) {
        return t_model.has(t_ctr) && t_description.is_upper(t_ctr);
    };
    Reformulators::KKT uncertainty_kkt(recourse_dual, recourse_dual.get_obj_expr(),
                                        uncertainty_var, uncertainty_ctr,
                                        [](const QCtr&) { return false; });
    Model result(t_model.env());
    uncertainty_kkt.add_coupling_variables(result);
    uncertainty_kkt.add_coupling_constraints(result);
    if (t_reformulation == UncertaintyReformulation::StrongDuality_NLP) {
        uncertainty_kkt.add_strong_duality_reformulation(result);
    } else if (t_reformulation == UncertaintyReformulation::KKT_BigM) {
        uncertainty_kkt.add_kkt_reformulation(result, *t_bound_provider);
    } else {
        uncertainty_kkt.add_kkt_reformulation(result,
            t_reformulation == UncertaintyReformulation::KKT_SOS1);
    }
    result.set_obj_expr(uncertainty_kkt.get_dual_obj_expr());
    return result;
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
    result.set_obj_expr(leader_only_offset(t_model, t_description) - reformulator.get_dual_obj_expr());
    reformulator.add_bounds_on_dual_variables(result, t_bound_provider);

    if (!t_linearize) {
        return std::move(result);
    }

    const auto& obj = result.get_obj_expr();
    AffExpr linearized_objective = obj.affine();

    for (const auto& [pair, coefficient] : obj) {

        if (t_model.has(pair.first) && t_model.has(pair.second)) {
            throw Exception("MinMax::Dualize MILP requires a leader objective affine in uncertainty.");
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
        if (is_neg_inf(lb) || is_pos_inf(ub)) {
            throw Exception("Linearizing the product of " + original_var->name() + " and " + dual_var->name() +
                            " requires finite bounds on " + dual_var->name() + ".");
        }

        linearized_objective += coefficient * auxiliary_var;

        // The product appears only in the minimized objective: a positive coefficient needs only the lower
        // McCormick inequalities, a negative one only the upper ones.
        if (coefficient < 0) {
            result.add_ctr(auxiliary_var <= *original_var * ub);
            result.add_ctr(auxiliary_var <= *dual_var - lb * (1 - *original_var));
        } else {
            result.add_ctr(auxiliary_var >= *original_var * lb);
            result.add_ctr(auxiliary_var >= *dual_var - ub * (1 - *original_var));
        }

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
