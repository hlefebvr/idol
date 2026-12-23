//
// Created by henri on 23.12.26.
//

#ifndef IDOL_BASIS_H
#define IDOL_BASIS_H

#include "idol/general/utils/Map.h"
#include "idol/mixed-integer/modeling/variables/Var.h"
#include "idol/mixed-integer/modeling/constraints/Ctr.h"
#include "idol/mixed-integer/modeling/Types.h"

namespace idol {

    /**
     * The status of a variable, or of the activity of a linear constraint, in a simplex basis.
     *
     * A non-basic constraint is tight: its activity is at its right-hand side, which is its upper side for a
     * less-or-equal constraint (AtUpper) and its lower side for a greater-or-equal constraint (AtLower). An equality
     * constraint is reported as AtLower, and any non-basic status means tight for it.
     */
    enum class BasisStatus { Basic, AtLower, AtUpper, Free };

    /**
     * A simplex basis in model handles, so that it remains meaningful after variables or constraints are added or
     * removed.
     *
     * When a basis is given to an optimizer, a variable without status is non-basic at one of its bounds, and a
     * constraint without status is basic. In particular, the basis of a linear program remains valid for the linear
     * program obtained by changing bounds and adding constraints, which makes it a warm start for branch-and-bound
     * children.
     */
    struct Basis {
        Map<Var, BasisStatus> variables;
        Map<Ctr, BasisStatus> constraints;

        /**
         * Returns the status of the variable for a solver: the stored one if it is consistent with the bounds of the
         * variable, a non-basic status at a finite bound otherwise, or Free if the variable has no finite bound.
         */
        [[nodiscard]] BasisStatus status(const Var& t_var, double t_lb, double t_ub) const;

        /** Returns true if the constraint is basic, which is the case of a constraint without status. */
        [[nodiscard]] bool is_basic(const Ctr& t_ctr) const;

        /** Returns the status of a non-basic constraint of this type, as reported by get_basis. */
        [[nodiscard]] static BasisStatus tight_status(CtrType t_type);
    };

}

#endif //IDOL_BASIS_H
