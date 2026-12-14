//
// Created by henri on 14.12.26.
//

#ifndef IDOL_CCG_RECOURSECOPIES_H
#define IDOL_CCG_RECOURSECOPIES_H

#include "ScenarioStrategy.h"

namespace idol::Robust::CCG {
    class RecourseCopies;
}

/**
 * Every scenario is represented by a copy of the second-stage problem, i.e., new columns and constraints in the master
 * problem (Zeng and Zhao, 2013). This is the default.
 */
class idol::Robust::CCG::RecourseCopies : public ScenarioStrategy {
public:
    /** Returns a copy of the strategy. */
    [[nodiscard]] ScenarioStrategy* clone() const override { return new RecourseCopies(*this); }
};

#endif //IDOL_CCG_RECOURSECOPIES_H
