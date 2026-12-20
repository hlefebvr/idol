//
// Created by Henri on 19/02/2026.
//

#ifndef IDOL_SOLVE_BILEVEL_H
#define IDOL_SOLVE_BILEVEL_H

#include "Arguments.h"
#include "output.h"
#include "idol/bilevel/modeling/read_from_file.h"
#include "idol/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.h"
#include "idol/bilevel/problems/counterfactual/Counterfactual_Instance.h"
#include "method-managers/bilevel/BilevelMethodManager.h"

inline void bilevel(const Arguments& t_args) {

    using namespace idol;

    Env env;
    env.set_param_thread_limit(t_args.n_threads);

    // Read model
    std::optional<Model> model;
    if (!t_args.file.empty()) {
        std::cout << "-- Read main model from " << t_args.file << std::endl;
        model.emplace(Model::read_from_file(env, t_args.file));
    }

    // Read bilevel description
    std::optional<Bilevel::Description> bilevel_description;
    if (!t_args.ce_file.empty()) {
        std::cout << "-- Read CE instance from " << t_args.ce_file << std::endl;
        const auto instance = Problems::Counterfactual::Instance(t_args.ce_file, t_args.file);
        bilevel_description = Bilevel::make_weak_CE_bilevel_model(*model, instance);
    } else if (!t_args.aux_file.empty()) {
        std::cout << "-- Read bilevel description (aux file) from " << t_args.aux_file << std::endl;
        bilevel_description = Bilevel::read_bilevel_description(*model, t_args.aux_file);
    }

    BilevelMethodManager manager(t_args);

    if (model && bilevel_description) {
        manager.set_problem(*model, *bilevel_description);
    }

    if (t_args.sub_command == List) {
        std::cout << "-- Algorithms: KKT-NLP, KKT-SOS1, KKT-BigM, SD-NLP, SD-MILP, BEERS, MibS, PADM.\n";
        return;
    }

    if (t_args.sub_command == Show) {
        if (!model || !bilevel_description) {
            std::cerr << "bilevel show requires a model and --aux (or --ce)." << std::endl;
            exit(1);
        }
        const auto& structure = manager.analysis();
        const auto type = [](const auto& t_stage) {
            return t_stage.has_binary || t_stage.has_general_integer ? "mixed-integer" : "continuous";
        };
        std::cout << "-- Leader: " << type(structure.leader) << "; follower: "
                  << type(structure.follower) << ".\n";
        std::cout << "-- Linking: "
                  << (structure.has_continuous_linking_variables ? "continuous " : "")
                  << (structure.has_binary_linking_variables ? "binary " : "")
                  << (structure.has_general_integer_linking_variables ? "general-integer " : "")
                  << "; coupling constraints: " << (structure.has_coupling_constraints ? "yes" : "no") << ".\n";
        std::cout << "-- Algorithms: KKT-NLP, KKT-SOS1, KKT-BigM, SD-NLP, SD-MILP, BEERS, MibS, PADM.\n"
                  << "-- SD-MILP requires a continuous follower, binary factors in every product,"
                     " and certified bounds; PADM is heuristic.\n";
        const auto applicable = manager.applicable_methods();
        std::cout << "-- Applicable algorithms: ";
        for (size_t i = 0; i < applicable.size(); ++i) {
            if (i > 0) { std::cout << ", "; }
            std::cout << applicable[i]->name();
        }
        std::cout << ".\n";
        if (!t_args.algorithm.empty()) {
            std::cout << "-- Selected algorithm: " << t_args.algorithm << ".\n";
        } else if (!applicable.empty()) {
            std::cout << "-- Default algorithm: " << applicable.front()->name() << ".\n";
        }
        return;
    }

    if (!model || !bilevel_description) {
        std::cerr << "No bilevel model was given (please, provide at least: .lp/.mps and --aux)." << std::endl;
        exit(1);
    }

    if (t_args.sub_command == Solve) {

        const auto optimizer = manager.get_optimizer();

        if (t_args.pessimistic) {
            std::cout << "-- Considering the pessimistic version of the problem." << std::endl;
            model->use(Bilevel::PessimisticAsOptimistic(*bilevel_description) + *optimizer);
        } else {
            std::cout << "-- Considering the optimistic version of the problem." << std::endl;
            model->use(*optimizer);
        }

        // Set Parameters
        model->optimizer().set_param_logs(!t_args.mute);
        model->optimizer().set_param_time_limit(t_args.time_limit);

        // Set Tolerances
        if (t_args.tol_feasibility >= 0.) { model->optimizer().set_tol_feasibility(t_args.tol_feasibility); }

        model->optimize();

        report_standard_output(*model, t_args);
        save_primal_output(*model, t_args);
        return;
    }

    std::cerr << "Nothing to do with sub-command " << t_args.sub_command << "." << std::endl;
    exit(1);

}

#endif //IDOL_SOLVE_BILEVEL_H
