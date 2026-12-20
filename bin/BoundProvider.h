#ifndef IDOL_CL_BOUND_PROVIDER_H
#define IDOL_CL_BOUND_PROVIDER_H

#include <cmath>
#include <memory>
#include <string>
#include "idol/mixed-integer/modeling/models/KKT.h"

inline std::unique_ptr<idol::Reformulators::KKT::BoundProvider>
read_bound_provider(const std::string& t_specification) {
    std::size_t parsed = 0;
    try {
        const double value = std::stod(t_specification, &parsed);
        if (parsed == t_specification.size()) {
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

#endif
