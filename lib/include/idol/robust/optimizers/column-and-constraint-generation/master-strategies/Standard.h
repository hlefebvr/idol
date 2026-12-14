//
// Created by henri on 14.12.26.
//

#ifndef IDOL_CCG_STANDARD_H
#define IDOL_CCG_STANDARD_H

#include "MasterStrategy.h"

namespace idol::Robust::CCG {
    class Standard;
}

/**
 * The master problem is solved by its optimizer, with its own tolerances, and its bound is a lower bound on the
 * robust problem (Zeng and Zhao, 2013).
 */
class idol::Robust::CCG::Standard : public MasterStrategy {
public:
    /** Returns a copy of the strategy. */
    [[nodiscard]] MasterStrategy* clone() const override { return new Standard(*this); }
};

#endif //IDOL_CCG_STANDARD_H
