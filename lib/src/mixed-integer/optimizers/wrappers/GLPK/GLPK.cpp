//
// Created by henri on 27/03/23.
//
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/Optimizers_GLPK.h"
#include "idol/general/utils/exceptions/Exception.h"

idol::Optimizer *idol::GLPK::create(const Model &t_model) const {
    auto result = std::make_unique<Optimizers::GLPK>(t_model, m_continuous_relaxation.value_or(false));
    for (const auto& callback : m_callbacks) {
        result->add_callback(callback->operator()());
    }
    return result.release();
}

idol::GLPK::GLPK(const GLPK& t_src)
    : OptimizerFactoryWithDefaultParameters<GLPK>(t_src),
      m_continuous_relaxation(t_src.m_continuous_relaxation) {
    for (const auto& callback : t_src.m_callbacks) {
        m_callbacks.emplace_back(callback->clone());
    }
}

idol::GLPK& idol::GLPK::add_callback(const CallbackFactory& t_callback) {
    m_callbacks.emplace_back(t_callback.clone());
    return *this;
}

idol::GLPK idol::GLPK::ContinuousRelaxation() {
    return GLPK(true);
}

idol::GLPK *idol::GLPK::clone() const {
    return new GLPK(*this);
}

idol::GLPK& idol::GLPK::with_continuous_relaxation_only(bool t_value) {

    if (m_continuous_relaxation) {
        throw Exception("Continuous relaxation only has already been configured.");
    }

    m_continuous_relaxation = t_value;

    return *this;
}

idol::Model idol::GLPK::read_from_file(idol::Env &t_env, const std::string &t_filename) {
    return Optimizers::GLPK::read_from_file(t_env, t_filename);
}
