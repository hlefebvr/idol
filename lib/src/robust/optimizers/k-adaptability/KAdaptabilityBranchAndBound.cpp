//
// Created by henri on 22.12.26.
//

#include "idol/robust/optimizers/k-adaptability/KAdaptabilityBranchAndBound.h"
#include "idol/robust/optimizers/k-adaptability/Optimizers_KAdaptabilityBranchAndBound.h"
#include "idol/robust/optimizers/k-adaptability/CplexBranchAndCut.h"
#include "idol/robust/optimizers/k-adaptability/InitialSolution.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/BranchAndBound.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/MostInfeasible.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Cplex.h"

// As the original implementation: a scenario is violated if no policy satisfies its constraints within this tolerance.
static constexpr double s_separation_tolerance = 1e-4;

idol::Robust::KAdaptabilityBranchAndBound::KAdaptabilityBranchAndBound(const Description& t_robust_description,
                                                                       const Bilevel::Description& t_bilevel_description,
                                                                       unsigned int t_n_policies)
    : m_robust_description(t_robust_description),
      m_bilevel_description(t_bilevel_description),
      m_n_policies(t_n_policies) {

}

idol::Robust::KAdaptabilityBranchAndBound::KAdaptabilityBranchAndBound(const KAdaptabilityBranchAndBound& t_src)
    : OptimizerFactoryWithDefaultParameters<KAdaptabilityBranchAndBound>(t_src),
      m_robust_description(t_src.m_robust_description),
      m_bilevel_description(t_src.m_bilevel_description),
      m_n_policies(t_src.m_n_policies),
      m_optimizer(t_src.m_optimizer ? t_src.m_optimizer->clone() : nullptr),
      m_separation_optimizer(t_src.m_separation_optimizer ? t_src.m_separation_optimizer->clone() : nullptr),
      m_branching_rule(t_src.m_branching_rule ? t_src.m_branching_rule->clone() : nullptr),
      m_alternate(t_src.m_alternate),
      m_static_warm_start(t_src.m_static_warm_start),
      m_initial_scenarios(t_src.m_initial_scenarios) {

}

idol::Robust::KAdaptabilityBranchAndBound* idol::Robust::KAdaptabilityBranchAndBound::clone() const {
    return new KAdaptabilityBranchAndBound(*this);
}

idol::Optimizer* idol::Robust::KAdaptabilityBranchAndBound::create(const Model& t_model) const {

    if (!m_optimizer) {
        throw Exception("No optimizer has been given for the K-adaptability formulation.");
    }
    if (!m_separation_optimizer) {
        throw Exception("No optimizer has been given for the K-adaptability separation problems.");
    }

    const auto branching_rule = m_branching_rule ? std::unique_ptr<BranchingRuleFactory<KAdaptability::NodeInfo>>(m_branching_rule->clone())
                                                 : std::make_unique<MostInfeasible::Strategy<KAdaptability::NodeInfo>>();

    return new Optimizers::Robust::KAdaptabilityBranchAndBound(t_model,
                                                               m_robust_description,
                                                               m_bilevel_description,
                                                               m_n_policies,
                                                               *m_optimizer,
                                                               *m_separation_optimizer,
                                                               *branching_rule,
                                                               m_alternate.value_or(true),
                                                               m_static_warm_start.value_or(true),
                                                               m_initial_scenarios);
}

idol::Robust::KAdaptabilityBranchAndBound& idol::Robust::KAdaptabilityBranchAndBound::with_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_optimizer) {
        throw Exception("An optimizer has already been given for the K-adaptability formulation.");
    }
    if (!dynamic_cast<const Cplex*>(&t_optimizer) && !dynamic_cast<const BranchAndBound<KAdaptability::NodeInfo>*>(&t_optimizer)) {
        throw Exception("The K-adaptability formulation is solved by Cplex or by BranchAndBound<Robust::KAdaptability::NodeInfo>.");
    }
    m_optimizer.reset(t_optimizer.clone());
    return *this;
}

idol::Robust::KAdaptabilityBranchAndBound& idol::Robust::KAdaptabilityBranchAndBound::with_separation_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_separation_optimizer) {
        throw Exception("An optimizer has already been given for the K-adaptability separation problems.");
    }
    m_separation_optimizer.reset(t_optimizer.clone());
    return *this;
}

idol::Robust::KAdaptabilityBranchAndBound&
idol::Robust::KAdaptabilityBranchAndBound::with_branching_rule(const BranchingRuleFactory<KAdaptability::NodeInfo>& t_branching_rule) {
    if (m_branching_rule) {
        throw Exception("A branching rule has already been given.");
    }
    m_branching_rule.reset(t_branching_rule.clone());
    return *this;
}

idol::Robust::KAdaptabilityBranchAndBound& idol::Robust::KAdaptabilityBranchAndBound::with_alternating_branching(bool t_value) {
    if (m_alternate) {
        throw Exception("Alternating branching has already been configured.");
    }
    m_alternate = t_value;
    return *this;
}

idol::Robust::KAdaptabilityBranchAndBound& idol::Robust::KAdaptabilityBranchAndBound::with_static_warm_start(bool t_value) {
    if (m_static_warm_start) {
        throw Exception("The static warm start has already been configured.");
    }
    m_static_warm_start = t_value;
    return *this;
}

idol::Robust::KAdaptabilityBranchAndBound& idol::Robust::KAdaptabilityBranchAndBound::add_initial_scenario(PrimalPoint t_scenario) {
    m_initial_scenarios.emplace_back(std::move(t_scenario));
    return *this;
}

idol::Optimizers::Robust::KAdaptabilityBranchAndBound::KAdaptabilityBranchAndBound(const Model& t_parent,
                                                                                   const ::idol::Robust::Description& t_robust_description,
                                                                                   const ::idol::Bilevel::Description& t_bilevel_description,
                                                                                   unsigned int t_n_policies,
                                                                                   const OptimizerFactory& t_optimizer,
                                                                                   const OptimizerFactory& t_separation_optimizer,
                                                                                   const BranchingRuleFactory<::idol::Robust::KAdaptability::NodeInfo>& t_branching_rule,
                                                                                   bool t_alternate,
                                                                                   bool t_static_warm_start,
                                                                                   std::list<PrimalPoint> t_initial_scenarios)
    : Algorithm(t_parent),
      m_robust_description(t_robust_description),
      m_bilevel_description(t_bilevel_description),
      m_n_policies(t_n_policies),
      m_optimizer(t_optimizer.clone()),
      m_separation_optimizer(t_separation_optimizer.clone()),
      m_branching_rule(t_branching_rule.clone()),
      m_alternate(t_alternate),
      m_static_warm_start(t_static_warm_start),
      m_initial_scenarios(std::move(t_initial_scenarios)) {

}

const idol::Robust::KAdaptability::Formulation& idol::Optimizers::Robust::KAdaptabilityBranchAndBound::formulation() const {
    if (!m_formulation) {
        throw Exception("The K-adaptability formulation is not available.");
    }
    return *m_formulation;
}

void idol::Optimizers::Robust::KAdaptabilityBranchAndBound::build_formulation(unsigned int t_n_policies,
                                                                             std::list<PrimalPoint> t_initial_scenarios) {

    m_formulation = std::make_unique<::idol::Robust::KAdaptability::Formulation>(parent(), m_robust_description, m_bilevel_description, t_n_policies);
    m_separation = std::make_unique<::idol::Robust::KAdaptability::Separation>(*m_formulation, *m_separation_optimizer, s_separation_tolerance);

    if (t_initial_scenarios.empty()) {
        t_initial_scenarios.emplace_back(m_separation->any_scenario(get_remaining_time()));
    }

    for (auto& scenario : t_initial_scenarios) {
        m_formulation->add_scenario(0, scenario);
        m_separation->add_to_pool(std::move(scenario));
    }

}

void idol::Optimizers::Robust::KAdaptabilityBranchAndBound::hook_optimize() {

    set_status(Loaded);
    set_reason(NotSpecified);
    set_best_obj(Inf);
    set_best_bound(-Inf);

    if (m_n_policies > 1 && m_static_warm_start && solve_with_static_warm_start()) {
        save_results();
        return;
    }

    build_formulation(m_n_policies, m_initial_scenarios);
    solve({});
    save_results();

}

bool idol::Optimizers::Robust::KAdaptabilityBranchAndBound::solve_with_static_warm_start() {

    build_formulation(1, m_initial_scenarios);
    solve({});

    // Without a static solution, the K-adaptable problem, which may be feasible, is solved from scratch, if time remains.
    if (m_formulation->model().get_n_solutions() == 0) {
        return get_remaining_time() <= 0;
    }

    const auto static_solution = save_primal(m_formulation->model());
    std::pair<PrimalPoint, double> worst_case;
    try {
        worst_case = m_separation->worst_case_scenario(static_solution, get_remaining_time());
    } catch (const ::idol::Robust::KAdaptability::SeparationTimeLimit&) {
        return true;
    }

    // The epigraph is raised by the (tolerated) violation of the worst case, so that the incumbent is feasible.
    const double epigraph = static_solution.get(m_formulation->epigraph()) + std::max(0., worst_case.second);
    const auto static_formulation = std::move(m_formulation);

    // As the original implementation, the pool starts with this scenario only: with the scenarios of the static
    // problem, the children of variable branchings are branched on scenarios more often, which gave larger trees.
    build_formulation(m_n_policies, { std::move(worst_case.first) });
    solve(m_formulation->point_with_identical_policies(*static_formulation, static_solution, epigraph));

    return true;
}

void idol::Optimizers::Robust::KAdaptabilityBranchAndBound::solve(const std::optional<PrimalPoint>& t_initial_solution) {
    if (dynamic_cast<const ::idol::Cplex*>(m_optimizer.get())) {
        solve_with_cplex(t_initial_solution);
    } else {
        solve_with_idol_branch_and_bound(t_initial_solution);
    }
}

void idol::Optimizers::Robust::KAdaptabilityBranchAndBound::solve_with_idol_branch_and_bound(const std::optional<PrimalPoint>& t_initial_solution) {

    auto branch_and_bound = dynamic_cast<const ::idol::BranchAndBound<::idol::Robust::KAdaptability::NodeInfo>&>(*m_optimizer);
    branch_and_bound.with_branching_rule(::idol::Robust::KAdaptability::ScenarioBranching(*m_formulation, *m_separation, *m_branching_rule, m_alternate));
    if (t_initial_solution) {
        branch_and_bound.add_callback(::idol::Robust::KAdaptability::InitialSolution(*t_initial_solution));
    }

    auto& model = m_formulation->model();
    model.use(branch_and_bound);
    model.optimizer().set_param_time_limit(get_remaining_time());
    model.optimizer().set_param_logs(get_param_logs());
    model.optimizer().set_tol_mip_relative_gap(get_tol_mip_relative_gap());
    model.optimizer().set_tol_mip_absolute_gap(get_tol_mip_absolute_gap());
    model.optimize();

}

void idol::Optimizers::Robust::KAdaptabilityBranchAndBound::solve_with_cplex(const std::optional<PrimalPoint>& t_initial_solution) {

    auto& model = m_formulation->model();
    model.use(*m_optimizer);
    model.optimizer().set_param_time_limit(get_remaining_time());
    model.optimizer().set_param_logs(get_param_logs());
    model.optimizer().set_tol_mip_relative_gap(get_tol_mip_relative_gap());
    model.optimizer().set_tol_mip_absolute_gap(get_tol_mip_absolute_gap());

    ::idol::Robust::KAdaptability::CplexBranchAndCut(*m_formulation, *m_separation, model.optimizer().as<::idol::Optimizers::Cplex>(), m_alternate).solve(t_initial_solution);

}

void idol::Optimizers::Robust::KAdaptabilityBranchAndBound::save_results() {

    const auto& model = m_formulation->model();
    set_status(model.get_status());
    set_reason(model.get_reason());
    set_best_obj(model.get_best_obj());
    set_best_bound(model.get_best_bound());

    // The time limit was reached in the static warm start: a static solution is K-adaptable, with identical
    // policies, but a bound of the static problem is not a bound of the K-adaptable problem.
    if (m_formulation->n_policies() < m_n_policies) {
        set_status(model.get_n_solutions() > 0 ? Feasible : Unknown);
        set_reason(TimeLimit);
        set_best_bound(-Inf);
    }

    // CPLEX is terminated when the time limit is reached in a separation problem.
    if (get_reason() == Interrupted && get_remaining_time() <= 0) {
        set_reason(TimeLimit);
    }

}

double idol::Optimizers::Robust::KAdaptabilityBranchAndBound::get_var_primal(const Var& t_var) const {
    if (!formulation().is_first_stage(t_var)) {
        throw Exception("A K-adaptable solution has one value per policy for a second-stage variable, see formulation().policy_variable.");
    }
    return formulation().model().get_var_primal(t_var);
}

double idol::Optimizers::Robust::KAdaptabilityBranchAndBound::get_var_reduced_cost(const Var& t_var) const {
    throw Exception("Reduced costs are not available for K-adaptability.");
}

double idol::Optimizers::Robust::KAdaptabilityBranchAndBound::get_var_ray(const Var& t_var) const {
    throw Exception("Rays are not available for K-adaptability.");
}

double idol::Optimizers::Robust::KAdaptabilityBranchAndBound::get_ctr_dual(const Ctr& t_ctr) const {
    throw Exception("Duals are not available for K-adaptability.");
}

double idol::Optimizers::Robust::KAdaptabilityBranchAndBound::get_ctr_farkas(const Ctr& t_ctr) const {
    throw Exception("Farkas certificates are not available for K-adaptability.");
}

unsigned int idol::Optimizers::Robust::KAdaptabilityBranchAndBound::get_n_solutions() const {
    return m_formulation && m_formulation->model().get_n_solutions() > 0;
}

void idol::Optimizers::Robust::KAdaptabilityBranchAndBound::write(const std::string& t_name) {
    if (!m_formulation) {
        throw Exception("The K-adaptability formulation is not available.");
    }
    m_formulation->model().write(t_name);
}

void idol::Optimizers::Robust::KAdaptabilityBranchAndBound::set_solution_index(unsigned int t_index) {
    if (t_index != 0) {
        throw Exception("Solution index out of bounds.");
    }
}
