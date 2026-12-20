#ifndef IDOL_CL_CONFIGURED_ROBUST_ALGORITHM_H
#define IDOL_CL_CONFIGURED_ROBUST_ALGORITHM_H

#include "RobustMethodManager.h"

namespace RobustMethods {
    void configure_algorithm(idol::Model& t_model, const RobustMethodManager& t_manager);
}

#endif
