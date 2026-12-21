#ifndef IDOL_CL_TOLERANCES_H
#define IDOL_CL_TOLERANCES_H

#include "Arguments.h"
#include "idol/general/optimizers/Optimizer.h"

inline void apply_tolerances(idol::Env& t_env, const Arguments& t_args) {
    if (t_args.tol_feasibility >= 0.) { t_env.set_tol_feasibility(t_args.tol_feasibility); }
    if (t_args.tol_optimality >= 0.) { t_env.set_tol_optimality(t_args.tol_optimality); }
    if (t_args.tol_integrality >= 0.) { t_env.set_tol_integer(t_args.tol_integrality); }
    if (t_args.tol_mip_relative_gap >= 0.) { t_env.set_tol_mip_relative_gap(t_args.tol_mip_relative_gap); }
    if (t_args.tol_mip_absolute_gap >= 0.) { t_env.set_tol_mip_absolute_gap(t_args.tol_mip_absolute_gap); }
}

inline void apply_tolerances(idol::Optimizer& t_optimizer, const Arguments& t_args) {
    if (t_args.tol_feasibility >= 0.) { t_optimizer.set_tol_feasibility(t_args.tol_feasibility); }
    if (t_args.tol_optimality >= 0.) { t_optimizer.set_tol_optimality(t_args.tol_optimality); }
    if (t_args.tol_integrality >= 0.) { t_optimizer.set_tol_integer(t_args.tol_integrality); }
    if (t_args.tol_mip_relative_gap >= 0.) { t_optimizer.set_tol_mip_relative_gap(t_args.tol_mip_relative_gap); }
    if (t_args.tol_mip_absolute_gap >= 0.) { t_optimizer.set_tol_mip_absolute_gap(t_args.tol_mip_absolute_gap); }
}

#endif
