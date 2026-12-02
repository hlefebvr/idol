//
// Created by Henri on 02/04/2026.
//
#include "idol/mixed-integer/optimizers/presolve/Presolve.h"
#include "idol/mixed-integer/optimizers/presolve/AbstractPresolver.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/objects/Env.h"

namespace {
bool has_trivial_infeasibility(const idol::Model& t_model) {
    const double tolerance = t_model.env().get_tol_feasibility();
    for (const auto& var : t_model.vars())
        if (t_model.get_var_lb(var) > t_model.get_var_ub(var) + tolerance) return true;
    for (const auto& ctr : t_model.ctrs())
        if (t_model.get_ctr_row(ctr).empty()
            && !idol::is(0., t_model.get_ctr_type(ctr), t_model.get_ctr_rhs(ctr), tolerance)) return true;
    return false;
}
}

idol::Presolvers::Status idol::Presolve::execute(Model& t_model,
                                                 bool t_logs,
                                                 const std::function<bool()>& t_is_interrupted) {

    bool at_least_one_presolver_had_an_effect;
    bool model_was_modified = false;
    unsigned int n_pass = 0;
    std::vector<bool> has_run(m_presolvers.size(), false);
    m_history.clear();
    m_reached_pass_limit = false;

    if (has_trivial_infeasibility(t_model)) return Presolvers::Status::Infeasible;

    for (const auto& presolver : m_presolvers) {
        presolver->reset();
        presolver->set_interruption_check(t_is_interrupted);
    }

    do {
        at_least_one_presolver_had_an_effect = false;

        for (unsigned int i = 0; i < m_presolvers.size(); ++i) {
            if (t_is_interrupted && t_is_interrupted()) {
                return Presolvers::Status::Interrupted;
            }
            auto& presolver = m_presolvers[i];
            if (has_run[i] && !presolver->is_repeatable()) {
                continue;
            }
            has_run[i] = true;
            const auto status = presolver->execute(t_model);
            if (auto transformation = presolver->take_transformation()) {
                m_history.emplace_back(std::move(transformation));
            }
            if (status == Presolvers::Status::Infeasible || status == Presolvers::Status::Interrupted) {
                return status;
            }
            if (has_trivial_infeasibility(t_model)) return Presolvers::Status::Infeasible;
            if (status == Presolvers::Status::Modified) {
                at_least_one_presolver_had_an_effect = true;
                model_was_modified = true;
            }
        }

        ++n_pass;

    } while (at_least_one_presolver_had_an_effect && n_pass < m_n_max_passes);

    m_reached_pass_limit = at_least_one_presolver_had_an_effect && n_pass == m_n_max_passes;

    if (t_logs) {
        std::cout << "Presolve: " << n_pass << " passes";
        if (m_reached_pass_limit) std::cout << " (pass limit reached)";
        std::cout << '\n';
        for (const auto& presolver : m_presolvers) {
            std::cout << "\t";
            presolver->log_after_termination();
            std::cout << "\n";
        }
    }

    return model_was_modified ? Presolvers::Status::Modified : Presolvers::Status::Unchanged;

}

void idol::Presolve::recover_primal(PrimalPoint& t_point) const {
    for (auto iterator = m_history.rbegin(); iterator != m_history.rend(); ++iterator) {
        (*iterator)->recover_primal(t_point);
    }
}

void idol::Presolve::forward_primal(PrimalPoint& t_point) const {
    for (const auto& transformation : m_history) {
        transformation->forward_primal(t_point);
    }
}

void idol::Presolve::forward_cut(TempCtr& t_cut) const {
    for (const auto& transformation : m_history) {
        transformation->forward_cut(t_cut);
    }
}

bool idol::Presolve::eliminates(const Var& t_var) const {
    for (const auto& transformation : m_history)
        if (transformation->eliminates(t_var)) return true;
    return false;
}

double idol::Presolve::recover_reduced_cost(const Var& t_var, double t_value) const {
    for (auto iterator = m_history.rbegin(); iterator != m_history.rend(); ++iterator)
        t_value = (*iterator)->recover_reduced_cost(t_var, t_value);
    return t_value;
}

double idol::Presolve::recover_primal_ray(const Var& t_var, double t_value) const {
    for (auto iterator = m_history.rbegin(); iterator != m_history.rend(); ++iterator)
        t_value = (*iterator)->recover_primal_ray(t_var, t_value);
    return t_value;
}

double idol::Presolve::recover_dual(const Ctr& t_ctr, double t_value) const {
    for (auto iterator = m_history.rbegin(); iterator != m_history.rend(); ++iterator)
        t_value = (*iterator)->recover_dual(t_ctr, t_value);
    return t_value;
}

double idol::Presolve::recover_farkas(const Ctr& t_ctr, double t_value) const {
    for (auto iterator = m_history.rbegin(); iterator != m_history.rend(); ++iterator)
        t_value = (*iterator)->recover_farkas(t_ctr, t_value);
    return t_value;
}

void idol::Presolve::add(const Presolvers::AbstractPresolver& t_presolver) {
    for (const auto& presolver : m_presolvers) {
        const auto* raw_presolver = presolver.get();
        if (typeid(*raw_presolver) == typeid(t_presolver)) {
            throw Exception("A presolver of this concrete type has already been added.");
        }
    }
    m_presolvers.emplace_back(t_presolver.clone());
}
