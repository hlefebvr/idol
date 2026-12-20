//
// Created by henri on 29.11.24.
//
#include "idol/bilevel/optimizers/StrongDuality/Optimizers_StrongDuality.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/general/optimizers/NestedOptimizer.h"


idol::Optimizers::Bilevel::StrongDuality::StrongDuality(const Model& t_parent,
                                                       const idol::Bilevel::Description &t_description,
                                                       const OptimizerFactory &t_deterministic_optimizer,
                                                       bool t_single_leader_multi_follower,
                                                       const Reformulators::KKT::BoundProvider* t_linearization_bounds)
        : Algorithm(t_parent),
          m_description(t_description),
          m_single_leader_multi_follower(t_single_leader_multi_follower),
          m_deterministic_optimizer(t_deterministic_optimizer.clone()),
          m_linearization_bounds(t_linearization_bounds ? t_linearization_bounds->clone() : nullptr) {

}

std::string idol::Optimizers::Bilevel::StrongDuality::name() const {
    return "strong-duality";
}

double idol::Optimizers::Bilevel::StrongDuality::get_var_primal(const idol::Var &t_var) const {
    throw_if_no_deterministic_model();
    return m_deterministic_model->get_var_primal(t_var);
}

double idol::Optimizers::Bilevel::StrongDuality::get_var_reduced_cost(const idol::Var &t_var) const {
    throw_if_no_deterministic_model();
    return m_deterministic_model->get_var_reduced_cost(t_var);
}

double idol::Optimizers::Bilevel::StrongDuality::get_var_ray(const idol::Var &t_var) const {
    throw_if_no_deterministic_model();
    return m_deterministic_model->get_var_ray(t_var);
}

double idol::Optimizers::Bilevel::StrongDuality::get_ctr_dual(const idol::Ctr &t_ctr) const {
    throw_if_no_deterministic_model();
    return m_deterministic_model->get_ctr_dual(t_ctr);
}

double idol::Optimizers::Bilevel::StrongDuality::get_ctr_farkas(const idol::Ctr &t_ctr) const {
    throw_if_no_deterministic_model();
    return m_deterministic_model->get_ctr_farkas(t_ctr);
}

unsigned int idol::Optimizers::Bilevel::StrongDuality::get_n_solutions() const {
    throw_if_no_deterministic_model();
    return m_deterministic_model->get_n_solutions();
}

unsigned int idol::Optimizers::Bilevel::StrongDuality::get_solution_index() const {
    throw_if_no_deterministic_model();
    return m_deterministic_model->get_solution_index();
}

void idol::Optimizers::Bilevel::StrongDuality::add(const idol::Var &t_var) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::add(const idol::Ctr &t_ctr) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::add(const idol::QCtr &t_ctr) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::remove(const idol::Var &t_var) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::remove(const idol::Ctr &t_ctr) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::remove(const idol::QCtr &t_ctr) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update() {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::write(const std::string &t_name) {
    throw_if_no_deterministic_model();
    m_deterministic_model->write(t_name);
}

void idol::Optimizers::Bilevel::StrongDuality::hook_optimize() {

    if (!m_deterministic_model) {
        if (m_linearization_bounds && m_single_leader_multi_follower) {
            throw Exception("Strong-duality MILP does not support multiple followers.");
        }
        m_deterministic_model = std::make_unique<Model>(
                m_linearization_bounds
                ? idol::Bilevel::StrongDuality::make_model(parent(), m_description, *m_linearization_bounds)
                : idol::Bilevel::StrongDuality::make_model(parent(), m_description, m_single_leader_multi_follower));
        m_deterministic_model->use(*m_deterministic_optimizer);
    }

    auto& optimizer = m_deterministic_model->optimizer();
    inherit_reformulation_parameters(*this, optimizer);
    with_nested_resource_limits(*this, optimizer, [&] { m_deterministic_model->optimize(); });

}

void idol::Optimizers::Bilevel::StrongDuality::set_solution_index(unsigned int t_index) {
    throw_if_no_deterministic_model();
    m_deterministic_model->set_solution_index(t_index);
}

void idol::Optimizers::Bilevel::StrongDuality::update_obj() {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_rhs() {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_obj_constant() {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_mat_coeff(const idol::Ctr &t_ctr, const idol::Var &t_var) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_ctr_type(const idol::Ctr &t_ctr) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_ctr_rhs(const idol::Ctr &t_ctr) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_var_type(const idol::Var &t_var) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_var_lb(const idol::Var &t_var) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_var_ub(const idol::Var &t_var) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::update_var_obj(const idol::Var &t_var) {
    m_deterministic_model.reset();
}

void idol::Optimizers::Bilevel::StrongDuality::throw_if_no_deterministic_model() const {
    if (!m_deterministic_model) {
        throw Exception("Not available.");
    }
}

idol::SolutionStatus idol::Optimizers::Bilevel::StrongDuality::get_status() const {
    if (!m_deterministic_model) {
        return Algorithm::get_status();
    }
    return m_deterministic_model->get_status();
}

idol::SolutionReason idol::Optimizers::Bilevel::StrongDuality::get_reason() const {
    if (!m_deterministic_model) {
        return Algorithm::get_reason();
    }
    return m_deterministic_model->get_reason();
}

double idol::Optimizers::Bilevel::StrongDuality::get_best_obj() const {
    if (!m_deterministic_model) {
        return Algorithm::get_best_obj();
    }
    return m_deterministic_model->get_best_obj();
}

double idol::Optimizers::Bilevel::StrongDuality::get_best_bound() const {
    if (!m_deterministic_model) {
        return Algorithm::get_best_bound();
    }
    return m_deterministic_model->get_best_bound();
}
