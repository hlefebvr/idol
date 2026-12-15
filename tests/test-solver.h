//
// Created by henri on 15.12.26.
//

#ifndef IDOL_TESTS_TEST_SOLVER_H
#define IDOL_TESTS_TEST_SOLVER_H

#include <cstdlib>
#include <memory>
#include <string>
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.h"

/**
 * The solver of the tests (bilevel, robust) that need a quadratic or MILP solver. Solvers are loaded at run time, so it is chosen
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

    inline std::unique_ptr<idol::OptimizerFactory> make_factory(bool t_infeasible_or_unbounded_info) {
        const auto solver = name();
        if (solver == "Gurobi") {
            return std::unique_ptr<idol::OptimizerFactory>(
                    idol::Gurobi().with_infeasible_or_unbounded_info(t_infeasible_or_unbounded_info).clone());
        }
        if (solver == "SCIP") {
            return std::unique_ptr<idol::OptimizerFactory>(
                    idol::SCIP().with_infeasible_or_unbounded_info(t_infeasible_or_unbounded_info).clone());
        }
        throw idol::Exception("Unknown test solver " + solver + ".");
    }

    inline const idol::OptimizerFactory& factory() {
        static const auto result = make_factory(false);
        return *result;
    }

    /** The test solver, which distinguishes infeasibility from unboundedness (e.g., for Farkas certificates). */
    inline const idol::OptimizerFactory& factory_with_infeasible_or_unbounded_info() {
        static const auto result = make_factory(true);
        return *result;
    }

}

#endif //IDOL_TESTS_TEST_SOLVER_H
