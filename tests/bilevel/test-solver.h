//
// Created by henri on 15.12.26.
//

#ifndef IDOL_TESTS_BILEVEL_TEST_SOLVER_H
#define IDOL_TESTS_BILEVEL_TEST_SOLVER_H

#include <cstdlib>
#include <memory>
#include <string>
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.h"

/**
 * The solver of the bilevel tests that need a quadratic or MILP solver. Solvers are loaded at run time, so it is chosen
 * at run time, by the environment variable IDOL_TEST_SOLVER (Gurobi or SCIP; Gurobi by default).
 */
namespace test_solver {

    inline std::string name() {
        const char* name = std::getenv("IDOL_TEST_SOLVER");
        return name ? name : "Gurobi";
    }

    inline bool is_available() {
        const auto solver = name();
        if (solver == "Gurobi") { return idol::Optimizers::Gurobi::is_available(); }
        if (solver == "SCIP") { return idol::Optimizers::SCIP::is_available(); }
        throw idol::Exception("Unknown test solver " + solver + ".");
    }

    inline const idol::OptimizerFactory& factory() {
        static const std::unique_ptr<idol::OptimizerFactory> result = []() -> std::unique_ptr<idol::OptimizerFactory> {
            const auto solver = name();
            if (solver == "Gurobi") { return std::unique_ptr<idol::OptimizerFactory>(idol::Gurobi().clone()); }
            if (solver == "SCIP") { return std::unique_ptr<idol::OptimizerFactory>(idol::SCIP().clone()); }
            throw idol::Exception("Unknown test solver " + solver + ".");
        }();
        return *result;
    }

}

#endif //IDOL_TESTS_BILEVEL_TEST_SOLVER_H
