#include "idol/robust/optimizers/column-and-constraint-generation/separation/ADMSeparation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/mixed-integer/optimizers/padm/PADM.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"

idol::Robust::CCG::ADMSeparation::ADMSeparation(const ADMSeparation& t_src)
    : Separation(t_src),
      m_sub_optimizer(t_src.m_sub_optimizer ? t_src.m_sub_optimizer->clone() : nullptr),
      m_feasibility_mode(t_src.m_feasibility_mode) {}

idol::Robust::CCG::ADMSeparation&
idol::Robust::CCG::ADMSeparation::with_sub_problem_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_sub_optimizer) { throw Exception("ADM subproblem optimizer was already set."); }
    m_sub_optimizer.reset(t_optimizer.clone());
    return *this;
}

void idol::Robust::CCG::ADMSeparation::operator()() {
    if (!m_sub_optimizer) { throw Exception("ADM separation requires a subproblem optimizer."); }
    auto [bilevel, description] = build_separation_problem();
    if (m_feasibility_mode) {
        FeasibilitySeparation::add_feasibility_slacks(bilevel, description);
    }
    auto dualized = idol::Bilevel::MinMax::Dualize::make_model(bilevel, description);

    Annotation<unsigned int> decomposition(dualized.env(), "__adm_blocks", 1);
    for (const auto& var : get_robust_description().uncertainty_set().vars()) {
        if (dualized.has(var)) { var.set(decomposition, 0); }
    }
    auto padm = PADM(decomposition)
        .with_sub_problem_spec(0, ADM::SubProblem().with_optimizer(*m_sub_optimizer))
        .with_sub_problem_spec(1, ADM::SubProblem().with_optimizer(*m_sub_optimizer))
        .with_iteration_limit(10);
    padm.with_logs(false);
    dualized.use(padm);
    get_parent().manage_sub_solver_tolerances(dualized.optimizer());
    with_nested_resource_limits(get_parent(), dualized.optimizer(), [&] { dualized.optimize(); });
    if (get_parent().get_param_logs()) {
        std::cout << "-- ADM heuristic: " << dualized.get_status();
        if (dualized.get_status() == Feasible || dualized.get_status() == Optimal) {
            std::cout << ", candidate value " << -dualized.get_best_obj();
        }
        std::cout << ".\n";
    }

    // At a feasible (u,lambda), weak duality gives Q_dual(u,lambda) <= Q(u).
    // Hence -dualized objective is a valid lower bound on the robust cost at u.
    const bool found = dualized.get_status() == Feasible || dualized.get_status() == Optimal;
    const bool violating = found && (m_feasibility_mode
            ? -dualized.get_best_obj() > get_parent().get_tol_feasibility()
            : get_parent().is_violating_value(-dualized.get_best_obj(), get_master_solution().objective_value()));
    if (violating) {
        add_scenario(save_primal(get_robust_description().uncertainty_set(), dualized));
    }
    // The following exact separator performs all certification, even if ADM stopped early.
    set_status(Feasible, NotSpecified);
}
