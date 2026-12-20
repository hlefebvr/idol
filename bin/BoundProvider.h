#ifndef IDOL_CL_BOUND_PROVIDER_H
#define IDOL_CL_BOUND_PROVIDER_H

#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include "idol/mixed-integer/modeling/models/KKT.h"

inline std::unique_ptr<idol::Reformulators::KKT::BoundProvider>
read_bound_provider(const std::string& t_specification) {
    std::size_t parsed = 0;
    try {
        const double value = std::stod(t_specification, &parsed);
        if (parsed == t_specification.size()) {
            if (!std::isfinite(value) || value <= 0.) {
                throw idol::Exception("A numerical --bound-provider value must be finite and positive.");
            }
            return std::make_unique<idol::Reformulators::KKT::BoundProviderConstant>(value);
        }
    } catch (const std::invalid_argument&) {
        // A nonnumeric specification is a filename.
    } catch (const std::out_of_range&) {
        throw idol::Exception("The numerical --bound-provider value is out of range.");
    }
    return std::make_unique<idol::Reformulators::KKT::BoundProviderMap>(
        idol::Reformulators::KKT::BoundProviderMap::from_file(t_specification));
}

inline double read_certified_exact_penalty(const std::string& t_specification) {
    std::size_t parsed = 0;
    double value;
    try {
        value = std::stod(t_specification, &parsed);
    } catch (const std::exception&) {
        throw idol::Exception("An exact ALD penalty requires a numerical --bound-provider value certified for the selected formulation.");
    }
    if (parsed != t_specification.size() || !std::isfinite(value) || value <= 0.) {
        throw idol::Exception("An exact ALD penalty requires a finite positive numerical --bound-provider value certified for the selected formulation.");
    }
    return value;
}

#endif
