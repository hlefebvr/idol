//
// Created by henri on 01.02.24.
//

#include "idol/bilevel/optimizers/wrappers/MibS/Optimizers_MibS.h"
#include "idol/bilevel/optimizers/wrappers/MibS/impl_MibSFromAPI.h"
#include "idol/bilevel/optimizers/wrappers/MibS/impl_MibSFromFile.h"

#ifdef IDOL_USE_MIBS
#include <OsiSolverInterface.hpp>
#include <utility>
#endif

idol::Optimizers::Bilevel::MibS::MibS(const idol::Model &t_parent,
                                      const idol::Bilevel::Description& t_description,
                                      bool t_use_file,
                                      std::string  t_native_feasibility_checker,
                                      OptimizerFactory* t_feasibility_checker)
                                      : Optimizer(t_parent),
                                        m_description(t_description),
                                        m_use_file(t_use_file),
                                        m_native_feasibility_checker(std::move(t_native_feasibility_checker)),
                                        m_feasibility_checker(t_feasibility_checker) {

}

idol::SolutionStatus idol::Optimizers::Bilevel::MibS::get_status() const {
    throw_if_no_mibs();
    return m_mibs->get_status();
}

idol::SolutionReason idol::Optimizers::Bilevel::MibS::get_reason() const {
    throw_if_no_mibs();
    return m_mibs->get_reason();
}

double idol::Optimizers::Bilevel::MibS::get_best_obj() const {
    throw_if_no_mibs();
    const auto status = get_status();
    if (status == Unbounded) { return -Inf; }
    if (status != Optimal && status != Feasible) { return Inf; }
    return parent().get_obj_expr().affine().constant() + m_mibs->get_best_obj();
}

double idol::Optimizers::Bilevel::MibS::get_best_bound() const {
    throw_if_no_mibs();
    const auto status = get_status();
    if (status == Infeasible) { return Inf; }
    if (status == Unbounded) { return -Inf; }
    return parent().get_obj_expr().affine().constant() + m_mibs->get_best_bound();
}

double idol::Optimizers::Bilevel::MibS::get_var_primal(const idol::Var &t_var) const {
    throw_if_no_mibs();
    const auto status = get_status();
    if (status != Optimal && status != Feasible) {
        throw Exception("Primal solution not available.");
    }
    return m_mibs->get_var_primal(t_var);
}

double idol::Optimizers::Bilevel::MibS::get_var_ray(const idol::Var &t_var) const {
    throw Exception("Not available.");
}

double idol::Optimizers::Bilevel::MibS::get_ctr_dual(const idol::Ctr &t_ctr) const {
    throw Exception("Not available.");
}

double idol::Optimizers::Bilevel::MibS::get_ctr_farkas(const idol::Ctr &t_ctr) const {
    throw Exception("Not available.");
}

double idol::Optimizers::Bilevel::MibS::get_relative_gap() const {
    return relative_gap(get_best_bound(), get_best_obj());
}

double idol::Optimizers::Bilevel::MibS::get_absolute_gap() const {
    return absolute_gap(get_best_bound(), get_best_obj());
}

unsigned int idol::Optimizers::Bilevel::MibS::get_n_solutions() const {
    throw_if_no_mibs();
    const auto status = m_mibs->get_status();
    return status == Optimal || status == Feasible;
}

unsigned int idol::Optimizers::Bilevel::MibS::get_solution_index() const {
    return 1;
}

void idol::Optimizers::Bilevel::MibS::build() {
    if (parent().qctrs().size() > 0 || parent().sosctrs().size() > 0) {
        throw Exception("MibS supports only linear constraints.");
    }
}

void idol::Optimizers::Bilevel::MibS::add(const idol::Var &t_var) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::add(const idol::Ctr &t_ctr) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::remove(const idol::Var &t_var) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::remove(const idol::Ctr &t_ctr) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update() {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::write(const std::string &t_name) {
    throw Exception("Not implemented.");
}

void idol::Optimizers::Bilevel::MibS::hook_optimize() {
#ifdef IDOL_USE_MIBS

    if (m_mibs) {
        return;
    }

    // MibS is not written for an empty follower. Without follower variables, it solves a copy of the model with a
    // dummy follower variable, fixed to zero, in no constraint and with no cost: its response is unique, so the bilevel
    // problem is the leader's problem. The copy shares the variables of the model, whose values it reports.
    const Model* model = &parent();
    m_model_with_follower.reset();
    bool has_follower = false;
    for (const auto& var : parent().vars()) {
        if (m_description.is_lower(var)) {
            has_follower = true;
            break;
        }
    }
    if (!has_follower) {
        m_model_with_follower.emplace(parent().copy());
        const auto dummy = m_model_with_follower->add_var(0., 0., Continuous, 0., "__dummy_follower");
        dummy.set(m_description.lower_level(), 0);
        model = &*m_model_with_follower;
    }

    if (m_use_file) {
        if (!m_callbacks.empty()) {
            throw Exception("Callbacks are not supported when using file interface.");
        }
        if (m_feasibility_checker) {
            throw Exception("Non-native feasibility checker is not supported when using file interface.");
        }
        m_mibs = std::make_unique<impl::MibSFromFile>(*model,
                                                     m_description,
                                                     m_native_feasibility_checker,
                                                     get_param_logs());
    } else {
        m_mibs = std::make_unique<impl::MibSFromAPI>(*model,
                                                     m_description,
                                                     m_callbacks,
                                                     m_native_feasibility_checker,
                                                     m_feasibility_checker.get(),
                                                     get_param_logs());
    }
    
    m_mibs->solve(get_remaining_time());
#else
    throw Exception("idol was not linked with MibS.");
#endif
}

void idol::Optimizers::Bilevel::MibS::set_solution_index(unsigned int t_index) {
    if (t_index == 1 && get_n_solutions() == 1) {
        return;
    }
    throw Exception("Solution index out of bounds.");
}

void idol::Optimizers::Bilevel::MibS::update_obj() {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_rhs() {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_obj_constant() {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_mat_coeff(const idol::Ctr &t_ctr, const idol::Var &t_var) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_ctr_type(const idol::Ctr &t_ctr) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_ctr_rhs(const idol::Ctr &t_ctr) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_var_type(const idol::Var &t_var) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_var_lb(const idol::Var &t_var) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_var_ub(const idol::Var &t_var) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::update_var_obj(const idol::Var &t_var) {
    m_mibs.reset();
}

void idol::Optimizers::Bilevel::MibS::throw_if_no_mibs() const {
    if (m_mibs) {
        return;
    }
    throw Exception("It seems like the model has been modified since your last solve.\n"
                    "Please, call Model::optimize first. ");
}

double idol::Optimizers::Bilevel::MibS::get_var_reduced_cost(const idol::Var &t_var) const {
    throw Exception("Not implemented get_var_reduced_cost");
}

void idol::Optimizers::Bilevel::MibS::add_callback(idol::Callback *t_callback) {
    m_callbacks.emplace_back(std::unique_ptr<Callback>(t_callback));
}

bool idol::Optimizers::Bilevel::MibS::is_available() {
#ifdef IDOL_USE_MIBS
    return true;
#else
    return false;
#endif
}

std::string idol::Optimizers::Bilevel::MibS::get_version() {
#ifdef IDOL_USE_MIBS
    return "unknown";
#else
    throw Exception("idol was not linked with idol.");
#endif
}

void idol::Optimizers::Bilevel::MibS::add(const idol::QCtr &t_ctr) {
    throw Exception("MibS does not support quadratic constraints.");
}

void idol::Optimizers::Bilevel::MibS::remove(const idol::QCtr &t_ctr) {
    throw Exception("MibS does not support quadratic constraints.");
}
