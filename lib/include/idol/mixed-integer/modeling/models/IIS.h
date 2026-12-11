#ifndef IDOL_IIS_H
#define IDOL_IIS_H

#include <vector>
#include "idol/mixed-integer/modeling/variables/Var.h"
#include "idol/mixed-integer/modeling/constraints/Ctr.h"
#include "idol/mixed-integer/modeling/constraints/QCtr.h"
#include "idol/mixed-integer/modeling/constraints/SOSCtr.h"

namespace idol {

/**
 * An infeasible subsystem in original model handles.
 *
 * The returned members are infeasible together. When minimal is false, the
 * solver stopped before proving that every member is necessary. A model may
 * have several different IISs; this is one of them.
 */
struct IIS {
    std::vector<Var> lower_bounds;
    std::vector<Var> upper_bounds;
    std::vector<Ctr> constraints;
    std::vector<QCtr> quadratic_constraints;
    std::vector<SOSCtr> sos_constraints;
    bool minimal = false;
};

}

#endif
