//
// Created by Henri on 19/02/2026.
//

#ifndef IDOL_SOLVE_ROBUST_H
#define IDOL_SOLVE_ROBUST_H

#include "Arguments.h"
#include "output.h"
#include "idol/bilevel/modeling/read_from_file.h"
#include "idol/robust/modeling/read_from_file.h"
#include "method-managers/robust/RobustMethodManager.h"
#include "ZeroOnePolytope.h"

#include "idol/mixed-integer/optimizers/dantzig-wolfe/Optimizers_DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/Optimizers_BranchAndBound.h"
#include "idol/robust/optimizers/convexification/Optimizers_Convexification.h"
#include "idol/bilevel/optimizers/wrappers/Beers/Beers.h"
#include "idol/bilevel/optimizers/wrappers/MibS/Optimizers_MibS.h"

#include <algorithm>

inline void robust(const Arguments& t_args) {

    using namespace idol;

    Env env;
    env.set_param_thread_limit(t_args.n_threads);

    // Read model
    std::optional<Model> model;
    if (!t_args.file.empty()) {
        std::cout << "-- Read main model from " << t_args.file << std::endl;
        model.emplace(Model::read_from_file(env, t_args.file));
    }

    // Read robust description
    std::optional<Robust::Description> robust_description;
    if (!t_args.uncertainty_param_file.empty() && !t_args.uncertainty_set_file.empty()) {
        std::cout << "-- Read uncertainty parameterization from " << t_args.uncertainty_param_file << std::endl;
        std::cout << "-- Read uncertainty set from " << t_args.uncertainty_set_file << std::endl;
        robust_description.emplace(Robust::read_from_file(*model, t_args.uncertainty_param_file, t_args.uncertainty_set_file));
    }

    // Read bilevel description
    std::optional<Bilevel::Description> bilevel_description;
    if (!t_args.aux_file.empty()) {
        std::cout << "-- Read stage description from " << t_args.aux_file << std::endl;
        bilevel_description = Bilevel::read_bilevel_description(*model, t_args.aux_file);
    }

    bool certified_zero_one_polytope = false;
    if (robust_description) {
        const auto& uncertainty_set = robust_description->uncertainty_set();
        bool has_continuous = false;
        bool has_binary = false;
        for (const auto& var : uncertainty_set.vars()) {
            has_continuous |= uncertainty_set.get_var_type(var) == Continuous;
            has_binary |= uncertainty_set.get_var_type(var) == Binary;
        }
        const bool preserve_continuous_uncertainty =
            t_args.separation.find("D-KKT") != std::string::npos ||
            t_args.separation.find("D-SD") != std::string::npos ||
            t_args.separation.find("D-BEERS") != std::string::npos;
        const bool needs_binary_uncertainty = t_args.algorithm.empty() ||
            t_args.algorithm == "BBBB" ||
            t_args.separation.find("D-MILP") != std::string::npos ||
            t_args.separation.find("SD-MILP") != std::string::npos ||
            t_args.separation == "MibS" || t_args.separation == "CVCCG" ||
            t_args.separation == "ALD" || t_args.separation == "ALD/L" ||
            t_args.separation == "ALD/D" || t_args.separation == "ALD-BigM" ||
            t_args.separation == "ALD-D" || t_args.separation == "ALD/S-D" ||
            t_args.separation == "ALD/L-D" || t_args.separation == "ALD/D-D";
        if (has_continuous || has_binary) {
            const bool safe_structure = model && ZeroOnePolytope::has_safe_robust_structure(
                *model, *robust_description, bilevel_description ? &*bilevel_description : nullptr);
            const bool binary_box = ZeroOnePolytope::has_binary_box(uncertainty_set);
            if (t_args.zero_one_polytope && (!safe_structure || !binary_box)) {
                std::cerr << "--zero-one-polytope requires continuous recourse, only right-hand-side or first-stage"
                             " technology uncertainty, an independent linear uncertainty set, and explicit 0-1 bounds."
                          << std::endl;
                exit(1);
            }
            if (safe_structure && binary_box) {
                const auto detection = t_args.zero_one_polytope
                    ? ZeroOnePolytope::DetectionResult{ true, "asserted by --zero-one-polytope" }
                    : ZeroOnePolytope::detect(uncertainty_set, std::min(5., t_args.time_limit));
                if (detection.certified) {
                    certified_zero_one_polytope = true;
                    const bool convert_globally = t_args.sub_command != Show && has_continuous && needs_binary_uncertainty &&
                        !preserve_continuous_uncertainty &&
                        (t_args.algorithm.empty() || t_args.algorithm == "BBBB" || t_args.separation == "CVCCG");
                    if (convert_globally) {
                        for (const auto& var : uncertainty_set.vars()) {
                            if (uncertainty_set.get_var_type(var) == Continuous) {
                                robust_description->set_uncertainty_var_type(var, Binary);
                            }
                        }
                    }
                    std::cout << (convert_globally ? "-- Using binary uncertainty: "
                                                  : "-- Certified zero-one hull: ")
                              << detection.reason << '.' << std::endl;
                } else {
                    std::cout << "-- Binary-vertex detection: " << detection.reason << '.' << std::endl;
                }
            }
        }
    }

    RobustMethodManager robust_method_manager(t_args);

    if (model && robust_description) {
        robust_method_manager.set_problem(*model, *robust_description, bilevel_description,
                                          certified_zero_one_polytope);
    }

    if (t_args.sub_command == Show) {
        if (model && robust_description) {
            const auto& stage = robust_method_manager.stage_analysis();
            const auto& uncertainty = robust_method_manager.uncertainty_analysis();
            const bool objective_uncertainty = !robust_description->uncertain_obj().empty();
            std::cout << "-- Stages: " << (stage.has_second_stage ? "two" : "one")
                      << "; recourse: " << (stage.second_stage.has_binary || stage.second_stage.has_general_integer ? "integer" : "continuous")
                      << "; uncertainty: " << (uncertainty.has_continuous ? "continuous " : "")
                      << (uncertainty.has_binary ? "binary " : "")
                      << (uncertainty.has_general_integer ? "general-integer" : "") << ".\n";
            std::cout << "-- Structure: " << (uncertainty.has_decision_dependence ? "decision-dependent" : "decision-independent")
                      << ", " << (uncertainty.has_rhs_uncertainty ? "RHS " : "")
                      << (uncertainty.has_matrix_uncertainty ? "matrix " : "")
                      << (objective_uncertainty ? "objective " : "") << "uncertainty.\n";
            std::cout << "-- Continuous relaxation is the binary uncertainty hull: "
                      << (uncertainty.is_zero_one_polytope ? "certified" : "not certified") << ".\n";
            std::cout << "-- CCG, SICG, Benders: "
                      << (objective_uncertainty ? "unavailable with objective uncertainty"
                                                : "objective structure supported") << ".\n";
            std::cout << "-- External bilevel engines: BEERS "
                      << (Bilevel::Beers::is_available() ? "available" : "unavailable")
                      << ", MibS " << (Optimizers::Bilevel::MibS::is_available() ? "available" : "unavailable")
                      << ".\n";
            const bool recourse_continuous = !stage.second_stage.has_binary && !stage.second_stage.has_general_integer;
            const bool uncertainty_binary = !uncertainty.has_general_integer &&
                ((uncertainty.has_binary && !uncertainty.has_continuous) || uncertainty.is_zero_one_polytope);
            const bool uncertainty_continuous = !uncertainty.has_general_integer &&
                ((!uncertainty.has_binary) || uncertainty.is_zero_one_polytope);
            const bool independent = !uncertainty.has_decision_dependence;
            const auto candidate = [&](const std::string& t_name, bool t_structure) {
                std::cout << "-- " << t_name << ": "
                          << (objective_uncertainty ? "unavailable as a CCG separation with objective uncertainty"
                              : t_structure ? "structure matches; check solver and bound requirements"
                                            : "structure does not match") << ".\n";
            };
            candidate("KKT-NLP, KKT-SOS1, KKT-BigM, SD-NLP", stage.has_second_stage && recourse_continuous && independent);
            candidate("D-NLP", stage.has_second_stage && recourse_continuous && independent);
            candidate("SD-MILP", stage.has_second_stage && recourse_continuous && uncertainty_binary && independent);
            candidate("D-MILP", stage.has_second_stage && recourse_continuous &&
                      (uncertainty_binary || uncertainty.is_zero_one_polytope) && independent);
            candidate("D-KKT-NLP, D-KKT-SOS1, D-KKT-BigM, D-SD-NLP, D-BEERS",
                      stage.has_second_stage && recourse_continuous && uncertainty_continuous && independent);
            candidate("BEERS", stage.has_second_stage && recourse_continuous && uncertainty_continuous && independent);
            candidate("MibS", stage.has_second_stage && (uncertainty.has_binary || uncertainty.has_general_integer) && independent);
            candidate("ALD, ALD/L, ALD/D, ALD-BigM, ALD-D",
                      stage.has_second_stage && uncertainty_binary && independent);
            candidate("ALD/S-D, ALD/L-D, ALD/D-D",
                      stage.has_second_stage && recourse_continuous && uncertainty_binary && independent);
            candidate("CVCCG", stage.has_second_stage && independent && !uncertainty.has_matrix_uncertainty &&
                                 !stage.first_stage.has_continuous);
            if (!t_args.algorithm.empty()) {
                std::cout << "-- Selected: " << t_args.algorithm;
                if (!t_args.separation.empty()) { std::cout << " / " << t_args.separation; }
                std::cout << " / " << t_args.separation_type;
                if (!t_args.bound_provider.empty()) { std::cout << " / bounds=" << t_args.bound_provider; }
                if (t_args.heuristic != "off") { std::cout << " / heuristic=" << t_args.heuristic; }
                if (!t_args.pooled_separation.empty()) { std::cout << " / pooled=" << t_args.pooled_separation; }
                if (!t_args.cut_selection.empty()) { std::cout << " / cut-selection=" << t_args.cut_selection; }
                if (!t_args.pool_expansion.empty()) { std::cout << " / pool-expansion=" << t_args.pool_expansion; }
                if (!t_args.mountain_climbing.empty()) { std::cout << " / mountain-climbing=" << t_args.mountain_climbing; }
                if (!t_args.intermediate_scenarios.empty()) { std::cout << " / intermediate-scenarios=" << t_args.intermediate_scenarios; }
                if (!t_args.intermediate_cuts.empty()) { std::cout << " / intermediate-cuts=" << t_args.intermediate_cuts; }
                if (t_args.separation == "ALD") { std::cout << " / verification=" << t_args.verification; }
                if (t_args.separation == "ALD/L") { std::cout << " / verification=lazy"; }
                if (t_args.separation == "ALD/D") { std::cout << " / verification=deferred"; }
                if (t_args.separation == "ALD/S-D") { std::cout << " / verification=systematic / direct-dualization"; }
                if (t_args.separation == "ALD/L-D") { std::cout << " / verification=lazy / direct-dualization"; }
                if (t_args.separation == "ALD/D-D") { std::cout << " / verification=deferred / direct-dualization"; }
                if (t_args.inexact == "on") { std::cout << " / inexact=on"; }
                if (t_args.complete_recourse) { std::cout << " / complete-recourse=asserted"; }
                if (t_args.zero_one_polytope) { std::cout << " / zero-one-hull=asserted"; }
                std::cout << ".\n";
                if (t_args.separation.find("KKT-BigM") != std::string::npos &&
                    !(t_args.separation == "KKT-BigM" && t_args.separation_type == "unified" &&
                      stage.second_stage.all_bounded)) {
                    std::cout << "-- Selected requirement: certified KKT bounds from --bound-provider.\n";
                }
                if ((t_args.separation.find("D-MILP") != std::string::npos &&
                     t_args.separation_type != "unified" && t_args.separation_type != "feasibility") ||
                    (t_args.separation.find("SD-MILP") != std::string::npos &&
                     t_args.separation_type != "unified")) {
                    std::cout << "-- Selected requirement: certified dual bounds for optimality separation.\n";
                }
                if (t_args.separation == "ALD-BigM") {
                    std::cout << "-- Selected requirement: a certified exact numerical ALD penalty.\n";
                }
                if (t_args.separation == "ALD-D") {
                    std::cout << "-- Selected requirement: a certified exact penalty, supplied or structurally deduced.\n";
                }
            } else if (!stage.has_second_stage) {
                std::cout << "-- Default algorithm: CG-Indicator.\n";
            }
        }
        std::cout << "-- Algorithms: Benders, CCG, SICG, BBBB, CG-Indicator, Convexification.\n"
                  << "-- Separation: KKT-NLP, KKT-SOS1, KKT-BigM, SD-NLP, SD-MILP,"
                     " D-NLP, D-MILP, D-KKT-NLP, D-KKT-SOS1, D-KKT-BigM, D-SD-NLP, D-BEERS,"
                     " BEERS, MibS, ALD, ALD/L, ALD/D, ALD-BigM, ALD-D, ALD/S-D, ALD/L-D, ALD/D-D,"
                     " CVCCG; BBBB: CG, DW, or CVCCG.\n";
        exit(0);
    }

    if (t_args.sub_command == List) {
        std::cout << "-- Algorithms: Benders, CCG, SICG, BBBB, CG-Indicator, Convexification.\n"
                  << "-- Separation: KKT-NLP, KKT-SOS1, KKT-BigM, SD-NLP, SD-MILP,"
                     " D-NLP, D-MILP, D-KKT-NLP, D-KKT-SOS1, D-KKT-BigM, D-SD-NLP, D-BEERS,"
                     " BEERS, MibS, ALD, ALD/L, ALD/D, ALD-BigM, ALD-D, ALD/S-D, ALD/L-D, ALD/D-D,"
                     " CVCCG; BBBB: CG, DW, or CVCCG.\n";
        exit(0);
    }

    if (!model || !robust_description) {
        std::cerr << "No robust model was given (please, provide at least: .lp/.mps, --par and --unc)." << std::endl;
        exit(1);
    }

    if (t_args.sub_command == Solve) {

        robust_method_manager.set_optimizer(*model);

        // Set Parameters
        model->optimizer().set_param_logs(!t_args.mute);
        model->optimizer().set_param_time_limit(t_args.time_limit);

        // Set Tolerances
        if (t_args.tol_feasibility >= 0.) { model->optimizer().set_tol_feasibility(t_args.tol_feasibility); }

        model->optimize();

        report_standard_output(*model, t_args);
        save_primal_output(*model, t_args);
        exit(0);
    }

    std::cerr << "Nothing to do with sub-command " << t_args.sub_command << "." << std::endl;
    exit(1);

}

#endif //IDOL_SOLVE_ROBUST_H
