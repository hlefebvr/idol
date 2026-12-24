//
// Created by Henri on 04/06/2026.
//
#include <cmath>
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/Optimizers_MaxMinRelaxation.h"
#include "idol/robust/optimizers/critical-value-column-and-constraint-generation/Optimizers_CriticalValueColumnAndConstraintGeneration.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/general/optimizers/NestedOptimizer.h"

idol::Optimizers::Robust::MaxMinRelaxation::MaxMinRelaxation(const Model& t_model,
                                                             const idol::Robust::Description& t_description,
                                                             const idol::Bilevel::Description& t_bilevel_description,
                                                             const OptimizerFactory& t_node_optimizer,
                                                             const std::list<PrimalPoint>& t_initial_scenarios)
        : Algorithm(t_model),
          m_description(t_description),
          m_bilevel_description(t_bilevel_description),
          m_node_optimizer_factory(t_node_optimizer.clone()),
          m_initial_scenarios(t_initial_scenarios) {

    for (const auto& var : t_model.vars()) {
        if (!t_bilevel_description.is_upper(var)) {
            continue;
        }
        if (t_model.get_var_type(var) == Continuous) {
            throw Exception("The max-min relaxation requires integer first-stage variables; " + var.name() + " is continuous.");
        }
        m_first_stage_variables.emplace_back(var);
        m_root_bounds.emplace_back(t_model.get_var_lb(var), t_model.get_var_ub(var));
    }

}

idol::Optimizers::Robust::MaxMinRelaxation::Formulation::Formulation(Model&& t_model, idol::Robust::Description&& t_description)
    : model(std::move(t_model)), description(std::move(t_description)) {

}

void idol::Optimizers::Robust::MaxMinRelaxation::throw_unsupported_edit() const {
    throw Exception("The max-min relaxation only supports changes of the bounds of the first-stage variables.");
}

void idol::Optimizers::Robust::MaxMinRelaxation::hook_optimize() {

    m_first_stage_cuts.clear();
    m_branching_point = PrimalPoint();

    // The node is given by the bounds of the first-stage variables. The formulation and the node optimizer are kept
    // between nodes, so that the scenarios it generated are reused in the nodes that contain them. It is built on the
    // bounds of the root node, whatever the first node solved (e.g., by a thread of a parallel branch-and-bound), and
    // restricted to each node: the node optimizer may derive values from the bounds it was built on (e.g., big-M
    // values), which must remain valid in every node.
    auto* node_optimizer = m_formulation ? dynamic_cast<CutGenerationInterface*>(&m_formulation->model.optimizer()) : nullptr;
    if (!node_optimizer || !m_node_optimizer_has_solved) {
        build_formulation(m_node_optimizer_is_cut_generation.value_or(true));
        node_optimizer = dynamic_cast<CutGenerationInterface*>(&m_formulation->model.optimizer());
        if (!m_node_optimizer_is_cut_generation) {
            m_node_optimizer_is_cut_generation = node_optimizer != nullptr;
            if (!node_optimizer && !has_root_bounds()) { build_formulation(false); } // rebuilt at each node, with its bounds
        }
        m_node_optimizer_has_solved = false;
    }
    if (node_optimizer) {
        for (const auto& var : m_first_stage_variables) {
            node_optimizer->set_uncertainty_var_bounds(var, parent().get_var_lb(var), parent().get_var_ub(var));
        }
    }

    auto& model = m_formulation->model;
    auto& optimizer = model.optimizer();
    inherit_reformulation_parameters(*this, optimizer);
    // The reformulation minimizes minus the max-min value: the stops are negated (a node is pruned when its bound
    // reaches the best bound stop, i.e., when the reformulation finds a value below minus this stop).
    optimizer.set_param_best_obj_stop(-get_param_best_bound_stop());
    optimizer.set_param_best_bound_stop(-get_param_best_obj_stop());
    with_nested_resource_limits(*this, optimizer, [&] { model.optimize(); });
    m_node_optimizer_has_solved = true;

    // The reformulation minimizes minus the max-min value.
    const auto status = model.get_status();

    if (status == Unbounded) {
        // The max-min value is +infinity: some scenario has no deterministic point in the node.
        set_status(Infeasible);
        set_reason(model.get_reason());
        set_best_bound(Inf);
        set_best_obj(Inf);
        return;
    }

    if (status == Infeasible) {
        throw Exception("The uncertainty set is empty.");
    }

    set_status(status);
    set_reason(model.get_reason());
    set_best_bound(-model.get_best_obj());
    set_best_obj(-model.get_best_bound());

    if (status == Optimal || status == Feasible) {
        save_first_stage_cuts();
    }

    // An inexact node optimizer gives valid values but no bound, which is only needed when the cuts agree on the
    // first-stage decisions: the node is then valid for the branching rules, with this bound as its value.
    auto* solved = dynamic_cast<CutGenerationInterface*>(&optimizer);
    if (solved && !solved->is_exact() && (status == Optimal || status == Feasible) && do_cuts_agree()) {
        solved->require_exact(true);
        try { hook_optimize(); } catch (...) { solved->require_exact(false); throw; }
        solved->require_exact(false);
    }

}

bool idol::Optimizers::Robust::MaxMinRelaxation::do_cuts_agree() const {
    for (const auto& cut : m_first_stage_cuts) {
        for (const auto& var : m_first_stage_variables) {
            if (std::abs(cut.scenario.get(var) - m_first_stage_cuts.front().scenario.get(var)) > get_tol_integer()) {
                return false;
            }
        }
    }
    return true;
}

void idol::Optimizers::Robust::MaxMinRelaxation::save_first_stage_cuts() {

    const auto& optimizer = m_formulation->model.optimizer();
    const auto* node_optimizer = dynamic_cast<const CutGenerationInterface*>(&optimizer);

    std::vector<CutGenerationInterface::ActiveCut> cuts;
    if (node_optimizer) {
        cuts = node_optimizer->active_cuts();
    }

    if (cuts.empty()) {
        for (const auto& var : m_first_stage_variables) {
            m_branching_point.set(var, m_formulation->model.get_var_primal(var));
        }
        return;
    }

    // Weights: the duals of the cuts if all are available (they form a convex combination), the average otherwise.
    bool has_duals = true;
    for (const auto& cut : cuts) {
        has_duals = has_duals && cut.dual.has_value();
    }

    std::vector<double> weights;
    double sum = 0.;
    for (const auto& cut : cuts) {
        weights.push_back(has_duals ? std::abs(*cut.dual) : 1.);
        sum += weights.back();
    }
    if (sum <= 0.) {
        throw Exception("The cuts of the node optimizer have no positive weight.");
    }

    for (const auto& var : m_first_stage_variables) {
        double value = 0.;
        for (unsigned int k = 0; k < cuts.size(); ++k) {
            value += weights[k] / sum * cuts[k].scenario.get(var);
        }
        m_branching_point.set(var, value);
    }

    for (auto& cut : cuts) {
        PrimalPoint first_stage;
        for (const auto& var : m_first_stage_variables) {
            first_stage.set(var, cut.scenario.get(var));
        }
        m_first_stage_cuts.push_back({ std::move(first_stage), cut.dual });
    }

}

double idol::Optimizers::Robust::MaxMinRelaxation::get_var_primal(const Var& t_var) const {
    if (!m_bilevel_description.is_upper(t_var)) {
        throw Exception("The max-min relaxation gives no value to the recourse variable " + t_var.name() + ", which depends on the uncertainty.");
    }
    return m_branching_point.get(t_var);
}

std::optional<std::vector<unsigned int>> idol::Optimizers::Robust::MaxMinRelaxation::compute_iis_of_cuts(double t_time_limit) const {
    if (!m_formulation) {
        return std::nullopt;
    }
    const auto* node_optimizer = dynamic_cast<const CutGenerationInterface*>(&m_formulation->model.optimizer());
    if (!node_optimizer) {
        return std::nullopt;
    }
    return node_optimizer->compute_iis_of_cuts(t_time_limit);
}

idol::PrimalPoint idol::Optimizers::Robust::MaxMinRelaxation::worst_case_scenario() const {
    if (!m_formulation) {
        throw Exception("Not available.");
    }
    PrimalPoint result;
    for (const auto& var : m_description.uncertainty_set().vars()) {
        if (m_formulation->model.has(var)) {
            result.set(var, m_formulation->model.get_var_primal(var));
        }
    }
    return result;
}

double idol::Optimizers::Robust::MaxMinRelaxation::get_var_reduced_cost(const Var& t_var) const {
    throw Exception("The max-min relaxation does not provide reduced costs.");
}

double idol::Optimizers::Robust::MaxMinRelaxation::get_var_ray(const Var& t_var) const {
    throw Exception("The max-min relaxation does not provide rays.");
}

double idol::Optimizers::Robust::MaxMinRelaxation::get_ctr_dual(const Ctr& t_ctr) const {
    throw Exception("The max-min relaxation does not provide dual values.");
}

double idol::Optimizers::Robust::MaxMinRelaxation::get_ctr_farkas(const Ctr& t_ctr) const {
    throw Exception("The max-min relaxation does not provide Farkas certificates.");
}

unsigned int idol::Optimizers::Robust::MaxMinRelaxation::get_n_solutions() const {
    const auto status = get_status();
    return status == Optimal || status == Feasible ? 1 : 0;
}

unsigned int idol::Optimizers::Robust::MaxMinRelaxation::get_solution_index() const {
    return 0;
}

void idol::Optimizers::Robust::MaxMinRelaxation::set_solution_index(unsigned int t_index) {
    if (t_index != 0) {
        throw Exception("The max-min relaxation has at most one solution.");
    }
}

void idol::Optimizers::Robust::MaxMinRelaxation::write(const std::string& t_name) {
    throw Exception("The max-min relaxation cannot be written to a file.");
}

bool idol::Optimizers::Robust::MaxMinRelaxation::has_root_bounds() const {
    auto bounds = m_root_bounds.begin();
    for (const auto& var : m_first_stage_variables) {
        if (parent().get_var_lb(var) != bounds->first || parent().get_var_ub(var) != bounds->second) { return false; }
        ++bounds;
    }
    return true;
}

void idol::Optimizers::Robust::MaxMinRelaxation::build_formulation(bool t_with_root_bounds) {

    if (m_description.uncertain_mat_coeffs().size() > 0) {
        throw Exception("The max-min relaxation does not support uncertain matrix coefficients.");
    }

    const auto& original_model = parent();
    const auto& original_uncertainty_set = m_description.uncertainty_set();

    Model hpr = m_description.uncertainty_set().copy();
    hpr.unuse();

    Model uncertainty_set = original_model.copy();
    uncertainty_set.unuse();
    uncertainty_set.set_obj_expr(0.);

    // The hull of the root bounds and of the current ones, in case the bounds of the model were widened since.
    if (t_with_root_bounds) {
        auto bounds = m_root_bounds.begin();
        for (const auto& var : m_first_stage_variables) {
            bounds->first = std::min(bounds->first, original_model.get_var_lb(var));
            bounds->second = std::max(bounds->second, original_model.get_var_ub(var));
            uncertainty_set.set_var_lb(var, bounds->first);
            uncertainty_set.set_var_ub(var, bounds->second);
            ++bounds;
        }
    }

    // Add all original uncertain parameters (in case of constraint uncertainty)
    for (const auto& unc_var : original_uncertainty_set.vars()) {
        const double lb = original_uncertainty_set.get_var_lb(unc_var);
        const double ub = original_uncertainty_set.get_var_ub(unc_var);
        const auto type = original_uncertainty_set.get_var_type(unc_var);
        uncertainty_set.add(unc_var, TempVar(lb, ub, type, 0, LinExpr<Ctr>()));
    }

    // Add decision-dependent uncertainty set
    for (const auto& [ctr, unc_coeff] : m_description.uncertain_rhs()) {
        uncertainty_set.set_ctr_row(ctr, uncertainty_set.get_ctr_row(ctr) - unc_coeff);
    }

    // Remove original uncertain parameters if not used
    for (const auto& unc_var : original_uncertainty_set.vars()) {
        if (uncertainty_set.get_var_column(unc_var).empty()) {
            uncertainty_set.remove(unc_var);
        }
    }

    if (!m_initial_scenarios.empty()) {

        if (get_param_logs()) {
            std::cout << "Adding " << m_initial_scenarios.size() << " initial scenarios..." << std::endl;
        }

        unsigned int k = 0;
        for (const auto& scenario : m_initial_scenarios) {

            std::vector<std::optional<Var>> vars;
            vars.resize(original_model.vars().size());

            for (const auto& var : original_model.vars()) {
                if (m_bilevel_description.is_upper(var)) {
                    continue;
                }
                const double lb = original_model.get_var_lb(var);
                const double ub = original_model.get_var_ub(var);
                const auto type = original_model.get_var_type(var);
                const auto copy = uncertainty_set.add_var(lb, ub, type, 0, var.name() + "_" + std::to_string(k));
                vars[original_model.get_var_index(var)] = copy;
            }

            for (const auto& ctr : original_model.ctrs()) {
                const auto& row = original_model.get_ctr_row(ctr);
                const auto rhs = original_model.get_ctr_rhs(ctr);
                const auto type = original_model.get_ctr_type(ctr);

                LinExpr copied_row;
                for (const auto& [var, coeff] : row) {
                    const auto index = original_model.get_var_index(var);
                    copied_row += coeff * vars.at(index).value_or(var);
                }

                uncertainty_set.add_ctr(TempCtr(std::move(copied_row), type, rhs + evaluate(m_description.uncertain_rhs(ctr), scenario)), ctr.name() + "_" + std::to_string(k));
            }

            LinExpr copied_obj;
            for (const auto& [var, coeff] : original_model.get_obj_expr().affine().linear()) {
                const auto index = original_model.get_var_index(var);
                copied_obj += coeff * vars.at(index).value_or(var);
            }
            uncertainty_set.add_ctr(original_model.get_obj_expr().affine().linear() >= copied_obj, "obj_" + std::to_string(k));

            ++k;
        }

    }

    idol::Robust::Description description(uncertainty_set);
    const auto one = hpr.add_var(1, 1, Continuous, -original_model.get_obj_expr().affine().constant(), "__one");
    description.set_uncertain_obj(one, -original_model.get_obj_expr().affine().linear());

    for (const auto& [var, unc_coeff] : m_description.uncertain_obj()) {
        for (const auto& [unc_var, coeff] : unc_coeff) {
            assert(hpr.has(unc_var));
            description.set_uncertain_obj(unc_var, description.uncertain_obj(unc_var) - coeff * var);
        }
    }
    //std::cout << idol::Robust::Description::View(original_model, m_description) << std::endl;
    //std::cout << idol::Robust::Description::View(hpr, description) << std::endl;

    m_formulation = std::make_unique<Formulation>(std::move(hpr), std::move(description));

    std::unique_ptr<OptimizerFactory> node_optimizer(m_node_optimizer_factory->clone());
    node_optimizer->as<idol::Robust::OptimizerInterface>().set_robust_description(m_formulation->description);
    m_formulation->model.use(*node_optimizer);
    SharesInformation::give_if_supported(m_formulation->model.optimizer(), m_shared_information);

    // A node optimizer may reuse its generated scenarios in the nodes that contain their first-stage decisions.
    if (auto* cvccg = dynamic_cast<Optimizers::Robust::CriticalValueColumnAndConstraintGeneration*>(&m_formulation->model.optimizer())) {
        cvccg->declare_branching_on_unc_vars(m_first_stage_variables);
    }
}

