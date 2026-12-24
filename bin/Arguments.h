//
// Created by Henri on 02/03/2026.
//

#ifndef IDOL_PARSE_ARGUMENTS_H
#define IDOL_PARSE_ARGUMENTS_H

#include <string>

#include "idol/mixed-integer/modeling/objects/Env.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/logs/Info.h"

enum ProblemType { MILP, RobustProblem, AdjustableRobustProblem, BilevelProblem };
enum SubCommand { Solve, Show, None };

std::ostream& operator<<(std::ostream& t_os, ProblemType t_problem_type);

class Arguments {
    static void print_splash();
    static void print_versions();
public:
    Arguments();

    ProblemType problem_type = MILP;
    SubCommand sub_command = None;
    bool mute = false;
    std::string json_output_file;
    std::string json_include;
    std::string save_primal_file;
    double time_limit = idol::Inf;
    unsigned int n_threads = 1;

    // MILPs
    std::string file;
    double tol_feasibility = -1.;
    double tol_optimality = -1.;
    double tol_integrality = -1.;
    double tol_mip_relative_gap = -1.;
    double tol_mip_absolute_gap = -1.;
    std::string julia_using;
    std::string jump_optimizer;
    std::string solver;
    std::string lp_solver;
    std::string milp_solver;
    std::string nlp_solver;

    // Bilevel
    std::string aux_file;
    std::string ce_file;
    bool pessimistic = false;
    bool no_kleinert_vi = false;
    std::string bound_provider;

    // Robust
    std::string uncertainty_set_file;
    std::string uncertainty_param_file;
    bool complete_recourse = false;
    bool zero_one_polytope = false;
    unsigned int n_policies = -1;
    std::string kadaptability_optimizer;
    bool max_min_use_iis = false;
    std::string bbbb_cut_stop = "optimal";
    std::string bbbb_copy_penalty = "exact";
    std::string max_min_branch_diagnostics;
    std::string max_min_node_selection;
    unsigned int bbbb_threads = 1;
    std::string max_min_branching;
    std::string algorithm;
    std::string separation;

    std::string separation_type = "sequential";
    std::string heuristic = "off";
    std::string verification = "lazy";
    std::string inexact = "off";
    std::string pooled_separation;
    std::string cut_selection;
    std::string pool_expansion;
    std::string violation_norm;
    std::string elastic_rows;
    std::string mountain_climbing;
    std::string intermediate_scenarios;
    std::string intermediate_cuts;

    static Arguments parse(int t_argc, const char** t_argv);
};

#endif //IDOL_PARSE_ARGUMENTS_H
