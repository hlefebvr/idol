//
// Created by henri on 21.12.26.
//

#ifndef IDOL_CCG_VIOLATIONNORM_H
#define IDOL_CCG_VIOLATIONNORM_H

namespace idol::Robust::CCG {
    /**
     * The norm of the constraint violation minimized by the phase-one (feasibility) problems of the second stage.
     * L1 has one slack per violated constraint and minimizes their sum: each dual is bounded by one.
     * LInf minimizes the largest slack: the duals are normalized by the sum of their absolute values.
     */
    enum class ViolationNorm { L1, LInf };
}

#endif //IDOL_CCG_VIOLATIONNORM_H
