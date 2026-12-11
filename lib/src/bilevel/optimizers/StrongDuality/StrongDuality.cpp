//
// Created by henri on 29.11.24.
//
#include <cassert>
#include <map>
#include <set>

#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/bilevel/optimizers/StrongDuality/Optimizers_StrongDuality.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/mixed-integer/modeling/constraints/TempCtr.h"
#include "idol/mixed-integer/modeling/constraints/TempQCtr.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"

namespace {

idol::Model make_single_leader_multi_follower_model(
        const idol::Model& t_model,
        const idol::Bilevel::Description& t_description) {
    const auto& annotation = t_description.lower_level();
    std::set<unsigned int> follower_ids;

    for (const auto& var : t_model.vars()) {
        const auto follower_id = var.get(annotation);
        if (follower_id != idol::MasterId) {
            follower_ids.insert(follower_id);
        }
    }
    for (const auto& ctr : t_model.ctrs()) {
        const auto follower_id = ctr.get(annotation);
        if (follower_id != idol::MasterId) {
            follower_ids.insert(follower_id);
        }
    }
    for (const auto& qctr : t_model.qctrs()) {
        const auto follower_id = qctr.get(annotation);
        if (follower_id != idol::MasterId) {
            follower_ids.insert(follower_id);
        }
    }

    if (follower_ids.empty()) {
        throw idol::Exception("Single-leader multi-follower strong duality requires at least one follower.");
    }

    for (const auto& sosctr : t_model.sosctrs()) {
        (void) sosctr;
        throw idol::Exception("Single-leader multi-follower strong duality does not support SOS constraints.");
    }

    const auto validate_follower_variable = [&](unsigned int t_follower_id, const idol::Var& t_var) {
        const auto variable_follower_id = t_var.get(annotation);
        if (variable_follower_id != idol::MasterId && variable_follower_id != t_follower_id) {
            throw idol::Exception("Single-leader multi-follower strong duality does not support lower-level constraints coupling followers.");
        }
    };

    for (const auto& ctr : t_model.ctrs()) {
        const auto follower_id = ctr.get(annotation);
        if (follower_id == idol::MasterId) {
            continue;
        }
        for (const auto& [var, coefficient] : t_model.get_ctr_row(ctr)) {
            validate_follower_variable(follower_id, var);
        }
    }
    for (const auto& qctr : t_model.qctrs()) {
        const auto follower_id = qctr.get(annotation);
        if (follower_id == idol::MasterId) {
            continue;
        }

        const auto& expr = t_model.get_qctr_expr(qctr);
        for (const auto& [var, coefficient] : expr.affine().linear()) {
            validate_follower_variable(follower_id, var);
        }
        for (const auto& [pair, coefficient] : expr) {
            validate_follower_variable(follower_id, pair.first);
            validate_follower_variable(follower_id, pair.second);

            if (pair.first.get(annotation) == idol::MasterId &&
                pair.second.get(annotation) == idol::MasterId) {
                throw idol::Exception("Single-leader multi-follower strong duality does not support quadratic terms in lower-level constraints that are independent of the follower.");
            }
        }
    }

    std::map<unsigned int, idol::QuadExpr<idol::Var>> follower_objectives;
    for (const auto follower_id : follower_ids) {
        follower_objectives.emplace(follower_id, idol::QuadExpr<idol::Var>());
    }
    const auto leader_only_follower_id = *follower_ids.begin();
    auto& leader_only_objective = follower_objectives.at(leader_only_follower_id);
    const auto& aggregate_objective = t_description.lower_level_obj();
    // Leader-only terms are constant for every follower; allocate them once.
    leader_only_objective.affine().constant() += aggregate_objective.affine().constant();

    for (const auto& [var, coefficient] : aggregate_objective.affine().linear()) {
        if (!t_model.has(var)) {
            throw idol::Exception("The lower-level objective references a variable outside the bilevel model.");
        }
        const auto follower_id = var.get(annotation);
        follower_objectives.at(follower_id == idol::MasterId ? leader_only_follower_id : follower_id)
                .affine().linear() += coefficient * var;
    }
    for (const auto& [pair, coefficient] : aggregate_objective) {
        if (!t_model.has(pair.first) || !t_model.has(pair.second)) {
            throw idol::Exception("The lower-level objective references a variable outside the bilevel model.");
        }

        const auto first_follower_id = pair.first.get(annotation);
        const auto second_follower_id = pair.second.get(annotation);
        if (first_follower_id != idol::MasterId &&
            second_follower_id != idol::MasterId &&
            first_follower_id != second_follower_id) {
            throw idol::Exception("The lower-level objective is not separable across followers.");
        }

        const auto follower_id = first_follower_id != idol::MasterId
                                 ? first_follower_id
                                 : (second_follower_id != idol::MasterId
                                    ? second_follower_id
                                    : leader_only_follower_id);
        follower_objectives.at(follower_id) += coefficient * pair.first * pair.second;
    }

    idol::Model result(t_model.env());

    // Per-follower KKT reformulators copy their own primal blocks; copy shared
    // leader variables once here instead of duplicating other followers' variables.
    for (const auto& var : t_model.vars()) {
        if (!t_description.is_upper(var)) {
            continue;
        }
        result.add(var, idol::TempVar(t_model.get_var_lb(var),
                                      t_model.get_var_ub(var),
                                      t_model.get_var_type(var),
                                      0.,
                                      idol::LinExpr<idol::Ctr>()));
    }

    for (const auto& [follower_id, objective] : follower_objectives) {
        const auto is_follower_var = [&annotation, follower_id](const idol::Var& t_var) {
            return t_var.get(annotation) == follower_id;
        };
        const auto is_follower_ctr = [&annotation, follower_id](const idol::Ctr& t_ctr) {
            return t_ctr.get(annotation) == follower_id;
        };
        const auto is_follower_qctr = [&annotation, follower_id](const idol::QCtr& t_qctr) {
            return t_qctr.get(annotation) == follower_id;
        };

        idol::Reformulators::KKT reformulator(t_model,
                                               objective,
                                               is_follower_var,
                                               is_follower_ctr,
                                               is_follower_qctr);
        reformulator.add_strong_duality_reformulation(result);
    }

    for (const auto& ctr : t_model.ctrs()) {
        if (!t_description.is_upper(ctr)) {
            continue;
        }
        result.add(ctr,
                   idol::TempCtr(idol::LinExpr<idol::Var>(t_model.get_ctr_row(ctr)),
                                 t_model.get_ctr_type(ctr),
                                 t_model.get_ctr_rhs(ctr)));
    }
    for (const auto& qctr : t_model.qctrs()) {
        if (!t_description.is_upper(qctr)) {
            continue;
        }
        result.add(qctr,
                   idol::TempQCtr(idol::QuadExpr<idol::Var>(t_model.get_qctr_expr(qctr)),
                                  t_model.get_qctr_type(qctr)));
    }

    result.set_obj_expr(t_model.get_obj_expr());
    return result;
}

}

idol::Bilevel::StrongDuality::StrongDuality() {

}

idol::Bilevel::StrongDuality::StrongDuality(const Bilevel::Description &t_description) : m_description(&t_description) {

}

idol::Optimizer *idol::Bilevel::StrongDuality::create(const idol::Model &t_model) const {

    if (!m_description) {
        throw Exception("No bilevel description has been set.");
    }

    if (!m_single_level_optimizer) {
        throw Exception("No deterministic optimizer has been set.");
    }

    auto* result = new Optimizers::Bilevel::StrongDuality(t_model,
                                                          *m_description,
                                                          *m_single_level_optimizer,
                                                          m_single_leader_multi_follower);

    return result;
}

idol::OptimizerFactory *idol::Bilevel::StrongDuality::clone() const {
    return new StrongDuality(*this);
}

idol::Bilevel::StrongDuality &
idol::Bilevel::StrongDuality::with_single_level_optimizer(const idol::OptimizerFactory &t_deterministic_optimizer) {
    if (m_single_level_optimizer) {
        throw Exception("StrongDuality optimizer has already been set.");
    }
    m_single_level_optimizer.reset(t_deterministic_optimizer.clone());
    return *this;
}

idol::Bilevel::StrongDuality &
idol::Bilevel::StrongDuality::with_single_leader_multi_follower(bool t_value) {
    m_single_leader_multi_follower = t_value;
    return *this;
}

idol::Bilevel::StrongDuality::StrongDuality(const idol::Bilevel::StrongDuality &t_src)
        : OptimizerFactoryWithDefaultParameters<StrongDuality>(t_src),
          m_description(t_src.m_description),
          m_single_level_optimizer(t_src.m_single_level_optimizer ? t_src.m_single_level_optimizer->clone() : nullptr),
          m_single_leader_multi_follower(t_src.m_single_leader_multi_follower) {

}

idol::Model
idol::Bilevel::StrongDuality::make_model(const idol::Model &t_model,
                                         const idol::Bilevel::Description &t_description,
                                         bool t_single_leader_multi_follower) {

    if (t_single_leader_multi_follower) {
        return make_single_leader_multi_follower_model(t_model, t_description);
    }

    auto& env = t_model.env();

    Reformulators::KKT reformulator(t_model, t_description);

    Model result(env);
    reformulator.add_coupling_variables(result);
    reformulator.add_strong_duality_reformulation(result);
    reformulator.add_coupling_constraints(result);
    result.set_obj_expr(t_model.get_obj_expr());

    return result;
}

void idol::Bilevel::StrongDuality::set_bilevel_description(const idol::Bilevel::Description &t_bilevel_description) {
    m_description = &t_bilevel_description;
}
