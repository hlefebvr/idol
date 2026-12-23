//
// Created by Henri on 23/12/2026.
//

#ifndef IDOL_DEDUCE_SECOND_STAGE_BOUNDS_H
#define IDOL_DEDUCE_SECOND_STAGE_BOUNDS_H

#include <vector>
#include "idol/robust/modeling/Description.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/mixed-integer/modeling/models/Model.h"

namespace idol::Robust {

    struct SecondStageBound {
        Var var;
        double lb;
        double ub;
    };

    /**
     * Bounds on the second-stage variables that some optimal recourse satisfies for every first-stage decision and
     * every scenario: every feasible recourse is dominated (feasible, not more costly) by one within these bounds.
     * They are deduced by Presolvers::OneRowBoundTightening (bounds of every feasible recourse) and
     * Presolvers::OptimalityBoundTightening (bounds of some optimal recourse) on the rows of the model, in which each
     * uncertain term is bounded over the box of the uncertainty set and the first-stage variables over their bounds;
     * the costs of the second-stage variables range over their uncertain objective coefficients. Adding these bounds as
     * constraints thus yields an equivalent problem; the model itself is left unchanged.
     *
     * Second-stage variables with an uncertain coefficient keep their bounds. Nothing is deduced with quadratic or SOS
     * structures.
     * @param t_first_stage if given, the first-stage decisions are fixed to these values (e.g., in a separation
     * problem), and the bounds hold for these decisions only
     * @return the bounds of every second-stage variable, deduced or original
     */
    std::vector<SecondStageBound> deduce_second_stage_bounds(const Model& t_model,
                                                             const Description& t_robust_description,
                                                             const Bilevel::Description& t_bilevel_description,
                                                             const PrimalPoint* t_first_stage = nullptr);

}

#endif //IDOL_DEDUCE_SECOND_STAGE_BOUNDS_H
