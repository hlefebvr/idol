//
// Created by Henri on 02/03/2026.
//
#include "Arguments.h"
#include "idol/bilevel/optimizers/wrappers/Beers/Optimizers_Beers.h"
#include "idol/general/optimizers/logs.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/Optimizers_GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Optimizers_Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/Optimizers_HiGHS.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.h"
#include "idol/mixed-integer/optimizers/wrappers/JuMP/Optimizers_JuMP.h"

#include <CLI/CLI.hpp>
#include <limits>

void Arguments::print_splash() {

    constexpr int width = 40;

    // Top border
    std::cout << "╔════════════════════════════════════════╗\n";

    // Title
    std::cout << "║";
    idol::center(std::cout, std::string("idol ") + IDOL_VERSION, width);
    std::cout << "║\n";

    // Subtitle
    std::cout << "║";
    idol::center(std::cout, "A C++ Framework for Optimization", width);
    std::cout << "║\n";

    // Credit
    std::cout << "║";
    idol::center(std::cout, "by Henri Lefebvre, 2026", width);
    std::cout << "║\n";

    // Website
    std::cout << "║";
    idol::center(std::cout, "https://henrilefebvre.com/idol", width);
    std::cout << "║\n";

    // Bottom border
    std::cout << "╚════════════════════════════════════════╝\n";
}

void Arguments::print_versions() {

    std::cout << "-- Dependencies\n";

    std::cout << "--\tCplex: ";
    if (idol::Optimizers::Cplex::is_available()) {
        std::cout << "available (version " << idol::Optimizers::Cplex::get_version() << ")";
    } else {
        std::cout << "not found";
    }
    std::cout << "\n";

    std::cout << "--\tGLPK: ";
    if (idol::Optimizers::GLPK::is_available()) {
        std::cout << "available (version " << idol::Optimizers::GLPK::get_version() << ")";
    } else {
        std::cout << "not found";
    }
    std::cout << "\n";

    std::cout << "--\tGurobi: ";
    if (idol::Optimizers::Gurobi::is_available()) {
        std::cout << "available (version " << idol::Optimizers::Gurobi::get_version() << ")";
    } else {
        std::cout << "not found";
    }
    std::cout << "\n";

    std::cout << "--\tHiGHS: ";
    if (idol::Optimizers::HiGHS::is_available()) {
        std::cout << "available (version " << idol::Optimizers::HiGHS::get_version() << ")";
    } else {
        std::cout << "not found";
    }
    std::cout << "\n";

    std::cout << "--\tSCIP: ";
    if (idol::Optimizers::SCIP::is_available()) {
        std::cout << "available (version " << idol::Optimizers::SCIP::get_version() << ")";
    } else {
        std::cout << "not found";
    }
    std::cout << "\n";

    std::cout << "--\tJulia: ";
    if (idol::Optimizers::JuMP::is_available()) {
        std::cout << "available (version " << idol::Optimizers::JuMP::get_version() << ")";
    } else {
        std::cout << "not found";
    }
    std::cout << "\n";

    std::cout << "--\tBeers: ";
    if (idol::Optimizers::Bilevel::Beers::is_available()) {
        std::cout << "available (version " << idol::Optimizers::Bilevel::Beers::get_version() << ")";
    } else {
        std::cout << "not found";
    }
    std::cout << "\n";

    std::cout << "--\tMibS: ";
#ifdef IDOL_USE_MIBS
    std::cout << "shipped with idol";
#else
    std::cout << "not found";
#endif
    std::cout << "\n";

    /*
    std::cout << "--\tLocal-MIP: ";
#ifdef IDOL_USE_LOCAL_MIP
    std::cout << "shipped with idol";
#else
    std::cout << "not found";
#endif
    std::cout << "\n";
    */
}

Arguments::Arguments() {
    print_splash();
}

std::ostream& operator<<(std::ostream& t_os, ProblemType t_problem_type) {
    switch (t_problem_type) {
    case MILP: return t_os << "MILP";
    case RobustProblem: return t_os << "robust problem";
    case AdjustableRobustProblem: return t_os << "adjustable robust problem";
    case BilevelProblem: return t_os << "bilevel problem";
    default:;
    }
    throw std::runtime_error("Undefined problem type.");
}

void add_default_args(CLI::App* t_app, Arguments& t_result) {
    t_app->add_option("--time-limit", t_result.time_limit, "Time limit in seconds")->configurable();
    t_app->add_option("--thread-limit", t_result.n_threads, "Maximum number of threads")->configurable();
    const auto tolerance = CLI::Range(0., std::numeric_limits<double>::max());
    t_app->add_option("--tol-feasibility", t_result.tol_feasibility, "Feasibility tolerance")
        ->check(tolerance)->configurable();
    t_app->add_option("--tol-optimality", t_result.tol_optimality, "Optimality tolerance")
        ->check(tolerance)->configurable();
    t_app->add_option("--tol-integrality", t_result.tol_integrality, "Integer feasibility tolerance")
        ->check(tolerance)->configurable();
    t_app->add_option("--tol-mip-relative-gap", t_result.tol_mip_relative_gap, "Relative MIP gap tolerance")
        ->check(tolerance)->configurable();
    t_app->add_option("--tol-mip-absolute-gap", t_result.tol_mip_absolute_gap, "Absolute MIP gap tolerance")
        ->check(tolerance)->configurable();
    t_app->add_option("--json-output", t_result.json_output_file,
                      "Write the solve result and configuration as JSON to this file")->configurable();
    t_app->add_option("--json-include", t_result.json_include,
                      "Optional JSON content: solution-pool (robust CCG/Benders/SICG)")
        ->check(CLI::IsMember({"solution-pool"}))->configurable();
}

void add_solver_args(CLI::App* t_app, Arguments& t_result) {
    t_app->add_option("--solver", t_result.solver, "Fallback solver for LP, MILP, and nonlinear models")->configurable();
    t_app->add_option("--lp-solver", t_result.lp_solver, "Solver for linear programs")->configurable();
    t_app->add_option("--milp-solver", t_result.milp_solver, "Solver for integer or SOS models")->configurable();
    t_app->add_option("--nlp-solver", t_result.nlp_solver, "Solver for nonlinear models, including mixed-integer nonlinear models")->configurable();
}

Arguments Arguments::parse(int t_argc, const char** t_argv) {

    Arguments result;
    bool show_version = false;

    CLI::App app {"idol command line interface"};

    // Configuration file and default tools (help, version, etc.)
    app.require_subcommand(0, 2);
    app.allow_config_extras(false);
    app.set_help_flag("--help, -h", "Prints help.");
    app.set_help_all_flag("--help-all", "Prints help of all sub-commands.");
    app.add_flag("--version,-v", show_version, "Prints the version and third-party tools versions.");
    auto* config = app.set_config("--config,-c", "", "Reads a configuration file (.ini).")->check(CLI::ExistingFile);

    // Operations
    constexpr auto solve_description = "Solves a given problem.";
    constexpr auto show_description = "Shows available methods and requirements for a problem.";

    /// ============================================================================
    /// Top-level problem classes
    /// ============================================================================

    auto* milp     = app.add_subcommand("milp", "MILP");
    auto* bilevel  = app.add_subcommand("bilevel", "Bilevel");
    auto* robust   = app.add_subcommand("robust", "Robust");

    /// ============================================================================
    /// MILP
    /// ============================================================================

    auto* solve_milp    = milp->add_subcommand("solve", solve_description);
    auto* show_milp     = milp->add_subcommand("show", show_description);

    const auto add_args_for_milp = [&](auto* t_target) {

        t_target->add_option(
            "file",
            result.file,
            ".mps or .lp file")
            ->check(CLI::ExistingFile);

        t_target->add_option(
            "--julia-using",
            result.julia_using,
            "A comma-separated list of Julia modules to load at the beginning of the Julia session (relevant only if a solver option selects JuMP).")
            ->configurable();

        t_target->add_option(
            "--jump-optimizer",
            result.jump_optimizer,
            "JuMP optimizer to be used (required if a solver option selects JuMP).")
            ->configurable();

        add_solver_args(t_target, result);

        add_default_args(t_target, result);

        return t_target;
    };

    add_args_for_milp(solve_milp);
    solve_milp->add_option("--save-primal", result.save_primal_file, "Write the incumbent to a Gurobi SOL file")->configurable();
    add_args_for_milp(show_milp);

    /// ============================================================================
    /// Bilevel
    /// ============================================================================

    auto* solve_bilevel = bilevel->add_subcommand("solve", solve_description);
    auto* show_bilevel  = bilevel->add_subcommand("show", "Shows detected structure and applicable algorithms.");

    const auto add_args_for_bilevel = [&](auto* t_target) {

        t_target->add_option(
            "file",
            result.file,
            ".mps or .lp file containing the single-level relaxation")
            ->check(CLI::ExistingFile);

        auto* aux = t_target->add_option(
            "--aux",
            result.aux_file,
            ".aux file")
            ->configurable()
            ->check(CLI::ExistingFile);

        auto* ce = t_target->add_option(
            "--ce",
            result.ce_file,
            "counterfactual explanation input file")
            ->configurable()
            ->check(CLI::ExistingFile);

        t_target->add_flag(
            "--pessimistic",
            result.pessimistic,
            "For bilevel problems, indicates to solve the pessimistic variant "
            "of the problem")
            ->configurable();

        t_target->add_flag(
            "--no-kleinert-vi",
            result.no_kleinert_vi,
            "For bilevel problems, for KKT-based approaches, indicates to not "
            "use the valid inequalities from Kleinert et al. (2020) "
            "[https://doi.org/10.1007/s11590-020-01660-6]")
            ->configurable();

        t_target->add_option(
            "--bound-provider",
            result.bound_provider,
            "Provides a file storing big-M values for KKT-based reformulations.")
            ->configurable();
        t_target->add_option("--algorithm", result.algorithm,
                             "Bilevel algorithm (see bilevel show).")
            ->configurable();
        add_solver_args(t_target, result);

        add_default_args(t_target, result);

        aux->excludes(ce);
        ce->excludes(aux);

        return t_target;
    };

    add_args_for_bilevel(solve_bilevel);
    solve_bilevel->add_option("--save-primal", result.save_primal_file, "Write the incumbent to a Gurobi SOL file")->configurable();
    add_args_for_bilevel(show_bilevel);

    /// ============================================================================
    /// Robust
    /// ============================================================================

    auto* solve_robust  = robust->add_subcommand("solve", solve_description);
    auto* show_robust   = robust->add_subcommand("show", "Shows detected assumptions and available algorithms.");

    const auto add_args_for_robust = [&](auto* t_target) {

        t_target->add_option(
            "file",
            result.file,
            ".mps or .lp file containing the deterministic problem")
            ->check(CLI::ExistingFile);

        t_target->add_option(
            "--aux",
            result.aux_file,
            ".aux file used to indicate stages")
            ->configurable();

        auto* uncertainty_param = t_target->add_option(
            "--uncertainty-param,--par",
            result.uncertainty_param_file,
            ".par file for bilevel and two-stage robust problems")
            ->configurable();

        auto* uncertainty_set = t_target->add_option(
            "--uncertainty-set,--unc",
            result.uncertainty_set_file,
            ".mps/.lp file for the uncertainty set in robust problems")
            ->configurable();

        t_target->add_option(
            "--bound-provider",
            result.bound_provider,
            "A certified numerical ALD penalty or uniform KKT bound, or a file with individual KKT bounds.")
            ->configurable();

        t_target->add_option("--algorithm", result.algorithm,
                             "Robust algorithm (see robust show).")
            ->configurable();
        t_target->add_option("--separation", result.separation,
                             "Separation formulation; a sequential pair is feasibility,optimality.")
            ->configurable();
        t_target->add_option("--separation-type", result.separation_type,
                             "unified, sequential, feasibility, or optimality.")
            ->check(CLI::IsMember({"unified", "sequential", "feasibility", "optimality"}))
            ->configurable();
        t_target->add_option("--heuristic", result.heuristic,
                             "off, ADM, first-violated, or ADM,first-violated.")
            ->configurable();
        t_target->add_option("--verification", result.verification,
                             "systematic, lazy, or deferred certification.")
            ->check(CLI::IsMember({"systematic", "lazy", "deferred"}))
            ->configurable();
        t_target->add_option("--pooled-separation", result.pooled_separation,
                             "on or off: check Benders cuts for generated scenarios.")
            ->check(CLI::IsMember({"on", "off"}))->configurable();
        t_target->add_option("--cut-selection", result.cut_selection,
                             "on or off: search for a deeper cut from the current dual solution.")
            ->check(CLI::IsMember({"on", "off"}))->configurable();
        t_target->add_option("--pool-expansion", result.pool_expansion,
                             "on or off: retain scenarios found by cut selection.")
            ->check(CLI::IsMember({"on", "off"}))->configurable();
        t_target->add_option("--violation-norm", result.violation_norm,
                             "l1 or linf: norm of the constraint violation measured by feasibility separation "
                             "and phase-one recourse problems (l1 by default).")
            ->check(CLI::IsMember({"l1", "linf"}))->configurable();
        t_target->add_option("--elastic-rows", result.elastic_rows,
                             "all or linking: rows relaxed by feasibility separation and phase-one recourse problems "
                             "(all by default); linking relaxes only the rows with first-stage variables.")
            ->check(CLI::IsMember({"all", "linking"}))->configurable();
        t_target->add_option("--mountain-climbing", result.mountain_climbing,
                             "on or off: alternate scenario and dual optimization in pooled separation.")
            ->check(CLI::IsMember({"on", "off"}))->configurable();
        t_target->add_option("--intermediate-scenarios", result.intermediate_scenarios,
                             "on or off: retain intermediate mountain-climbing scenarios.")
            ->check(CLI::IsMember({"on", "off"}))->configurable();
        t_target->add_option("--intermediate-cuts", result.intermediate_cuts,
                             "on or off: retain intermediate mountain-climbing cuts.")
            ->check(CLI::IsMember({"on", "off"}))->configurable();

        add_solver_args(t_target, result);

        t_target->add_flag(
            "--complete-recourse",
            result.complete_recourse,
            "If present, indicates that the two-stage robust problem has "
            "complete recourse.")
            ->configurable();

        t_target->add_flag(
            "--zero-one-polytope",
            result.zero_one_polytope,
            "Assert that the continuous uncertainty set is the convex hull of its binary points."
            " Used only with continuous recourse and uncertainty in right-hand sides or first-stage technology coefficients.")
            ->configurable();


        t_target->add_flag(
            "--iis",
            result.max_min_use_iis,
            "Use adaptive IIS-selected centroid branching with the BBBB dantzig-wolfe oracle. Requires a master "
            "solver with IIS support, such as Gurobi; otherwise branching falls back to the all-cut centroid.")
            ->configurable();

        t_target->add_option(
            "--bbbb-cut-stop",
            result.bbbb_cut_stop,
            "BBBB with the lagrangian-cut-generation oracle: optimal (default) solves each separation to optimality; "
            "first-violated stops it at the first point whose cut is violated by the candidate (a candidate is still "
            "certified by a separation solved to optimality).")
            ->check(CLI::IsMember({"optimal", "first-violated"}))
            ->configurable();

        t_target->add_option(
            "--bbbb-copy-penalty",
            result.bbbb_copy_penalty,
            "BBBB with the lagrangian-cut-generation oracle, when decisions are copied: exact (default) penalizes the "
            "copies with the exact big-M at every node; adaptive uses a smaller penalty, doubled when needed, and the "
            "exact one only when the cuts of a node agree on the first-stage decisions.")
            ->check(CLI::IsMember({"exact", "adaptive"}))
            ->configurable();

        t_target->add_option(
            "--bbbb-branch-diagnostics",
            result.max_min_branch_diagnostics,
            "Write BBBB branching decisions and evaluated child bounds to a CSV file.")
            ->configurable();

        t_target->add_option(
            "--bbbb-node-selection",
            result.max_min_node_selection,
            "BBBB node selection: best-bound (default) or depth-first.")
            ->check(CLI::IsMember({ "best-bound", "depth-first" }))
            ->configurable();

        t_target->add_option(
            "--bbbb-threads",
            result.bbbb_threads,
            "BBBB: number of threads exploring the tree after the root node (default 1). The exploration is not "
            "deterministic; the thread limit is shared by the node solves of the threads.")
            ->check(CLI::PositiveNumber)
            ->configurable();

        t_target->add_option(
            "--bbbb-branching",
            result.max_min_branching,
            "BBBB branching: centroid (default), meb (up to three fixings), or mdb (two variables)."
            " MEB and MDB require binary first-stage decisions.")
            ->check(CLI::IsMember({ "centroid", "meb", "mdb" }))
            ->configurable();

        t_target->add_option(
            "--inexact",
            result.inexact,
            "Use the inexact master strategy: on or off.")
            ->check(CLI::IsMember({"on", "off"}))
            ->configurable();

        t_target->add_option(
            "--n-policies",
            result.n_policies,
            "The number of policies for K-adaptability approaches.")
            ->configurable();

        t_target->add_option(
            "--kadaptability-optimizer",
            result.kadaptability_optimizer,
            "How the K-adaptability formulation is solved: idol (branch-and-bound of idol with LP nodes, default),"
            " idol-milp (branch-and-bound of idol over scenario assignments with MILP nodes) or cplex (branch-and-cut"
            " of CPLEX with control callbacks, as the original implementation).")
            ->check(CLI::IsMember({"idol", "idol-milp", "cplex"}))
            ->configurable();

        uncertainty_set->needs(uncertainty_param);
        uncertainty_param->needs(uncertainty_set);

        add_default_args(t_target, result);

        return t_target;
    };

    add_args_for_robust(solve_robust);
    solve_robust->add_option("--save-primal", result.save_primal_file, "Write the incumbent to a Gurobi SOL file")->configurable();
    add_args_for_robust(show_robust);

    /* PARSE ARGUMENTS */
    try {
        app.parse(t_argc, t_argv);
    } catch (const CLI::ParseError &e) {
        app.exit(e);
        exit(e.get_exit_code());
    }

    if (show_version) {
        print_versions();
        exit(0);
    }

    if (!*milp && !*robust && !*bilevel) {
        std::cerr << "idol_cl was called without any sub-command.\nPlease refer to the help (-h option)." << std::endl;
        exit(1);
    }

    if (*show_milp || *show_robust || *show_bilevel) {
        result.sub_command = Show;
    } else if (*solve_bilevel || *solve_robust || *solve_milp) {
        result.sub_command = Solve;
        if (result.file.empty()) {
            std::cerr << "The solve sub-command was called without specifying file." << std::endl;
            exit(1);
        }
    }

    if (*config) {
        std::cout << "-- The configuration file is " << config->as<std::string>() << '.' << std::endl;
    } else {
        std::cout << "-- No configuration file loaded." << std::endl;
    }

    if (!result.json_include.empty() && result.json_output_file.empty()) {
        std::cerr << "--json-include requires --json-output." << std::endl;
        exit(1);
    }

    if (*robust) {
        result.problem_type = RobustProblem;
        if (!result.aux_file.empty()) {
            result.problem_type = AdjustableRobustProblem;
        }
    } else if (*bilevel) {
        result.problem_type = BilevelProblem;
    }
    if (!result.json_include.empty() && !*robust) {
        std::cerr << "--json-include solution-pool requires a robust solve." << std::endl;
        exit(1);
    }

    std::cout << "-- Problem type is " << result.problem_type << '.' << std::endl;
    if (!idol::is_pos_inf(result.time_limit)) {
        std::cout << "-- The time limit is set to " << result.time_limit << " seconds." << std::endl;
    } else {
        std::cout << "-- No time limit was configured (use --time-limit to configure)." << std::endl;
    }
    std::cout << "-- Using up to " << result.n_threads << " threads (use --thread-limit to configure)." << std::endl;

    return result;
}
