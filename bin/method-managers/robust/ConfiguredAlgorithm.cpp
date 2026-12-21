#include "ConfiguredAlgorithm.h"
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

bool needs_continuous_uncertainty(const std::string& t_name) {
    return t_name == "BEERS" || t_name == "D-BEERS" || t_name == "D-SD-NLP" ||
           t_name.rfind("D-KKT-", 0) == 0;
}

bool needs_binary_uncertainty(const std::string& t_name) {
    return t_name == "D-MILP" || t_name == "SD-MILP" || t_name == "MibS" ||
           t_name == "ALD" || t_name == "ALD/L" || t_name == "ALD/D" ||
           t_name == "ALD-BigM" || t_name == "ALD-D" || t_name == "ALD/S-D" ||
           t_name == "ALD/L-D" || t_name == "ALD/D-D";
}

std::string verification_for(const std::string& t_name, const Arguments& t_args) {
    if (t_name == "ALD/L" || t_name == "ALD/L-D") { return "lazy"; }
    if (t_name == "ALD/D" || t_name == "ALD/D-D") { return "deferred"; }
    if (t_name == "ALD/S-D") { return "systematic"; }
    return t_args.verification;
}

std::optional<idol::VarType> separation_uncertainty_type(const std::string& t_name,
                                                         const RobustMethodManager& t_manager) {
    const auto& uncertainty = t_manager.uncertainty_analysis();
    const bool certified = uncertainty.is_zero_one_polytope;
    if (needs_continuous_uncertainty(t_name) && uncertainty.has_binary && !uncertainty.has_general_integer) {
        require(certified, t_name + " requires continuous uncertainty or a certified continuous zero-one hull.");
        return idol::Continuous;
    }
    if (needs_binary_uncertainty(t_name) && uncertainty.has_continuous && !uncertainty.has_general_integer) {
        require(certified, t_name + " requires binary uncertainty or a certified zero-one polytope.");
        return idol::Binary;
    }
    return std::nullopt;
}

std::unique_ptr<idol::OptimizerFactory> make_separation_optimizer(const std::string& t_name,
                                                                  const RobustMethodManager& t_manager,
                                                                  bool t_intrinsic_bounds = false,
                                                                  std::optional<idol::VarType> t_uncertainty_type = std::nullopt) {
    const auto& args = t_manager.args();
    const auto& stage = t_manager.stage_analysis();
    const auto& uncertainty = t_manager.uncertainty_analysis();
    require(stage.has_second_stage, "A separation formulation requires two-stage recourse.");
    require(!uncertainty.has_decision_dependence, "This separation formulation requires independent uncertainty.");

    const bool continuous_recourse = !stage.second_stage.has_binary && !stage.second_stage.has_general_integer;
    const bool binary_uncertainty = t_uncertainty_type == idol::Binary ||
        (!t_uncertainty_type && uncertainty.has_binary && !uncertainty.has_continuous && !uncertainty.has_general_integer);
    const bool continuous_uncertainty = t_uncertainty_type == idol::Continuous ||
        (!t_uncertainty_type && !uncertainty.has_binary && !uncertainty.has_general_integer);

    MILPAnalysisResult capability;
    capability.has_sos_constraints = t_name == "KKT-SOS1" || t_name == "D-KKT-SOS1" ||
                                     t_name == "ALD" || t_name == "ALD/L" || t_name == "ALD/D" ||
                                     t_name == "ALD/S-D" || t_name == "ALD/L-D" || t_name == "ALD/D-D";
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
            if (!t_intrinsic_bounds) {
                require(!args.bound_provider.empty(), "KKT-BigM requires --bound-provider.");
                const auto bounds = read_bound_provider(args.bound_provider);
                kkt.with_bound_provider(*bounds);
            }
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
            if (!t_intrinsic_bounds) {
                require(!args.bound_provider.empty(), "SD-MILP requires --bound-provider.");
                const auto bounds = read_bound_provider(args.bound_provider);
                sd.with_binary_product_linearization(*bounds);
            }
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
            if (!t_intrinsic_bounds) {
                require(!args.bound_provider.empty(), "D-MILP requires --bound-provider.");
                const auto bounds = read_bound_provider(args.bound_provider);
                dual.with_bound_provider(*bounds);
            }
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
                if (!t_intrinsic_bounds) {
                    require(!args.bound_provider.empty(), "D-KKT-BigM requires --bound-provider.");
                    const auto bounds = read_bound_provider(args.bound_provider);
                    dual.with_bound_provider(*bounds);
                }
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
        require(binary_uncertainty || (uncertainty.has_general_integer && !uncertainty.has_continuous),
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
    if (t_name == "ALD" || t_name == "ALD/L" || t_name == "ALD/D" ||
        t_name == "ALD-BigM" || t_name == "ALD-D" || t_name == "ALD/S-D" ||
        t_name == "ALD/L-D" || t_name == "ALD/D-D") {
        require(binary_uncertainty, "ALD requires binary uncertainty.");
        const bool direct = t_name == "ALD-D" || t_name == "ALD/S-D" ||
                            t_name == "ALD/L-D" || t_name == "ALD/D-D";
        if (direct) {
            require(continuous_recourse, "Direct ALD dualization requires continuous recourse.");
            for (const auto& [var, coefficient] : t_manager.robust_description().uncertain_obj()) {
                require(!t_manager.bilevel_description().is_lower(var),
                        "Direct ALD dualization requires uncertainty-independent recourse objective coefficients.");
            }
        }
        auto ald = idol::Bilevel::MinMax::AugmentedLagrangian();
        ald.with_master_optimizer(*sub);
        ald.with_sub_problem_optimizer(*sub);
        ald.with_follower_feasibility_check(false);
        if (t_name == "ALD-BigM") {
            ald.with_exact_penalty(read_certified_exact_penalty(args.bound_provider));
        } else if (t_name == "ALD-D") {
            if (!args.bound_provider.empty()) {
                ald.with_exact_penalty(read_certified_exact_penalty(args.bound_provider));
            }
        } else {
            ald.with_verification_optimizer(*sub);
            if (verification_for(t_name, args) == "deferred") { ald.with_penalty_verification(false); }
        }
        if (direct) { ald.with_direct_continuous_recourse(); }
        return std::unique_ptr<idol::OptimizerFactory>(ald.clone());
    }
    throw idol::Exception("Unknown or unimplemented separation formulation: " + t_name);
}

void add_adm(idol::Robust::ColumnAndConstraintGeneration& t_ccg,
             const idol::OptimizerFactory& t_sub_optimizer,
             const RobustMethodManager& t_manager, bool t_feasibility_mode) {
    require(!t_manager.stage_analysis().second_stage.has_binary &&
            !t_manager.stage_analysis().second_stage.has_general_integer,
            "ADM heuristic separation requires continuous recourse.");
    auto adm = idol::Robust::CCG::ADMSeparation();
    adm.with_sub_problem_optimizer(t_sub_optimizer).with_feasibility_mode(t_feasibility_mode);
    t_ccg.add_separation(adm);
}

void add_sequential(idol::Robust::ColumnAndConstraintGeneration& t_ccg,
                    const RobustMethodManager& t_manager,
                    const std::string& t_feasibility,
                    const std::string& t_optimality,
                    const idol::OptimizerFactory& t_sub_optimizer) {
    const auto& args = t_manager.args();
    const bool use_adm = args.heuristic == "ADM" || args.heuristic == "ADM,first-violated";
    if (!args.complete_recourse) {
        if (use_adm) { add_adm(t_ccg, t_sub_optimizer, t_manager, true); }
        require(verification_for(t_feasibility, args) != "deferred" ||
                (t_feasibility != "ALD" && t_feasibility != "ALD/D" &&
                 t_feasibility != "ALD/D-D"),
                "Deferred ALD cannot certify feasibility; select ALD/L or another feasibility oracle.");
        const auto representation = separation_uncertainty_type(t_feasibility, t_manager);
        const bool intrinsic_dual_bounds = t_feasibility == "D-MILP";
        auto backend = make_separation_optimizer(t_feasibility, t_manager, intrinsic_dual_bounds, representation);
        auto separation = idol::Robust::CCG::FeasibilitySeparation();
        if (intrinsic_dual_bounds) { separation.with_intrinsic_dual_bounds(); }
        if (representation) { separation.with_uncertainty_var_type(*representation); }
        separation.with_bilevel_optimizer(*backend);
        separation.with_bounds_on_slack_variables(t_manager.stage_analysis().second_stage.all_bounded);
        separation.with_integer_slack_variables(t_feasibility == "MibS");
        if (verification_for(t_feasibility, args) != "systematic") { separation.with_lazy_certification(true); }
        t_ccg.add_separation(separation);
    }
    if (args.separation_type == "feasibility") { return; }
    if (use_adm) { add_adm(t_ccg, t_sub_optimizer, t_manager, false); }
    const auto representation = separation_uncertainty_type(t_optimality, t_manager);
    auto backend = make_separation_optimizer(t_optimality, t_manager, false, representation);
    auto separation = idol::Robust::CCG::OptimalitySeparation();
    if (representation) { separation.with_uncertainty_var_type(*representation); }
    separation.with_bilevel_optimizer(*backend);
    const auto verification = verification_for(t_optimality, args);
    require(verification != "deferred" ||
            (args.heuristic != "first-violated" && args.heuristic != "ADM,first-violated"),
            "First-violated and deferred verification cannot be combined.");
    if (verification == "lazy" || args.heuristic == "first-violated" ||
        args.heuristic == "ADM,first-violated") {
        separation.with_lazy_certification(true);
    }
    if (verification == "deferred") {
        require(t_optimality == "ALD" || t_optimality == "ALD/D" || t_optimality == "ALD/D-D",
                "Deferred verification requires ALD separation.");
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
    require(t_manager.robust_description().uncertain_obj().empty(),
            "CCG, SICG and Benders do not support uncertain objective coefficients.");
    const bool use_adm = args.heuristic == "ADM" || args.heuristic == "ADM,first-violated";
    const bool first_violated = args.heuristic == "first-violated" || args.heuristic == "ADM,first-violated";
    require(args.heuristic == "off" || use_adm || first_violated,
            "--heuristic must be off, ADM, first-violated, or ADM,first-violated.");
    require(!first_violated || args.verification != "deferred",
            "First-violated and deferred verification cannot be combined.");
    if (args.algorithm == "SICG" || args.algorithm == "Benders") {
        require(!t_manager.stage_analysis().second_stage.has_binary &&
                !t_manager.stage_analysis().second_stage.has_general_integer,
                "Benders and SICG require continuous recourse.");
    }

    const auto sub = MILPMethodManager::get_sub_milp_optimizer(args);
    auto ccg = idol::Robust::ColumnAndConstraintGeneration(t_manager.robust_description(),
                                                           t_manager.bilevel_description());
    if (args.algorithm == "SICG" || args.algorithm == "Benders") {
        ccg.with_master_optimizer(*sub);
        ccg.with_initial_scenario_by_maximization(*sub);
        ccg.with_scenario_strategy(idol::Robust::CCG::BendersCuts().with_optimizer(*sub));
        const auto enabled = [](const std::string& t_value, bool t_default) {
            return t_value.empty() ? t_default : t_value == "on";
        };
        const bool pooled = enabled(args.pooled_separation, args.algorithm == "SICG");
        const bool cut_selection = enabled(args.cut_selection, pooled && args.algorithm == "SICG");
        const bool pool_expansion = enabled(args.pool_expansion, pooled && args.algorithm == "SICG");
        const bool mountain_climbing = enabled(args.mountain_climbing, false);
        const bool intermediate_scenarios = enabled(args.intermediate_scenarios, false);
        const bool intermediate_cuts = enabled(args.intermediate_cuts, false);
        require(pooled || (!cut_selection && !pool_expansion && !mountain_climbing &&
                           !intermediate_scenarios && !intermediate_cuts),
                "Pooled-separation options require --pooled-separation on.");
        require(!pool_expansion || cut_selection, "Pool expansion requires cut selection.");
        require(!mountain_climbing || pool_expansion, "Mountain climbing requires pool expansion.");
        require(mountain_climbing || (!intermediate_scenarios && !intermediate_cuts),
                "Intermediate scenarios and cuts require mountain climbing.");
        if (pooled) {
            auto benders = idol::Robust::CCG::BendersSeparation();
            benders.with_cut_selection(cut_selection).with_pool_expansion(pool_expansion)
                   .with_mountain_climbing(mountain_climbing)
                   .with_mountain_climbing_scenarios(intermediate_scenarios)
                   .with_mountain_climbing_cuts(intermediate_cuts);
            ccg.add_separation(benders);
        }
    } else {
        require(args.pooled_separation.empty() && args.cut_selection.empty() && args.pool_expansion.empty() &&
                args.mountain_climbing.empty() && args.intermediate_scenarios.empty() && args.intermediate_cuts.empty(),
                "Pooled Benders separation is available only with Benders or SICG.");
        ccg.with_master_optimizer(*sub);
        ccg.with_initial_scenario_by_maximization(*sub);
    }
    if (args.inexact == "on") { ccg.with_master_strategy(idol::Robust::CCG::InexactMaster()); }

    if (args.separation == "CVCCG") {
        require(args.algorithm == "CCG", "CVCCG outer separation is available with CCG.");
        require(args.complete_recourse, "CVCCG outer separation requires --complete-recourse.");
        require(args.separation_type == "sequential" || args.separation_type == "unified",
                "CVCCG provides unified outer separation.");
        if (use_adm) { add_adm(ccg, *sub, t_manager, false); }
        auto cvccg = idol::Robust::CCG::CVCCGSeparation();
        cvccg.with_master_optimizer(*sub).with_deterministic_optimizer(*sub);
        ccg.add_separation(cvccg);
    } else if (args.separation_type == "unified") {
        require(args.separation.find(',') == std::string::npos,
                "Unified separation takes one formulation; pairs are for sequential separation.");
        require(verification_for(args.separation, args) != "deferred" ||
                (args.separation != "ALD" && args.separation != "ALD/D" &&
                 args.separation != "ALD/D-D"),
                "Unified separation requires a certified oracle; deferred ALD cannot certify it.");
        require(!t_manager.stage_analysis().second_stage.has_binary &&
                !t_manager.stage_analysis().second_stage.has_general_integer,
                "Unified separation requires continuous recourse.");
        if (use_adm) {
            add_adm(ccg, *sub, t_manager, !args.complete_recourse);
        }
        const bool intrinsic_bounds = args.separation == "D-MILP" || args.separation == "SD-MILP" ||
            (args.separation == "KKT-BigM" && t_manager.stage_analysis().second_stage.all_bounded &&
             args.bound_provider.empty());
        const auto representation = separation_uncertainty_type(args.separation, t_manager);
        auto backend = make_separation_optimizer(args.separation, t_manager, intrinsic_bounds, representation);
        auto unified = idol::Robust::CCG::UnifiedSeparation();
        if (representation) { unified.with_uncertainty_var_type(*representation); }
        unified.with_bilevel_optimizer(*backend);
        if (intrinsic_bounds) { unified.with_intrinsic_bounds(); }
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
        add_sequential(ccg, t_manager, feasibility, optimality, *sub);
    }
    t_model.use(ccg);
}
