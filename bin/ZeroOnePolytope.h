#ifndef IDOL_CLI_ZERO_ONE_POLYTOPE_H
#define IDOL_CLI_ZERO_ONE_POLYTOPE_H

#include <string>
#include "idol/bilevel/modeling/Description.h"
#include "idol/robust/modeling/Description.h"

namespace ZeroOnePolytope {

struct DetectionResult {
    bool certified = false;
    std::string reason;
};

/** Necessary explicit box and model checks for converting uncertainty variables to binary. */
bool has_binary_box(const idol::Model& t_uncertainty_set);

/** Vertex attainment holds for fixed recourse matrices, continuous recourse and affine uncertain right-hand sides. */
bool has_safe_robust_structure(const idol::Model& t_model, const idol::Robust::Description& t_description,
                               const idol::Bilevel::Description* t_stages);

/** Certifies a 0-1 polytope using integral bounds/RHS and CMR's TU test when CMR is available. */
DetectionResult detect(const idol::Model& t_uncertainty_set, double t_time_limit);

}

#endif
