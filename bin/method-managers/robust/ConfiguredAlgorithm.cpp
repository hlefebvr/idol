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

std::span<const RobustMethods::SeparationSpec> RobustMethods::separations() {
    using U = UncertaintyKind;
    using T = SeparationType;
    static constexpr SeparationSpec methods[] = {
        { "KKT-NLP", T::KKT_NLP, U::Any, true, false, true },
        { "KKT-SOS1", T::KKT_SOS1, U::Any, true, true },
        { "KKT-BigM", T::KKT_BigM, U::Any },
        { "SD-NLP", T::SD_NLP, U::Any, true, false, true },
        { "SD-MILP", T::SD_MILP, U::Binary },
        { "D-NLP", T::D_NLP, U::Any, true, false, false, true },
        { "D-MILP", T::D_MILP, U::Binary },
        { "D-KKT-NLP", T::D_KKT_NLP, U::Continuous, true, false, true },
        { "D-KKT-SOS1", T::D_KKT_SOS1, U::Continuous, true, true },
        { "D-KKT-BigM", T::D_KKT_BigM, U::Continuous },
        { "D-SD-NLP", T::D_SD_NLP, U::Continuous, true, false, true },
        { "D-BEERS", T::D_BEERS, U::Continuous },
        { "BEERS", T::BEERS, U::Continuous },
        { "MibS", T::MibS, U::Integer, false },
        { "ALD", T::ALD, U::Binary, false, true },
        { "ALD/L", T::ALD_L, U::Binary, false, true },
        { "ALD/D", T::ALD_D, U::Binary, false, true },
        { "ALD-BigM", T::ALD_BigM, U::Binary, false },
        { "ALD-D", T::ALD_Direct, U::Binary },
        { "ALD/S-D", T::ALD_S_D, U::Binary, true, true },
        { "ALD/L-D", T::ALD_L_D, U::Binary, true, true },
        { "ALD/D-D", T::ALD_D_D, U::Binary, true, true },
        { "CVCCG", T::CVCCG, U::Integer, false }
    };
    return methods;
}

const RobustMethods::SeparationSpec& RobustMethods::separation(std::string_view t_name) {
    for (const auto& spec : separations()) {
        if (spec.name == t_name) { return spec; }
    }
    throw idol::Exception("Unknown separation formulation: " + std::string(t_name));
}

bool RobustMethods::separation_requires(std::string_view t_names, UncertaintyKind t_kind) {
    if (t_names.empty()) { return false; }
    const auto comma = t_names.find(',');
    for (const auto& spec : separations()) {
        if (spec.name == t_names.substr(0, comma) && spec.uncertainty == t_kind) { return true; }
    }
    return comma != std::string_view::npos && separation_requires(t_names.substr(comma + 1), t_kind);
}

void RobustMethods::print_separations(const RobustMethodManager& t_manager) {
    std::cout << "-- Separation formulations:\n";
    const auto& stage = t_manager.stage_analysis();
    const auto& uncertainty = t_manager.uncertainty_analysis();
    for (const auto& spec : separations()) {
        std::cout << "--   " << spec.name;
        if (t_manager.has_problem()) {
            const bool binary = uncertainty.has_binary && !uncertainty.has_continuous && !uncertainty.has_general_integer;
            const bool continuous = !uncertainty.has_binary && !uncertainty.has_general_integer;
            const bool integer = (uncertainty.has_binary || uncertainty.has_general_integer) && !uncertainty.has_continuous;
            const bool compatible_uncertainty = spec.uncertainty == UncertaintyKind::Any ||
                (spec.uncertainty == UncertaintyKind::Binary && (binary || uncertainty.is_zero_one_polytope)) ||
                (spec.uncertainty == UncertaintyKind::Continuous && (continuous || uncertainty.is_zero_one_polytope)) ||
                (spec.uncertainty == UncertaintyKind::Integer && (integer || uncertainty.is_zero_one_polytope));
            const bool continuous_recourse = !stage.second_stage.has_binary && !stage.second_stage.has_general_integer;
            const bool compatible_recourse = !spec.continuous_recourse || continuous_recourse;
            const bool cvccg_structure = spec.type != SeparationType::CVCCG ||
                (!uncertainty.has_matrix_uncertainty && !stage.first_stage.has_continuous);
            const bool compatible = stage.has_second_stage && compatible_recourse && compatible_uncertainty && cvccg_structure &&
                !uncertainty.has_decision_dependence && t_manager.robust_description().uncertain_obj().empty();
            std::cout << ": " << (compatible ? "structure matches" : "structure does not match");
        }
        std::cout << ".\n";
    }
}

std::string RobustMethods::ComposedAlgorithm::description() const {
    if (m_name == "CCG") { return "Column-and-constraint generation with a configurable separation oracle."; }
    return "Benders cut generation with configurable pooled separation and an exact oracle.";
}

std::vector<RobustMethod::Conditions> RobustMethods::ComposedAlgorithm::conditions() {
    Conditions result;
    result.requires_two_stage_problem = true;
    result.requires_decision_independent_uncertainty_set = true;
    result.requires_no_objective_uncertainty = true;
    result.requires_continuous_second_stage = m_name != "CCG";
    return { result };
}

void RobustMethods::ComposedAlgorithm::set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const {
    configure_algorithm(t_model, t_manager);
}

namespace {

using T = RobustMethods::SeparationType;

T separation_type(std::string_view t_name) {
    return RobustMethods::separation(t_name).type;
}

bool deferred_ald(T t_type) {
    return t_type == T::ALD || t_type == T::ALD_D || t_type == T::ALD_D_D;
}

idol::Robust::CCG::ViolationNorm violation_norm(const std::string& t_name) {
    return t_name == "linf" ? idol::Robust::CCG::ViolationNorm::LInf : idol::Robust::CCG::ViolationNorm::L1;
}

void require(bool t_condition, const std::string& t_message) {
    if (!t_condition) { throw idol::Exception(t_message); }
}

std::string verification_for(const std::string& t_name, const Arguments& t_args) {
    const auto type = separation_type(t_name);
    if (type == T::ALD_L || type == T::ALD_L_D) { return "lazy"; }
    if (type == T::ALD_D || type == T::ALD_D_D) { return "deferred"; }
    if (type == T::ALD_S_D) { return "systematic"; }
    return t_args.verification;
}

std::optional<idol::VarType> separation_uncertainty_type(const std::string& t_name,
                                                         const RobustMethodManager& t_manager) {
    const auto& uncertainty = t_manager.uncertainty_analysis();
    const bool certified = uncertainty.is_zero_one_polytope;
    const auto kind = RobustMethods::separation(t_name).uncertainty;
    if (kind == RobustMethods::UncertaintyKind::Continuous && uncertainty.has_binary && !uncertainty.has_general_integer) {
        require(certified, t_name + " requires continuous uncertainty or a certified continuous zero-one hull.");
        return idol::Continuous;
    }
    if ((kind == RobustMethods::UncertaintyKind::Binary || kind == RobustMethods::UncertaintyKind::Integer) &&
        uncertainty.has_continuous && !uncertainty.has_general_integer) {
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

    const auto& spec = RobustMethods::separation(t_name);
    const auto method = spec.type;
    MILPAnalysisResult capability;
    capability.has_sos_constraints = spec.sos;
    capability.has_quadratic_constraints = spec.nonlinear_constraints;
    capability.has_quadratic_objective_function = spec.nonlinear_objective;
    const auto sub = MILPMethodManager::get_sub_milp_optimizer(args, false, capability);

    if (method == T::KKT_NLP || method == T::KKT_SOS1 || method == T::KKT_BigM) {
        require(continuous_recourse, "KKT separation requires continuous recourse.");
        auto kkt = idol::Bilevel::KKT();
        kkt.with_single_level_optimizer(*sub);
        if (method == T::KKT_SOS1) { kkt.with_sos1_constraints(true); }
        if (method == T::KKT_BigM) {
            if (!t_intrinsic_bounds) {
                require(!args.bound_provider.empty(), "KKT-BigM requires --bound-provider.");
                const auto bounds = read_bound_provider(args.bound_provider);
                kkt.with_bound_provider(*bounds);
            }
        }
        return std::unique_ptr<idol::OptimizerFactory>(kkt.clone());
    }
    if (method == T::SD_NLP || method == T::SD_MILP) {
        require(continuous_recourse, "Strong-duality separation requires continuous recourse.");
        auto sd = idol::Bilevel::StrongDuality();
        sd.with_single_level_optimizer(*sub);
        if (method == T::SD_MILP) {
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
    if (method == T::D_NLP || method == T::D_MILP || method == T::D_KKT_NLP ||
        method == T::D_KKT_SOS1 || method == T::D_KKT_BigM || method == T::D_SD_NLP ||
        method == T::D_BEERS) {
        require(continuous_recourse, "Dual separation requires continuous recourse.");
        auto dual = idol::Bilevel::MinMax::Dualize();
        dual.with_single_level_optimizer(*sub);
        if (method == T::D_MILP) {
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
        if (method == T::D_BEERS) {
            require(continuous_uncertainty, "D-BEERS requires continuous uncertainty.");
            require(idol::Bilevel::Beers::is_available(), "BEERS is not available.");
            dual.with_uncertainty_optimizer(idol::Bilevel::Beers());
            dual.with_uncertainty_reformulation(
                idol::Bilevel::MinMax::Dualize::UncertaintyReformulation::Bilevel_BEERS);
        }
        if (method == T::D_KKT_NLP || method == T::D_KKT_SOS1 ||
            method == T::D_KKT_BigM || method == T::D_SD_NLP) {
            require(continuous_uncertainty, "D-KKT and D-SD require continuous uncertainty.");
            using Mode = idol::Bilevel::MinMax::Dualize::UncertaintyReformulation;
            const auto mode = method == T::D_KKT_NLP ? Mode::KKT_NLP
                            : method == T::D_KKT_SOS1 ? Mode::KKT_SOS1
                            : method == T::D_KKT_BigM ? Mode::KKT_BigM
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
        if (method == T::D_BEERS || method == T::D_KKT_NLP || method == T::D_KKT_SOS1 ||
            method == T::D_KKT_BigM || method == T::D_SD_NLP) {
            for (const auto& [var, coefficient] : t_manager.robust_description().uncertain_obj()) {
                require(!t_manager.bilevel_description().is_lower(var),
                        "D-KKT, D-SD and D-BEERS require uncertainty-independent recourse objective coefficients.");
            }
        }
        return std::unique_ptr<idol::OptimizerFactory>(dual.clone());
    }
    if (method == T::MibS) {
        require(binary_uncertainty || (uncertainty.has_general_integer && !uncertainty.has_continuous),
                "MibS requires integer uncertainty.");
        require(idol::Optimizers::Bilevel::MibS::is_available(), "MibS is not available in this build.");
        auto mibs = idol::Bilevel::MibS();
        auto checker = MILPMethodManager::get_sub_milp_optimizer(args, false, MILPAnalysisResult(), SolverClass::MILP);
        mibs.with_feasibility_checker(*checker);
        return std::unique_ptr<idol::OptimizerFactory>(mibs.clone());
    }
    if (method == T::BEERS) {
        require(continuous_recourse && continuous_uncertainty, "BEERS requires continuous uncertainty and recourse.");
        for (const auto& [var, coefficient] : t_manager.robust_description().uncertain_obj()) {
            require(!t_manager.bilevel_description().is_lower(var),
                    "BEERS requires uncertainty-independent recourse objective coefficients.");
        }
        require(idol::Bilevel::Beers::is_available(), "BEERS is not available.");
        auto beers = idol::Bilevel::Beers();
        return std::unique_ptr<idol::OptimizerFactory>(beers.clone());
    }
    if (method == T::ALD || method == T::ALD_L || method == T::ALD_D ||
        method == T::ALD_BigM || method == T::ALD_Direct || method == T::ALD_S_D ||
        method == T::ALD_L_D || method == T::ALD_D_D) {
        require(binary_uncertainty, "ALD requires binary uncertainty.");
        const bool direct = method == T::ALD_Direct || method == T::ALD_S_D ||
                            method == T::ALD_L_D || method == T::ALD_D_D;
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
        if (method == T::ALD_BigM) {
            ald.with_exact_penalty(read_certified_exact_penalty(args.bound_provider));
        } else if (method == T::ALD_Direct) {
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
        require(verification_for(t_feasibility, args) != "deferred" || !deferred_ald(separation_type(t_feasibility)),
                "Deferred ALD cannot certify feasibility; select ALD/L or another feasibility oracle.");
        const auto representation = separation_uncertainty_type(t_feasibility, t_manager);
        const bool intrinsic_dual_bounds = separation_type(t_feasibility) == T::D_MILP;
        auto backend = make_separation_optimizer(t_feasibility, t_manager, intrinsic_dual_bounds, representation);
        auto separation = idol::Robust::CCG::FeasibilitySeparation();
        if (intrinsic_dual_bounds) { separation.with_intrinsic_dual_bounds(); }
        if (representation) { separation.with_uncertainty_var_type(*representation); }
        separation.with_bilevel_optimizer(*backend);
        separation.with_bounds_on_slack_variables(t_manager.stage_analysis().second_stage.all_bounded);
        separation.with_integer_slack_variables(separation_type(t_feasibility) == T::MibS);
        if (!args.violation_norm.empty()) { separation.with_violation_norm(violation_norm(args.violation_norm)); }
        if (args.elastic_rows == "linking") {
            separation.with_elastic_linking_rows_only(true);
            if (intrinsic_dual_bounds) {
                require(!args.bound_provider.empty(),
                        "D-MILP with --elastic-rows linking requires --bound-provider for the duals of the other rows.");
                separation.with_rigid_row_dual_bounds(*read_bound_provider(args.bound_provider));
            }
        }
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
        require(deferred_ald(separation_type(t_optimality)),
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
    if (args.json_include == "solution-pool") { ccg.with_iteration_solution_pool(); }
    if (args.algorithm == "SICG" || args.algorithm == "Benders") {
        ccg.with_master_optimizer(*sub);
        ccg.with_initial_scenario_by_maximization(*sub);
        auto cuts = idol::Robust::CCG::BendersCuts();
        cuts.with_optimizer(*sub);
        if (!args.violation_norm.empty()) { cuts.with_violation_norm(violation_norm(args.violation_norm)); }
        if (args.elastic_rows == "linking") { cuts.with_elastic_linking_rows_only(true); }
        ccg.with_scenario_strategy(cuts);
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

    if (args.separation.find(',') == std::string::npos && separation_type(args.separation) == T::CVCCG) {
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
        require(verification_for(args.separation, args) != "deferred" || !deferred_ald(separation_type(args.separation)),
                "Unified separation requires a certified oracle; deferred ALD cannot certify it.");
        require(!t_manager.stage_analysis().second_stage.has_binary &&
                !t_manager.stage_analysis().second_stage.has_general_integer,
                "Unified separation requires continuous recourse.");
        if (use_adm) {
            add_adm(ccg, *sub, t_manager, !args.complete_recourse);
        }
        const auto method = separation_type(args.separation);
        const bool intrinsic_bounds = method == T::D_MILP || method == T::SD_MILP ||
            (method == T::KKT_BigM && t_manager.stage_analysis().has_bounded_second_stage() &&
             args.bound_provider.empty());
        if (intrinsic_bounds && method == T::KKT_BigM && !t_manager.stage_analysis().second_stage.all_bounded) {
            std::cout << "-- KKT big-Ms from deduced second-stage bounds (the model is unchanged)." << std::endl;
        }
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
