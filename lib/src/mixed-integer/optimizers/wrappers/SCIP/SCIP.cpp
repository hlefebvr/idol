//
// Created by henri on 15.12.26.
//
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.h"
#include "idol/general/utils/exceptions/Exception.h"

idol::SCIP::SCIP(const SCIP &t_src)
    : OptimizerFactoryWithDefaultParameters<SCIP>(t_src),
      m_continuous_relaxation(t_src.m_continuous_relaxation),
      m_lazy_cuts(t_src.m_lazy_cuts),
      m_max_n_solution_in_pool(t_src.m_max_n_solution_in_pool),
      m_int_params(t_src.m_int_params),
      m_real_params(t_src.m_real_params),
      m_bool_params(t_src.m_bool_params) {

    for (const auto& callback : t_src.m_callbacks) {
        m_callbacks.emplace_back(callback->clone());
    }

}

idol::Optimizer *idol::SCIP::create(const Model &t_model) const {

    auto* result = new Optimizers::SCIP(t_model, m_continuous_relaxation.value_or(false));

    for (const auto& callback : m_callbacks) {
        result->add_callback(callback->operator()());
    }

    if (m_lazy_cuts.value_or(false)) {
        result->set_lazy_cut(true);
    }

    if (m_max_n_solution_in_pool) {
        result->set_param("limits/maxsol", (int) *m_max_n_solution_in_pool);
    }

    for (const auto& [param, value] : m_int_params) {
        result->set_param(param, value);
    }
    for (const auto& [param, value] : m_real_params) {
        result->set_param(param, value);
    }
    for (const auto& [param, value] : m_bool_params) {
        result->set_param(param, value);
    }

    return result;
}

idol::SCIP idol::SCIP::ContinuousRelaxation() {
    return SCIP().with_continuous_relaxation_only(true);
}

idol::SCIP &idol::SCIP::with_continuous_relaxation_only(bool t_value) {
    if (m_continuous_relaxation) {
        throw Exception("Continuous relaxation mode activation has already been configured.");
    }
    m_continuous_relaxation = t_value;
    return *this;
}

idol::SCIP &idol::SCIP::with_lazy_cut(bool t_value) {
    if (m_lazy_cuts) {
        throw Exception("Lazy cuts have already been configured.");
    }
    m_lazy_cuts = t_value;
    return *this;
}

idol::SCIP &idol::SCIP::with_max_n_solution_in_pool(unsigned int t_value) {
    if (m_max_n_solution_in_pool) {
        throw Exception("Maximum number of solutions in pool has already been configured.");
    }
    m_max_n_solution_in_pool = t_value;
    return *this;
}

idol::SCIP &idol::SCIP::add_callback(const CallbackFactory &t_callback) {
    m_callbacks.emplace_back(t_callback.clone());
    return *this;
}

idol::SCIP &idol::SCIP::with_external_param(const std::string &t_param, int t_value) {
    if (!m_int_params.emplace(t_param, t_value).second) {
        throw Exception("SCIP parameter " + t_param + " has already been configured.");
    }
    return *this;
}

idol::SCIP &idol::SCIP::with_external_param(const std::string &t_param, double t_value) {
    if (!m_real_params.emplace(t_param, t_value).second) {
        throw Exception("SCIP parameter " + t_param + " has already been configured.");
    }
    return *this;
}

idol::SCIP &idol::SCIP::with_external_param(const std::string &t_param, bool t_value) {
    if (!m_bool_params.emplace(t_param, t_value).second) {
        throw Exception("SCIP parameter " + t_param + " has already been configured.");
    }
    return *this;
}

idol::SCIP *idol::SCIP::clone() const {
    return new SCIP(*this);
}
