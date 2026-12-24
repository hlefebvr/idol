//
// Created by henri on 16.12.26.
//
#include <cmath>
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/DantzigWolfe.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/mixed-integer/modeling/models/IIS.h"

// ---- Factory ----

idol::Robust::MaxMin::DantzigWolfe::DantzigWolfe(const Description& t_description) : m_description(&t_description) {

}

idol::Robust::MaxMin::DantzigWolfe::DantzigWolfe(const DantzigWolfe& t_src)
    : OptimizerFactoryWithDefaultParameters<DantzigWolfe>(t_src),
      m_description(t_src.m_description),
      m_master_optimizer_factory(t_src.m_master_optimizer_factory ? t_src.m_master_optimizer_factory->clone() : nullptr),
      m_sub_problem_optimizer_factory(t_src.m_sub_problem_optimizer_factory ? t_src.m_sub_problem_optimizer_factory->clone() : nullptr) {

}

void idol::Robust::MaxMin::DantzigWolfe::set_robust_description(const Description& t_description) {
    m_description = &t_description;
}

idol::OptimizerFactory* idol::Robust::MaxMin::DantzigWolfe::clone() const {
    return new DantzigWolfe(*this);
}

idol::Robust::MaxMin::DantzigWolfe& idol::Robust::MaxMin::DantzigWolfe::with_master_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_master_optimizer_factory) {
        throw Exception("An optimizer for the master problem has already been configured.");
    }
    m_master_optimizer_factory.reset(t_optimizer.clone());
    return *this;
}

idol::Robust::MaxMin::DantzigWolfe& idol::Robust::MaxMin::DantzigWolfe::with_sub_problem_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_sub_problem_optimizer_factory) {
        throw Exception("An optimizer for the sub-problems has already been configured.");
    }
    m_sub_problem_optimizer_factory.reset(t_optimizer.clone());
    return *this;
}

idol::Optimizer* idol::Robust::MaxMin::DantzigWolfe::create(const Model& t_model) const {
    if (!m_description) {
        throw Exception("No robust description has been set.");
    }
    if (!m_master_optimizer_factory) {
        throw Exception("No optimizer for the master problem has been configured.");
    }
    if (!m_sub_problem_optimizer_factory) {
        throw Exception("No optimizer for the sub-problems has been configured.");
    }
    return new Optimizers::Robust::MaxMin::DantzigWolfe(t_model, *m_description, *m_master_optimizer_factory, *m_sub_problem_optimizer_factory);
}

// ---- Optimizer ----

idol::Optimizers::Robust::MaxMin::DantzigWolfe::DantzigWolfe(const Model& t_model,
                                                             const idol::Robust::Description& t_description,
                                                             const OptimizerFactory& t_master_optimizer,
                                                             const OptimizerFactory& t_sub_problem_optimizer)
    : Algorithm(t_model),
      m_description(t_description),
      m_master_optimizer_factory(t_master_optimizer.clone()),
      m_sub_problem_optimizer_factory(t_sub_problem_optimizer.clone()) {

    if (!t_description.uncertain_rhs().empty() || t_description.uncertain_mat_coeffs().size() > 0) {
        throw Exception("The Dantzig-Wolfe max-min optimizer requires the decisions to enter the uncertainty set through its constraints.");
    }

    for (const auto& var : t_model.vars()) {
        const double lb = t_model.get_var_lb(var), ub = t_model.get_var_ub(var);
        const bool is_fixed = std::abs(ub - lb) <= Tolerance::Sparsity;
        const bool is_binary = t_model.get_var_type(var) != Continuous && lb >= -Tolerance::Sparsity && ub <= 1. + Tolerance::Sparsity;
        if (!is_fixed && !is_binary) {
            throw Exception("The Dantzig-Wolfe max-min optimizer requires binary or fixed decisions; " + var.name() + " is not.");
        }
        m_decisions.emplace_back(var);
    }

    if (t_model.get_obj_expr().has_quadratic() || t_model.qctrs().size() > 0 || t_model.sosctrs().size() > 0) {
        throw Exception("The Dantzig-Wolfe max-min optimizer requires a linear problem.");
    }

}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::throw_unsupported_edit() const {
    throw Exception("The Dantzig-Wolfe max-min optimizer does not support model edits.");
}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::build_pricing() {

    const auto& model = parent();
    const auto& uncertainty_set = m_description.uncertainty_set();

    if (uncertainty_set.qctrs().size() > 0 || uncertainty_set.sosctrs().size() > 0) {
        throw Exception("The Dantzig-Wolfe max-min optimizer requires a linear uncertainty set.");
    }

    // The pricing problem is the uncertainty set Xi(z), in which the decisions d are free binary copies z (the same
    // variables, not restricted to the constraints on d).
    m_pricing = std::make_unique<Model>(uncertainty_set.copy());
    m_pricing->set_obj_expr(0.);
    for (const auto& d : m_decisions) {
        if (!m_pricing->has(d)) {
            m_pricing->add(d, TempVar(model.get_var_lb(d), model.get_var_ub(d), model.get_var_type(d), 0., LinExpr<Ctr>()));
        }
    }

    // F(xi, z) = -c(z) - sum_k z_k L_k(xi), with exact linearization of the products of binary z and bounded xi.
    m_value = -1. * model.get_obj_expr().affine();
    unsigned int n_products = 0;
    for (const auto& [d, L] : m_description.uncertain_objs()) {
        const double lb = model.get_var_lb(d), ub = model.get_var_ub(d);
        if (std::abs(ub - lb) <= Tolerance::Sparsity) {
            m_value -= lb * L;
            continue;
        }
        for (const auto& [xi, coefficient] : L) {
            const double xi_lb = m_pricing->get_var_lb(xi), xi_ub = m_pricing->get_var_ub(xi);
            if (is_neg_inf(xi_lb) || is_pos_inf(xi_ub)) {
                throw Exception("The Dantzig-Wolfe max-min optimizer requires finite bounds on " + xi.name() + ", which is multiplied by a decision.");
            }
            // w = z * xi: xi_lb z <= w <= xi_ub z, xi - xi_ub (1 - z) <= w <= xi - xi_lb (1 - z).
            const auto w = m_pricing->add_var(std::min(0., xi_lb), std::max(0., xi_ub), Continuous, 0., "__product_" + std::to_string(n_products++));
            m_pricing->add_ctr(w >= xi_lb * d);
            m_pricing->add_ctr(w <= xi_ub * d);
            m_pricing->add_ctr(w >= xi - xi_ub * (1 - d));
            m_pricing->add_ctr(w <= xi - xi_lb * (1 - d));
            m_value -= coefficient * w;
        }
    }

    // l <= F <= h on the pricing set, by interval arithmetic over the bounds of its variables.
    m_lower = m_upper = m_value.constant();
    for (const auto& [var, coefficient] : m_value.linear()) {
        const double lb = m_pricing->get_var_lb(var), ub = m_pricing->get_var_ub(var);
        if (is_neg_inf(lb) || is_pos_inf(ub)) {
            throw Exception("The Dantzig-Wolfe max-min optimizer requires finite bounds on " + var.name() + ", which appears in the objective.");
        }
        m_lower += coefficient * (coefficient > 0 ? lb : ub);
        m_upper += coefficient * (coefficient > 0 ? ub : lb);
    }
    m_M = (m_upper - m_lower) + std::max(1., 1e-6 * std::max({ 1., std::abs(m_upper), std::abs(m_lower) }));

    m_pricing->use(*m_sub_problem_optimizer_factory);
    // The column generation stops when the pricing bound is within 1e-6 (1 + |pi|) of pi: a relative gap of the
    // pricing solver (1e-4 by default) would leave it Unknown at every node.
    m_pricing->optimizer().set_tol_mip_relative_gap(0.);

}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::build_master() {

    const auto& model = parent();
    const double q = (double) m_decisions.size();

    // max pi + sum_j lambda_j d_j, written as a minimization.
    m_master = std::make_unique<Model>(model.copy());
    m_master->set_obj_expr(0.);
    m_pi = m_master->add_var(m_lower - q * m_M, m_upper + q * m_M, Continuous, 0., "__pi");

    AffExpr<Var> objective = *m_pi;
    m_lambda.clear();
    for (const auto& d : m_decisions) {
        const auto lambda = m_master->add_var(-m_M, m_M, Continuous, 0., "__lambda_" + d.name());
        m_lambda.emplace_back(lambda);
        const double lb = model.get_var_lb(d), ub = model.get_var_ub(d);
        if (std::abs(ub - lb) <= Tolerance::Sparsity) {
            objective += lb * lambda;
            continue;
        }
        // t = lambda * d, exactly for binary d and |lambda| <= M.
        const auto t = m_master->add_var(-m_M, m_M, Continuous, 0., "__t_" + d.name());
        m_master->add_ctr(t <= m_M * d);
        m_master->add_ctr(t >= -m_M * d);
        m_master->add_ctr(t <= lambda + m_M * (1 - d));
        m_master->add_ctr(t >= lambda - m_M * (1 - d));
        objective += t;
    }
    m_master->set_obj_expr(-1. * objective);

    m_master->use(*m_master_optimizer_factory);

}

idol::Ctr idol::Optimizers::Robust::MaxMin::DantzigWolfe::add_row(const PrimalPoint& t_point, double t_value) {
    LinExpr<Var> lhs = *m_pi;
    for (unsigned int j = 0; j < m_decisions.size(); ++j) {
        lhs += std::round(t_point.get(m_decisions[j])) * m_lambda[j];
    }
    return m_master->add_ctr(std::move(lhs) <= t_value);
}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::add_cut(PrimalPoint t_point) {

    const double value = evaluate(m_value, t_point);

    // One cut per pattern z among the active cuts: the one of smallest value dominates the others.
    for (auto& cut : m_cuts) {
        if (!cut.row) { continue; }
        bool same_pattern = true;
        for (const auto& d : m_decisions) {
            if (std::abs(cut.point.get(d) - t_point.get(d)) > .5) { same_pattern = false; break; }
        }
        if (!same_pattern) { continue; }
        if (value >= cut.value - get_tol_feasibility()) {
            throw Exception("Repeated cut");
        }
        m_master->remove(*cut.row);
        cut.row.reset();
        break;
    }

    const auto row = add_row(t_point, value);
    m_cuts.push_back({ std::move(t_point), value, row });

}

bool idol::Optimizers::Robust::MaxMin::DantzigWolfe::satisfies_bounds(const PrimalPoint& t_point) const {
    const double tolerance = get_tol_feasibility();
    for (const auto& var : m_restricted_variables) {
        const double value = t_point.get(var);
        if (value < m_pricing->get_var_lb(var) - tolerance || value > m_pricing->get_var_ub(var) + tolerance) {
            return false;
        }
    }
    return true;
}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::share_information(SharedInformation& t_information) {
    m_shared_information = &t_information;
    m_shared_points.reset();
}

bool idol::Optimizers::Robust::MaxMin::DantzigWolfe::is_known(const PrimalPoint& t_point) const {
    const double tolerance = get_tol_feasibility();
    for (const auto& cut : m_cuts) {
        bool same = true;
        for (const auto& var : m_pricing->vars()) {
            if (std::abs(cut.point.get(var) - t_point.get(var)) > tolerance) { same = false; break; }
        }
        if (same) { return true; }
    }
    return false;
}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::receive_shared_points() {

    if (!m_shared_information) { return; }

    // A point is a point of the pricing problem: it is only understood by the optimizers with the same variables.
    if (!m_shared_points) {
        std::string name = "Dantzig-Wolfe max-min points";
        for (const auto& var : m_pricing->vars()) { name += ' ' + std::to_string(var.id()); }
        m_shared_points = m_shared_information->channel<PrimalPoint>(name).connect();
    }

    for (auto& point : m_shared_points->receive()) {
        if (!is_known(point)) {
            const double value = evaluate(m_value, point);
            m_cuts.push_back({ std::move(point), value, std::nullopt, true });
        }
    }

}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::publish_new_points() {
    if (!m_shared_points) { return; }
    for (const unsigned int n = m_cuts.size() ; m_n_published_cuts < n ; ++m_n_published_cuts) {
        const auto& cut = m_cuts[m_n_published_cuts];
        if (!cut.is_received) { m_shared_points->publish(cut.point); }
    }
}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::synchronize_cuts() {
    // A generated point is a valid cut while it satisfies the current bounds: it is a point of the restricted set.
    for (auto& cut : m_cuts) {
        const bool is_valid = satisfies_bounds(cut.point);
        if (is_valid && !cut.row) {
            cut.row = add_row(cut.point, cut.value);
        } else if (!is_valid && cut.row) {
            m_master->remove(*cut.row);
            cut.row.reset();
        }
    }
}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::set_uncertainty_var_bounds(const Var& t_var, double t_lb, double t_ub) {
    if (!m_pricing) {
        m_pending_uncertainty_var_bounds.emplace_back(t_var, t_lb, t_ub);
        return;
    }
    m_pricing->set_var_lb(t_var, t_lb);
    m_pricing->set_var_ub(t_var, t_ub);
    bool is_known = false;
    for (const auto& var : m_restricted_variables) { if (var.id() == t_var.id()) { is_known = true; break; } }
    if (!is_known) { m_restricted_variables.emplace_back(t_var); }
}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::report(SolutionStatus t_status, SolutionReason t_reason,
                                                            double t_lower_bound_on_B, double t_upper_bound_on_B) {
    // The problem minimizes -B.
    publish_new_points();
    set_status(t_status);
    set_reason(t_reason);
    set_best_obj(-t_lower_bound_on_B);
    set_best_bound(-t_upper_bound_on_B);
}

void idol::Optimizers::Robust::MaxMin::DantzigWolfe::hook_optimize() {

    m_solution = PrimalPoint();

    // The models and the generated points are kept between optimizations; l, h and M, computed on the first
    // uncertainty set, remain valid for its restrictions.
    if (!m_pricing) {
        build_pricing();
        build_master();
        for (const auto& [var, lb, ub] : m_pending_uncertainty_var_bounds) { set_uncertainty_var_bounds(var, lb, ub); }
        m_pending_uncertainty_var_bounds.clear();
    }
    publish_new_points();
    receive_shared_points();
    synchronize_cuts();

    bool has_cut = false;
    for (const auto& cut : m_cuts) { has_cut = has_cut || cut.row.has_value(); }

    // Initialization: a point of the pricing set, if no generated point lies in it.
    if (!has_cut) {
        m_pricing->set_obj_expr(m_value);
        with_nested_resource_limits(*this, m_pricing->optimizer(), [&] { m_pricing->optimize(); });

        if (m_pricing->get_status() == Infeasible) {
            // No decision has a nonempty uncertainty set: the problem is unbounded.
            report(Unbounded, Proved, Inf, Inf);
            return;
        }
        if (m_pricing->get_status() != Optimal && m_pricing->get_status() != Feasible) {
            report(Unknown, m_pricing->get_reason(), -Inf, Inf);
            return;
        }
        add_cut(save_primal(*m_pricing));
    }

    double lower_bound = -Inf, upper_bound = Inf;

    while (true) {

        with_nested_resource_limits(*this, m_master->optimizer(), [&] { m_master->optimize(); });
        if (m_master->get_status() == Infeasible) {
            set_status(Infeasible);
            set_reason(Proved);
            return;
        }
        if (m_master->get_status() != Optimal) {
            report(Unknown, m_master->get_reason(), lower_bound, upper_bound);
            return;
        }

        // The restricted master value is an upper bound on its completed value.
        upper_bound = std::min(upper_bound, -m_master->get_best_bound());
        const double pi = m_master->get_var_primal(*m_pi);

        AffExpr<Var> pricing_objective = m_value;
        double lambda_d = 0.;
        for (unsigned int j = 0; j < m_decisions.size(); ++j) {
            const double lambda = m_master->get_var_primal(m_lambda[j]);
            pricing_objective -= lambda * m_decisions[j];
            lambda_d += lambda * std::round(m_master->get_var_primal(m_decisions[j]));
        }
        m_pricing->set_obj_expr(std::move(pricing_objective));
        with_nested_resource_limits(*this, m_pricing->optimizer(), [&] { m_pricing->optimize(); });

        if (m_pricing->get_status() != Optimal && m_pricing->get_status() != Feasible) {
            report(Unknown, m_pricing->get_reason(), lower_bound, upper_bound);
            return;
        }

        // A global lower bound of the pricing problem gives a lower bound on the completed master value.
        const double pricing_bound = m_pricing->get_best_bound();
        lower_bound = std::max(lower_bound, pricing_bound + lambda_d);

        const double tolerance = 1e-6 * (1. + std::abs(pi));
        if (m_pricing->get_best_obj() < pi - tolerance) {
            try {
                add_cut(save_primal(*m_pricing));
            } catch (const Exception&) {
                report(Unknown, Numerical, lower_bound, upper_bound);
                return;
            }
            continue;
        }

        if (m_pricing->get_status() != Optimal || pricing_bound < pi - tolerance) {
            report(Unknown, m_pricing->get_reason(), lower_bound, upper_bound);
            return;
        }

        break;
    }

    // The master is completed: its value is max_{d} min_{P} [F + M Hamming(z, d)].
    const double value = upper_bound;
    if (value > .5 * (m_upper + m_lower + m_M)) {
        // An empty uncertainty set exists (its value is at least l + M > h).
        report(Unbounded, Proved, Inf, Inf);
        return;
    }

    for (const auto& d : m_decisions) {
        m_solution.set(d, m_master->get_var_primal(d));
    }
    report(Optimal, Proved, std::min(lower_bound, value), value);

}

std::vector<idol::Optimizers::Robust::CutGenerationInterface::ActiveCut>
idol::Optimizers::Robust::MaxMin::DantzigWolfe::active_cuts() const {
    std::vector<ActiveCut> result;
    for (const auto& cut : m_cuts) {
        if (cut.row) {
            result.push_back({ cut.point, std::nullopt });
        }
    }
    return result;
}

double idol::Optimizers::Robust::MaxMin::DantzigWolfe::get_var_primal(const Var& t_var) const {
    return m_solution.get(t_var);
}

unsigned int idol::Optimizers::Robust::MaxMin::DantzigWolfe::get_n_solutions() const {
    return get_status() == Optimal || get_status() == Feasible ? 1 : 0;
}

std::optional<std::vector<unsigned int>>
idol::Optimizers::Robust::MaxMin::DantzigWolfe::compute_iis_of_cuts(double t_time_limit) const {

    if (get_status() != Optimal || !m_master) {
        return std::nullopt;
    }

    // The completed master with its objective cut off just above its optimal value is infeasible (as a MILP).
    const double value = -m_master->get_best_obj();
    const double cutoff = value + std::max(1e-4 * (1. + std::abs(value)), 10. * m_master->optimizer().get_tol_mip_absolute_gap());

    Model infeasible = m_master->copy();
    infeasible.add_ctr(-1. * m_master->get_obj_expr().affine() >= cutoff);
    infeasible.use(*m_master_optimizer_factory);
    infeasible.optimizer().set_param_time_limit(std::min(t_time_limit, get_remaining_time()));
    infeasible.optimize();

    if (infeasible.get_status() != Infeasible) {
        return std::nullopt;
    }

    IIS iis;
    try {
        iis = infeasible.get_iis();
    } catch (const Exception&) {
        return std::nullopt;
    }

    // Indices among the active cuts, in the order of active_cuts().
    std::vector<unsigned int> result;
    unsigned int index = 0;
    for (const auto& cut : m_cuts) {
        if (!cut.row) { continue; }
        for (const auto& ctr : iis.constraints) {
            if (ctr.id() == cut.row->id()) {
                result.push_back(index);
                break;
            }
        }
        ++index;
    }
    return result;
}
