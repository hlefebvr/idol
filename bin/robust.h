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

    if (robust_description) {
        const auto& uncertainty_set = robust_description->uncertainty_set();
        bool has_continuous = false;
        for (const auto& var : uncertainty_set.vars()) {
            has_continuous |= uncertainty_set.get_var_type(var) == Continuous;
        }
        if (has_continuous) {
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
                    for (const auto& var : uncertainty_set.vars()) {
                        if (uncertainty_set.get_var_type(var) == Continuous) {
                            robust_description->set_uncertainty_var_type(var, Binary);
                        }
                    }
                    std::cout << "-- Using binary uncertainty: " << detection.reason << '.' << std::endl;
                } else {
                    std::cout << "-- Binary-vertex detection: " << detection.reason << '.' << std::endl;
                }
            }
        }
    }

    RobustMethodManager robust_method_manager(t_args);

    if (model && robust_description) {
        robust_method_manager.set_problem(*model, *robust_description, bilevel_description);
    }

    if (t_args.sub_command == List) {
        robust_method_manager.print_details();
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
