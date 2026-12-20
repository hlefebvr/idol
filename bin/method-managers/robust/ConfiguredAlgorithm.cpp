#include "ConfiguredAlgorithm.h"
#include "SICG_Configuration.h"
#include "../../BoundProvider.h"
#include "../milp/MILPMethodManager.h"

#include "idol/bilevel/optimizers/KKT/KKT.h"
#include "idol/bilevel/optimizers/MinMaxAugmentedLagrangian/MinMax_AugmentedLagrangian.h"
#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/bilevel/optimizers/StrongDuality/StrongDuality.h"
#include "idol/bilevel/optimizers/wrappers/Beers/Beers.h"
#include "idol/bilevel/optimizers/wrappers/MibS/MibS.h"
#include "idol/bilevel/optimizers/wrappers/MibS/Optimizers_MibS.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/InexactMaster.h"
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/BendersSeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/ADMSeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/CVCCGSeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/OptimalitySeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/UnifiedSeparation.h"

#include <memory>
#include <stdexcept>

namespace {

void require(bool t_condition, const std::string& t_message) {
    if (!t_condition) { throw idol::Exception(t_message); }
}

std::unique_ptr<idol::OptimizerFactory> make_separation_optimizer(const std::string& t_name,
                                                                  const RobustMethodManager& t_manager) {
    const auto& args = t_manager.args();
    const auto& stage = t_manager.stage_analysis();
    const auto& uncertainty = t_manager.uncertainty_analysis();
    require(stage.has_second_stage, "A separation formulation requires two-stage recourse.");
    require(!uncertainty.has_decision_dependence, "This separation formulation requires independent uncertainty.");

    const bool continuous_recourse = !stage.second_stage.has_binary && !stage.second_stage.has_general_integer;
    const bool binary_uncertainty = uncertainty.has_binary && !uncertainty.has_continuous && !uncertainty.has_general_integer;
    const bool continuous_uncertainty = !uncertainty.has_binary && !uncertainty.has_general_integer;

    MILPAnalysisResult capability;
    capability.has_sos_constraints = t_name == "KKT-SOS1" || t_name == "D-KKT-SOS1" || t_name == "ALD";
    capability.has_quadratic_constraints = t_name == "KKT-NLP" || t_name == "SD-NLP" ||
                                           t_name == "D-KKT-NLP" || t_name == "D-SD-NLP";
    capability.has_quadratic_objective_function = t_name == "D-NLP";
    const auto sub = MILPMethodManager::get_sub_milp_optimizer(args, false, capability);

    if (t_name == "KKT-NLP" || t_name == "KKT-SOS1" || t_name == "KKT-BigM") {
        require(continuous_recourse, "KKT separation requires continuous recourse.");
        auto kkt = idol::Bilevel::KKT();
        kkt.with_single_level_optimizer(*sub);
        if (t_name == "KKT-SOS1") { kkt.with_sos1_constraints(true); }
        if (t_name == "KKT-BigM") {
            require(!args.bound_provider.empty(), "KKT-BigM requires --bound-provider.");
            const auto bounds = read_bound_provider(args.bound_provider);
            kkt.with_bound_provider(*bounds);
        }
        return std::unique_ptr<idol::OptimizerFactory>(kkt.clone());
    }
    if (t_name == "SD-NLP" || t_name == "SD-MILP") {
        require(continuous_recourse, "Strong-duality separation requires continuous recourse.");
        auto sd = idol::Bilevel::StrongDuality();
        sd.with_single_level_optimizer(*sub);
        if (t_name == "SD-MILP") {
            require(binary_uncertainty, "SD-MILP requires binary uncertainty.");
            for (const auto& [var, coefficient] : t_manager.robust_description().uncertain_obj()) {
                require(!t_manager.bilevel_description().is_lower(var),
                        "SD-MILP requires uncertainty-independent recourse objective coefficients.");
            }
            require(!args.bound_provider.empty(), "SD-MILP requires --bound-provider.");
            const auto bounds = read_bound_provider(args.bound_provider);
            sd.with_binary_product_linearization(*bounds);
        }
        return std::unique_ptr<idol::OptimizerFactory>(sd.clone());
    }
    if (t_name == "D-NLP" || t_name == "D-MILP" || t_name == "D-KKT-NLP" ||
        t_name == "D-KKT-SOS1" || t_name == "D-KKT-BigM" || t_name == "D-SD-NLP" ||
        t_name == "D-BEERS") {
        require(continuous_recourse, "Dual separation requires continuous recourse.");
        auto dual = idol::Bilevel::MinMax::Dualize();
        dual.with_single_level_optimizer(*sub);
        if (t_name == "D-MILP") {
            require(binary_uncertainty || (continuous_uncertainty && uncertainty.is_zero_one_polytope),
                    "D-MILP requires binary uncertainty or a certified zero-one polytope.");
            require(!args.bound_provider.empty(), "D-MILP requires --bound-provider.");
            const auto bounds = read_bound_provider(args.bound_provider);
            dual.with_bound_provider(*bounds);
            dual.with_linearization(true);
            if (!binary_uncertainty) {
                std::vector<idol::Var> uncertainty_variables;
                for (const auto& var : t_manager.robust_description().uncertainty_set().vars()) {
                    uncertainty_variables.push_back(var);
                }
                dual.with_binary_leader_conversion(uncertainty_variables);
            }
        } else {
            dual.with_linearization(false);
        }
        if (t_name == "D-BEERS") {
            require(continuous_uncertainty, "D-BEERS requires continuous uncertainty.");
            require(idol::Bilevel::Beers::is_available(), "BEERS is not available.");
            dual.with_uncertainty_optimizer(idol::Bilevel::Beers());
            dual.with_uncertainty_reformulation(
                idol::Bilevel::MinMax::Dualize::UncertaintyReformulation::Bilevel_BEERS);
        }
        if (t_name == "D-KKT-NLP" || t_name == "D-KKT-SOS1" ||
            t_name == "D-KKT-BigM" || t_name == "D-SD-NLP") {
            require(continuous_uncertainty, "D-KKT and D-SD require continuous uncertainty.");
            using Mode = idol::Bilevel::MinMax::Dualize::UncertaintyReformulation;
            const auto mode = t_name == "D-KKT-NLP" ? Mode::KKT_NLP
                            : t_name == "D-KKT-SOS1" ? Mode::KKT_SOS1
                            : t_name == "D-KKT-BigM" ? Mode::KKT_BigM
                            : Mode::StrongDuality_NLP;
            if (mode == Mode::KKT_BigM) {
                require(!args.bound_provider.empty(), "D-KKT-BigM requires --bound-provider.");
                const auto bounds = read_bound_provider(args.bound_provider);
                dual.with_bound_provider(*bounds);
            }
            dual.with_uncertainty_reformulation(mode);
        }
        if (t_name == "D-BEERS" || t_name == "D-KKT-NLP" || t_name == "D-KKT-SOS1" ||
            t_name == "D-KKT-BigM" || t_name == "D-SD-NLP") {
            for (const auto& [var, coefficient] : t_manager.robust_description().uncertain_obj()) {
                require(!t_manager.bilevel_description().is_lower(var),
                        "D-KKT, D-SD and D-BEERS require uncertainty-independent recourse objective coefficients.");
            }
        }
        return std::unique_ptr<idol::OptimizerFactory>(dual.clone());
    }
    if (t_name == "MibS") {
        require((uncertainty.has_binary || uncertainty.has_general_integer) && !uncertainty.has_continuous,
                "MibS requires integer uncertainty.");
        require(idol::Optimizers::Bilevel::MibS::is_available(), "MibS is not available in this build.");
        auto mibs = idol::Bilevel::MibS();
        auto checker = MILPMethodManager::get_sub_milp_optimizer(args, false, MILPAnalysisResult(), SolverClass::MILP);
        mibs.with_feasibility_checker(*checker);
        return std::unique_ptr<idol::OptimizerFactory>(mibs.clone());
    }
    if (t_name == "BEERS") {
        require(continuous_recourse && continuous_uncertainty, "BEERS requires continuous uncertainty and recourse.");
        for (const auto& [var, coefficient] : t_manager.robust_description().uncertain_obj()) {
            require(!t_manager.bilevel_description().is_lower(var),
                    "BEERS requires uncertainty-independent recourse objective coefficients.");
        }
        require(idol::Bilevel::Beers::is_available(), "BEERS is not available.");
        auto beers = idol::Bilevel::Beers();
        return std::unique_ptr<idol::OptimizerFactory>(beers.clone());
    }
    if (t_name == "ALD" || t_name == "ALD-BigM" || t_name == "ALD-D") {
        require(binary_uncertainty, "ALD requires binary uncertainty.");
        if (t_name == "ALD-D") {
            require(continuous_recourse, "ALD-D requires continuous recourse.");
            for (const auto& [var, coefficient] : t_manager.robust_description().uncertain_obj()) {
                require(!t_manager.bilevel_description().is_lower(var),
                        "ALD-D requires uncertainty-independent recourse objective coefficients.");
            }
        }
        auto ald = idol::Bilevel::MinMax::AugmentedLagrangian();
        ald.with_master_optimizer(*sub);
        ald.with_sub_problem_optimizer(*sub);
        ald.with_follower_feasibility_check(false);
        if (t_name == "ALD-BigM" || t_name == "ALD-D") {
            require(args.rho > 0., t_name + " requires a positive, certified exact --rho.");
            ald.with_exact_penalty(args.rho);
        } else {
            ald.with_verification_optimizer(*sub);
            if (args.verification == "deferred") { ald.with_penalty_verification(false); }
        }
        return std::unique_ptr<idol::OptimizerFactory>(ald.clone());
    }
    throw idol::Exception("Unknown or unimplemented separation formulation: " + t_name);
}

void add_sequential(idol::Robust::ColumnAndConstraintGeneration& t_ccg,
                    const RobustMethodManager& t_manager,
                    const std::string& t_feasibility,
                    const std::string& t_optimality) {
    const auto& args = t_manager.args();
    if (!args.complete_recourse) {
        auto backend = make_separation_optimizer(t_feasibility, t_manager);
        auto separation = idol::Robust::CCG::FeasibilitySeparation();
        separation.with_bilevel_optimizer(*backend);
        separation.with_bounds_on_slack_variables(t_manager.stage_analysis().second_stage.all_bounded);
        separation.with_integer_slack_variables(t_feasibility == "MibS");
        if (args.verification != "systematic") { separation.with_lazy_certification(true); }
        t_ccg.add_separation(separation);
    }
    if (args.separation_type == "feasibility") { return; }
    auto backend = make_separation_optimizer(t_optimality, t_manager);
    auto separation = idol::Robust::CCG::OptimalitySeparation();
    separation.with_bilevel_optimizer(*backend);
    if (args.verification == "lazy" || args.heuristic == "adm,first-violated") {
        separation.with_lazy_certification(true);
    }
    if (args.verification == "deferred") {
        require(t_optimality == "ALD", "Deferred verification requires ALD separation.");
        separation.with_deferred_certification(true);
    }
    t_ccg.add_separation(separation);
}

}

void RobustMethods::configure_algorithm(idol::Model& t_model, const RobustMethodManager& t_manager) {
    const auto& args = t_manager.args();
    require(args.algorithm == "CCG" || args.algorithm == "SICG" || args.algorithm == "Benders",
            "Expected --algorithm CCG, SICG, or Benders.");
    require(!args.separation.empty(), "The selected algorithm requires --separation.");
    require(args.heuristic == "off" || args.heuristic == "on" || args.heuristic == "adm,first-violated",
            "--heuristic must be off, on, or adm,first-violated.");
    require(args.heuristic == "off" || args.algorithm == "SICG" || args.algorithm == "CCG",
            "Heuristic separation is available with CCG or SICG.");
    require(args.heuristic != "adm,first-violated" || args.verification != "deferred",
            "First-violated and deferred verification cannot be combined.");
    if (args.algorithm == "SICG" || args.algorithm == "Benders") {
        require(!t_manager.stage_analysis().second_stage.has_binary &&
                !t_manager.stage_analysis().second_stage.has_general_integer,
                "Benders and SICG require continuous recourse.");
    }

    const auto sub = MILPMethodManager::get_sub_milp_optimizer(args);
    auto ccg = idol::Robust::ColumnAndConstraintGeneration(t_manager.robust_description(),
                                                           t_manager.bilevel_description());
    if (args.algorithm == "SICG") {
        configure_sicg_pecs(ccg, *sub, args.heuristic != "off");
    } else if (args.algorithm == "Benders") {
        ccg.with_master_optimizer(*sub);
        ccg.with_initial_scenario_by_maximization(*sub);
        ccg.with_scenario_strategy(idol::Robust::CCG::BendersCuts().with_optimizer(*sub));
        ccg.add_separation(idol::Robust::CCG::BendersSeparation());
    } else {
        ccg.with_master_optimizer(*sub);
        ccg.with_initial_scenario_by_maximization(*sub);
    }
    if (args.inexact == "on") { ccg.with_master_strategy(idol::Robust::CCG::InexactMaster()); }

    if (args.algorithm == "CCG" && args.heuristic != "off") {
        require(args.complete_recourse, "ADM heuristic separation currently requires --complete-recourse.");
        require(!t_manager.stage_analysis().second_stage.has_binary &&
                !t_manager.stage_analysis().second_stage.has_general_integer,
                "ADM heuristic separation requires continuous recourse.");
        for (const auto& [var, coefficient] : t_manager.robust_description().uncertain_obj()) {
            require(!t_manager.bilevel_description().is_lower(var),
                    "ADM heuristic separation requires uncertainty-independent recourse objective coefficients.");
        }
        auto adm = idol::Robust::CCG::ADMSeparation();
        adm.with_sub_problem_optimizer(*sub);
        ccg.add_separation(adm);
    }

    if (args.separation == "CVCCG") {
        require(args.algorithm == "CCG", "CVCCG outer separation is available with CCG.");
        require(args.complete_recourse, "CVCCG outer separation requires --complete-recourse.");
        require(args.separation_type == "sequential" || args.separation_type == "unified",
                "CVCCG provides unified outer separation.");
        auto cvccg = idol::Robust::CCG::CVCCGSeparation();
        cvccg.with_master_optimizer(*sub).with_deterministic_optimizer(*sub);
        ccg.add_separation(cvccg);
    } else if (args.separation == "D-MILP" && args.separation_type == "unified") {
        require(t_manager.uncertainty_analysis().has_binary &&
                !t_manager.uncertainty_analysis().has_continuous &&
                !t_manager.uncertainty_analysis().has_general_integer,
                "Unified D-MILP requires binary uncertainty.");
        require(!t_manager.stage_analysis().second_stage.has_binary &&
                !t_manager.stage_analysis().second_stage.has_general_integer,
                "Unified D-MILP requires continuous recourse.");
        auto unified = idol::Robust::CCG::UnifiedSeparation();
        unified.with_single_level_optimizer(*sub);
        unified.with_binary_uncertainty_set(true);
        ccg.add_separation(unified);
    } else {
        require(args.separation_type == "sequential" || args.separation_type == "optimality" ||
                args.separation_type == "feasibility",
                "This formulation supports sequential, feasibility, or optimality separation.");
        const auto comma = args.separation.find(',');
        const std::string feasibility = comma == std::string::npos ? args.separation : args.separation.substr(0, comma);
        const std::string optimality = comma == std::string::npos ? args.separation : args.separation.substr(comma + 1);
        require(!feasibility.empty() && !optimality.empty() && optimality.find(',') == std::string::npos,
                "--separation expects one formulation or a feasibility,optimality pair.");
        require(args.separation_type != "optimality" || args.complete_recourse,
                "Optimality-only separation requires --complete-recourse.");
        if (args.separation_type == "feasibility") {
            require(!args.complete_recourse, "Feasibility-only separation is redundant with --complete-recourse.");
            require(comma == std::string::npos, "Feasibility-only separation takes one formulation.");
            require(t_manager.robust_description().uncertain_obj().empty(),
                    "Feasibility-only separation requires no objective uncertainty.");
            require(!t_model.get_obj_expr().has_quadratic(),
                    "Feasibility-only separation requires a linear first-stage objective.");
            for (const auto& [var, coefficient] : t_model.get_obj_expr().affine().linear()) {
                require(t_manager.bilevel_description().is_upper(var) || coefficient == 0.,
                        "Feasibility-only separation requires zero second-stage objective coefficients.");
            }
        }
        add_sequential(ccg, t_manager, feasibility, optimality);
    }
    t_model.use(ccg);
}
