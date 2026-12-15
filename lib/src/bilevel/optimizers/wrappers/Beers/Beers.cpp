//
// Created by henri on 16.12.26.
//
#include "idol/bilevel/optimizers/wrappers/Beers/Beers.h"
#include "idol/bilevel/optimizers/wrappers/Beers/Optimizers_Beers.h"
#include "idol/general/utils/exceptions/Exception.h"

idol::Bilevel::Beers::Beers(const Bilevel::Description &t_description) : m_description(&t_description) {

}

idol::Optimizer *idol::Bilevel::Beers::create(const Model &t_model) const {

    if (!m_description) {
        throw Exception("The bilevel description has not been set.");
    }

    return new Optimizers::Bilevel::Beers(t_model, *m_description, m_external_params);
}

void idol::Bilevel::Beers::set_bilevel_description(const Description &t_bilevel_description) {
    m_description = &t_bilevel_description;
}

idol::Bilevel::Beers &idol::Bilevel::Beers::with_external_param(const std::string &t_param, const std::string &t_value) {

    for (const auto& [param, value] : m_external_params) {
        if (param == t_param) {
            throw Exception("Beers parameter " + t_param + " has already been configured.");
        }
    }

    m_external_params.emplace_back(t_param, t_value);

    return *this;
}

idol::Bilevel::Beers *idol::Bilevel::Beers::clone() const {
    return new Beers(*this);
}

bool idol::Bilevel::Beers::is_available() {
    return Optimizers::Bilevel::Beers::is_available();
}

std::string idol::Bilevel::Beers::get_version() {
    return Optimizers::Bilevel::Beers::get_version();
}
