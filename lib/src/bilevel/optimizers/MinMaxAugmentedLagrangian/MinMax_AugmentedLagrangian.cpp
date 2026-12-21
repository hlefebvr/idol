//
// Created by henri on 14.12.26.
//
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/Optimizers_MinMax_AugmentedLagrangian.h"
#include "idol/general/utils/exceptions/Exception.h"

idol::Bilevel::MinMax::AugmentedLagrangian::AugmentedLagrangian(const Bilevel::Description& t_description)
    : m_description(&t_description) {

}

idol::Bilevel::MinMax::AugmentedLagrangian::AugmentedLagrangian(const AugmentedLagrangian& t_src)
    : OptimizerFactoryWithDefaultParameters<AugmentedLagrangian>(t_src),
      m_description(t_src.m_description),
      m_master_optimizer(t_src.m_master_optimizer ? t_src.m_master_optimizer->clone() : nullptr),
      m_sub_problem_optimizer(t_src.m_sub_problem_optimizer ? t_src.m_sub_problem_optimizer->clone() : nullptr),
      m_verification_optimizer(t_src.m_verification_optimizer ? t_src.m_verification_optimizer->clone() : nullptr),
      m_initial_penalty(t_src.m_initial_penalty),
      m_exact_penalty(t_src.m_exact_penalty),
      m_follower_feasibility_check(t_src.m_follower_feasibility_check),
      m_penalty_verification(t_src.m_penalty_verification),
      m_configuration_reuse(t_src.m_configuration_reuse),
      m_direct_continuous_recourse(t_src.m_direct_continuous_recourse) {

}

idol::Optimizer* idol::Bilevel::MinMax::AugmentedLagrangian::create(const Model& t_model) const {

    if (!m_description) {
        throw Exception("No bilevel description has been set.");
    }

    if (!m_master_optimizer) {
        throw Exception("No master optimizer has been set; call with_master_optimizer().");
    }

    if (!m_sub_problem_optimizer) {
        throw Exception("No sub-problem optimizer has been set; call with_sub_problem_optimizer().");
    }

    return new Optimizers::Bilevel::MinMax::AugmentedLagrangian(t_model,
                                                                *m_description,
                                                                *m_master_optimizer,
                                                                *m_sub_problem_optimizer,
                                                                m_verification_optimizer.get(),
                                                                m_initial_penalty,
                                                                m_exact_penalty,
                                                                m_follower_feasibility_check.value_or(true),
                                                                m_penalty_verification.value_or(true),
                                                                m_configuration_reuse.value_or(false),
                                                                m_direct_continuous_recourse);
}

idol::OptimizerFactory* idol::Bilevel::MinMax::AugmentedLagrangian::clone() const {
    return new AugmentedLagrangian(*this);
}

void idol::Bilevel::MinMax::AugmentedLagrangian::set_bilevel_description(const Bilevel::Description& t_bilevel_description) {
    m_description = &t_bilevel_description;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_master_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_master_optimizer) {
        throw Exception("A master optimizer has already been set.");
    }
    m_master_optimizer.reset(t_optimizer.clone());
    return *this;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_sub_problem_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_sub_problem_optimizer) {
        throw Exception("A sub-problem optimizer has already been set.");
    }
    m_sub_problem_optimizer.reset(t_optimizer.clone());
    return *this;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_verification_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_verification_optimizer) {
        throw Exception("A verification optimizer has already been set.");
    }
    m_verification_optimizer.reset(t_optimizer.clone());
    return *this;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_initial_penalty(double t_value) {
    if (m_initial_penalty || m_exact_penalty) {
        throw Exception("A penalty has already been set.");
    }
    if (!(t_value > 0.)) {
        throw Exception("The initial penalty must be positive.");
    }
    m_initial_penalty = t_value;
    return *this;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_exact_penalty(double t_value) {
    if (m_initial_penalty || m_exact_penalty) {
        throw Exception("A penalty has already been set.");
    }
    if (!(t_value > 0.)) {
        throw Exception("The exact penalty must be positive.");
    }
    m_exact_penalty = t_value;
    return *this;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_follower_feasibility_check(bool t_value) {
    if (m_follower_feasibility_check) {
        throw Exception("The follower feasibility check has already been configured.");
    }
    m_follower_feasibility_check = t_value;
    return *this;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_penalty_verification(bool t_value) {
    if (m_penalty_verification) {
        throw Exception("The penalty verification has already been configured.");
    }
    m_penalty_verification = t_value;
    return *this;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_configuration_reuse(bool t_value) {
    if (m_configuration_reuse) {
        throw Exception("The configuration reuse has already been configured.");
    }
    m_configuration_reuse = t_value;
    return *this;
}

idol::Bilevel::MinMax::AugmentedLagrangian&
idol::Bilevel::MinMax::AugmentedLagrangian::with_direct_continuous_recourse(bool t_value) {
    m_direct_continuous_recourse = t_value;
    return *this;
}
