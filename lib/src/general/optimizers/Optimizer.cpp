//
// Created by henri on 31/01/23.
//
#include "idol/general/optimizers/Optimizer.h"
#include "idol/mixed-integer/modeling/models/IIS.h"
#include "idol/mixed-integer/modeling/models/Basis.h"
#include "idol/mixed-integer/modeling/models/Model.h"

idol::impl::Optimizer::Optimizer(const Model &t_parent) : m_parent(t_parent) {

}

void idol::impl::Optimizer::optimize() {

    m_is_terminated = false;
    update();

    m_timer.start();
    hook_before_optimize();
    hook_optimize();
    hook_after_optimize();
    m_timer.stop();

    m_is_terminated = true;

}

double idol::impl::Optimizer::get_remaining_time() const {
    return std::max(0., m_param_time_limit - m_timer.count());
}

void idol::impl::Optimizer::terminate() {
    m_is_terminated = true;
}

idol::IIS idol::impl::Optimizer::get_iis() const {
    throw Exception("IIS computation is not supported by this optimizer.");
}

idol::Basis idol::impl::Optimizer::get_basis() const {
    throw Exception("No basis is available from this optimizer.");
}

void idol::impl::Optimizer::set_basis(const Basis&) {
    throw Exception("Setting a basis is not supported by this optimizer.");
}

double idol::impl::Optimizer::get_param_best_obj_stop() const {

    if (m_param_best_obj_stop.has_value()) {
        return m_param_best_obj_stop.value();
    }

    return -Inf;
}

double idol::impl::Optimizer::get_param_best_bound_stop() const {

    if (m_param_best_bound_stop.has_value()) {
        return m_param_best_bound_stop.value();
    }

    return Inf;

}

idol::Optimizer::Optimizer(const Model &t_parent) : impl::Optimizer(t_parent) {

}

void idol::impl::Optimizer::set_managed_tolerances(double t_mip_relative_gap,
                                                   double t_mip_absolute_gap,
                                                   double t_integer,
                                                   double t_feasibility) {
    if (!m_explicit_tol_mip_relative_gap) {
        set_tol_mip_relative_gap(t_mip_relative_gap);
        m_explicit_tol_mip_relative_gap = true;
    }
    if (!m_explicit_tol_mip_absolute_gap) {
        set_tol_mip_absolute_gap(t_mip_absolute_gap);
        m_explicit_tol_mip_absolute_gap = true;
    }
    if (!m_explicit_tol_integer) {
        set_tol_integer(t_integer);
        m_explicit_tol_integer = true;
    }
    if (!m_explicit_tol_feasibility) {
        set_tol_feasibility(t_feasibility);
        m_explicit_tol_feasibility = true;
    }
}
