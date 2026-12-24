//
// Created by Henri on 18/01/2026.
//
#include <iostream>

#include "Arguments.h"
#include "milp.h"
#include "robust.h"
#include "bilevel.h"

int main(int t_argc, const char** t_argv) {

    const auto args = Arguments::parse(t_argc, t_argv);

    try {
        if (args.problem_type == MILP) {
            milp(args);
        } else if (args.problem_type == BilevelProblem) {
            bilevel(args);
        } else if (args.problem_type == RobustProblem || args.problem_type == AdjustableRobustProblem) {
            robust(args);
        } else {
            std::cerr << "Unknown problem type." << std::endl;
            return 1;
        }
    } catch (const std::exception& t_error) {
        std::cerr << "ERROR: " << t_error.what() << std::endl;
        return 1;
    }

    return 0;
}
