//
// Created by Henri on 01/06/2026.
//
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinRelaxation.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/Optimizers_MaxMinRelaxation.h"
#include "idol/robust/optimizers/RobustOptimizerInterface.h"

idol::Robust::MaxMinRelaxation::MaxMinRelaxation(const Robust::Description& t_description,
                                                 const Bilevel::Description& t_bilevel_description) :
    m_description(t_description),
    m_bilevel_description(t_bilevel_description) {

}

idol::Optimizer* idol::Robust::MaxMinRelaxation::create(const Model& t_model) const {

    if (!m_node_optimizer_factory) {
        throw Exception("No node optimizer was configured.");
    }

    return new Optimizers::Robust::MaxMinRelaxation(
        t_model,
        m_description,
        m_bilevel_description,
        *m_node_optimizer_factory,
        m_initial_scenarios
    );
}

idol::Robust::MaxMinRelaxation::MaxMinRelaxation(const MaxMinRelaxation& t_src) :
    OptimizerFactoryWithDefaultParameters<idol::Robust::MaxMinRelaxation>(t_src),
    m_description(t_src.m_description),
    m_bilevel_description(t_src.m_bilevel_description),
    m_node_optimizer_factory(t_src.m_node_optimizer_factory ? t_src.m_node_optimizer_factory->clone() : nullptr),
    m_initial_scenarios(t_src.m_initial_scenarios) {

}

idol::OptimizerFactory* idol::Robust::MaxMinRelaxation::clone() const {
    return new idol::Robust::MaxMinRelaxation(*this);
}

idol::Robust::MaxMinRelaxation& idol::Robust::MaxMinRelaxation::with_node_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_node_optimizer_factory) {
        throw Exception("A node optimizer has already been configured.");
    }
    if (!t_optimizer.is<Robust::OptimizerInterface>()) {
        throw Exception("The node optimizer must be a Robust::OptimizerInterface.");
    }
    m_node_optimizer_factory.reset(t_optimizer.clone());
    return *this;
}

idol::Robust::MaxMinRelaxation& idol::Robust::MaxMinRelaxation::add_initial_scenario(PrimalPoint t_scenario) {
    m_initial_scenarios.push_back(std::move(t_scenario));
    return *this;
}
