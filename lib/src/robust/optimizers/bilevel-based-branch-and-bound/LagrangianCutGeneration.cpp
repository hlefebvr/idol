//
// Created by henri on 22.12.26.
//
#include <cmath>
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/LagrangianCutGeneration.h"
#include "idol/general/optimizers/OptimizerFactoryWithUniversalCallbacks.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/mixed-integer/optimizers/callbacks/Callback.h"
#include "idol/mixed-integer/optimizers/callbacks/CallbackFactory.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/modeling/variables/TempVar.h"
#include "idol/mixed-integer/modeling/models/IIS.h"
#include "idol/mixed-integer/optimizers/presolve/OptimalityBoundTightening.h"
#include "idol/mixed-integer/modeling/objects/Env.h"

// ---- Factory ----

idol::Robust::MaxMin::LagrangianCutGeneration::LagrangianCutGeneration(const Description& t_description) : m_description(&t_description) {

}

idol::Robust::MaxMin::LagrangianCutGeneration::LagrangianCutGeneration(const LagrangianCutGeneration& t_src)
    : OptimizerFactoryWithDefaultParameters<LagrangianCutGeneration>(t_src),
      m_description(t_src.m_description),
      m_master_optimizer_factory(t_src.m_master_optimizer_factory ? t_src.m_master_optimizer_factory->clone() : nullptr),
      m_separation_optimizer_factory(t_src.m_separation_optimizer_factory ? t_src.m_separation_optimizer_factory->clone() : nullptr),
      m_first_violated_separation(t_src.m_first_violated_separation),
      m_adaptive_copy_penalty(t_src.m_adaptive_copy_penalty) {

}

idol::Robust::MaxMin::LagrangianCutGeneration&
idol::Robust::MaxMin::LagrangianCutGeneration::with_first_violated_separation(bool t_value) {
    m_first_violated_separation = t_value;
    return *this;
}

idol::Robust::MaxMin::LagrangianCutGeneration&
idol::Robust::MaxMin::LagrangianCutGeneration::with_adaptive_copy_penalty(bool t_value) {
    m_adaptive_copy_penalty = t_value;
    return *this;
}

void idol::Robust::MaxMin::LagrangianCutGeneration::set_robust_description(const Description& t_description) {
    m_description = &t_description;
}

idol::OptimizerFactory* idol::Robust::MaxMin::LagrangianCutGeneration::clone() const {
    return new LagrangianCutGeneration(*this);
}

idol::Robust::MaxMin::LagrangianCutGeneration&
idol::Robust::MaxMin::LagrangianCutGeneration::with_master_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_master_optimizer_factory) {
        throw Exception("An optimizer for the master problem has already been configured.");
    }
    if (!dynamic_cast<const OptimizerFactoryWithUniversalCallbacks*>(&t_optimizer)) {
        throw Exception("The master optimizer of the Lagrangian cut generation must support universal callbacks.");
    }
    m_master_optimizer_factory.reset(t_optimizer.clone());
    return *this;
}

idol::Robust::MaxMin::LagrangianCutGeneration&
idol::Robust::MaxMin::LagrangianCutGeneration::with_separation_optimizer(const OptimizerFactory& t_optimizer) {
    if (m_separation_optimizer_factory) {
        throw Exception("An optimizer for the separation problems has already been configured.");
    }
    m_separation_optimizer_factory.reset(t_optimizer.clone());
    return *this;
}

idol::Optimizer* idol::Robust::MaxMin::LagrangianCutGeneration::create(const Model& t_model) const {
    if (!m_description) {
        throw Exception("No robust description has been set.");
    }
    if (!m_master_optimizer_factory) {
        throw Exception("No optimizer for the master problem has been configured.");
    }
    if (!m_separation_optimizer_factory) {
        throw Exception("No optimizer for the separation problems has been configured.");
    }
    return new Optimizers::Robust::MaxMin::LagrangianCutGeneration(t_model, *m_description, *m_master_optimizer_factory, *m_separation_optimizer_factory, m_first_violated_separation, m_adaptive_copy_penalty);
}

// ---- Separation callback ----

class idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::SeparationCallback : public Callback {
    LagrangianCutGeneration& m_parent;
public:
    explicit SeparationCallback(LagrangianCutGeneration& t_parent) : m_parent(t_parent) {}

    void operator()(CallbackEvent t_event) override {
        if (t_event != IncumbentSolution || m_parent.m_is_initializing) {
            return;
        }
        // The master is only stopped at a candidate that is cut off or certified: after a stop at another candidate,
        // CPLEX was seen to return an invalid bound in a later optimization, so that the master is then rebuilt.
        if (m_parent.m_separation_is_infeasible || m_parent.m_failure) {
            m_parent.m_is_master_stale = true;
            terminate();
            return;
        }
        const auto cut = m_parent.separate(primal_solution());
        if (cut) {
            add_lazy_cut(*cut);
        }
        if (!cut && (m_parent.m_separation_is_infeasible || m_parent.m_failure)) {
            m_parent.m_is_master_stale = true;
        }
        if (m_parent.m_separation_is_infeasible || m_parent.m_failure
            || m_parent.m_best_certified <= m_parent.get_param_best_obj_stop()) {
            terminate();
        }
    }
};

namespace {

    class SeparationCallbackFactory : public idol::CallbackFactory {
        idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration& m_parent;
    public:
        explicit SeparationCallbackFactory(idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration& t_parent) : m_parent(t_parent) {}

        idol::Callback* operator()() override {
            return new idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::SeparationCallback(m_parent);
        }

        [[nodiscard]] idol::CallbackFactory* clone() const override { return new SeparationCallbackFactory(*this); }
    };

    bool is_binary(const idol::Model& t_model, const idol::Var& t_var) {
        return t_model.get_var_type(t_var) != idol::Continuous
               && std::abs(t_model.get_var_lb(t_var)) <= idol::Tolerance::Sparsity
               && std::abs(t_model.get_var_ub(t_var) - 1.) <= idol::Tolerance::Sparsity;
    }

    bool is_fixed(const idol::Model& t_model, const idol::Var& t_var) {
        return std::abs(t_model.get_var_ub(t_var) - t_model.get_var_lb(t_var)) <= idol::Tolerance::Sparsity;
    }

}

// ---- Optimizer ----

idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::LagrangianCutGeneration(const Model& t_model,
                                                                                   const idol::Robust::Description& t_description,
                                                                                   const OptimizerFactory& t_master_optimizer,
                                                                                   const OptimizerFactory& t_separation_optimizer,
                                                                                   bool t_first_violated_separation,
                                                                                   bool t_adaptive_copy_penalty)
    : Algorithm(t_model),
      m_description(t_description),
      m_master_optimizer_factory(t_master_optimizer.clone()),
      m_separation_optimizer_factory(t_separation_optimizer.clone()),
      m_first_violated_separation(t_first_violated_separation),
      m_adaptive_copy_penalty(t_adaptive_copy_penalty) {

    if (!t_description.uncertain_rhs().empty() || t_description.uncertain_mat_coeffs().size() > 0) {
        throw Exception("The Lagrangian cut generation requires the decisions to enter the deterministic set through its constraints.");
    }

    if (t_model.get_obj_expr().has_quadratic() || t_model.qctrs().size() > 0 || t_model.sosctrs().size() > 0) {
        throw Exception("The Lagrangian cut generation requires a linear problem.");
    }

    for (const auto& var : t_model.vars()) {
        m_decisions.emplace_back(var);
    }

}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::throw_unsupported_edit() const {
    throw Exception("The Lagrangian cut generation does not support model edits.");
}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::build_reformulation() {

    const auto& decisions = parent();
    const auto& set = m_description.uncertainty_set();

    if (set.qctrs().size() > 0 || set.sosctrs().size() > 0 || set.get_obj_expr().has_quadratic()) {
        throw Exception("The Lagrangian cut generation requires a linear deterministic set.");
    }

    // The second-stage cost of each variable: c_v = -sum_{fixed d} d L_d[v]; a variable with a cost depending on a
    // non-fixed decision has an uncertain cost.
    const auto& costs = m_description.uncertain_objs();
    auto cost_of = [&](const Var& t_var, bool& t_is_uncertain) {
        double result = 0.;
        t_is_uncertain = false;
        for (const auto& [d, L] : costs) {
            const double coefficient = L.get(t_var);
            if (coefficient == 0.) { continue; }
            if (is_fixed(decisions, d)) {
                result -= decisions.get_var_lb(d) * coefficient;
            } else {
                t_is_uncertain = true;
            }
        }
        return result;
    };

    // The rows of the deterministic set that contain a decision: interdiction constraints y - z <= u (1 - d) when
    // their penalty is exact, rows with copies of the decisions otherwise.
    struct Row { Ctr ctr; Var decision; Var y; std::optional<Var> z; };
    std::vector<Row> interdictions;
    std::vector<Ctr> copied_rows;
    for (const auto& ctr : set.ctrs()) {

        const auto& row = set.get_ctr_row(ctr);
        std::vector<std::pair<Var, double>> decision_terms, other_terms;
        for (const auto& [var, coefficient] : row) {
            if (coefficient == 0.) { continue; }
            (decisions.has(var) ? decision_terms : other_terms).emplace_back(var, coefficient);
        }
        if (decision_terms.empty()) { continue; }

        auto as_interdiction = [&]() -> std::optional<Row> {
            const auto type = set.get_ctr_type(ctr);
            if (type == Equal || decision_terms.size() != 1 || other_terms.empty() || other_terms.size() > 2) { return std::nullopt; }
            const double sign = type == LessOrEqual ? 1. : -1.; // written as <=
            const auto& [decision, b] = decision_terms.front();

            // The positive term is y, the negative term (if any) z, with opposite coefficients.
            std::optional<std::pair<Var, double>> y, z;
            for (const auto& [var, coefficient] : other_terms) {
                auto& slot = sign * coefficient > 0 ? y : z;
                if (slot) { return std::nullopt; }
                slot.emplace(var, sign * coefficient);
            }
            if (!y) { return std::nullopt; }
            const double a = y->second;
            const double u = set.get_var_ub(y->first);
            const double tolerance = Tolerance::Sparsity * std::max(1., std::abs(a * u));
            if (z && std::abs(z->second + a) > Tolerance::Sparsity * std::max(1., std::abs(a))) { return std::nullopt; }
            if (!is_binary(decisions, decision) || is_pos_inf(u) || std::abs(set.get_var_lb(y->first)) > Tolerance::Sparsity
                || std::abs(sign * b - a * u) > tolerance || std::abs(sign * set.get_ctr_rhs(ctr) - a * u) > tolerance) {
                return std::nullopt;
            }
            if (z && std::abs(set.get_var_lb(z->first)) > Tolerance::Sparsity) { return std::nullopt; }
            return Row{ ctr, decision, y->first, z ? std::optional<Var>(z->first) : std::nullopt };
        };

        if (auto interdiction = as_interdiction()) {
            interdictions.emplace_back(std::move(*interdiction));
        } else {
            copied_rows.emplace_back(ctr);
        }
    }

    // Exactness of the penalties (Lemma 1, generalized; see the class documentation). An interdiction constraint
    // whose penalty cannot be proved exact is copied instead; this may break the proof for another one (a copied row
    // stays in P), hence the fixed point.
    auto is_interdiction_row = [&](const Ctr& t_ctr) {
        for (const auto& row : interdictions) { if (row.ctr.id() == t_ctr.id()) { return true; } }
        return false;
    };
    // A row z <= y (exactly, so that y := z keeps it satisfied).
    auto is_z_le_y = [&](const Ctr& t_ctr, const Var& t_y, const Var& t_z) {
        const auto& r = set.get_ctr_row(t_ctr);
        const auto type = set.get_ctr_type(t_ctr);
        if (r.size() != 2 || type == Equal || std::abs(set.get_ctr_rhs(t_ctr)) > Tolerance::Sparsity) { return false; }
        const double sign = type == LessOrEqual ? 1. : -1.;
        const double a_z = sign * r.get(t_z);
        return a_z > 0. && std::abs(sign * r.get(t_y) + a_z) <= Tolerance::Sparsity * std::max(1., a_z);
    };
    auto is_down_monotone = [&](const Var& t_var, const std::optional<Var>& t_z) {
        for (const auto& [ctr, coefficient] : set.get_var_column(t_var)) {
            if (coefficient == 0. || is_interdiction_row(ctr) || (t_z && is_z_le_y(ctr, t_var, *t_z))) { continue; }
            const auto type = set.get_ctr_type(ctr);
            if (type == Equal || (type == LessOrEqual && coefficient < 0.) || (type == GreaterOrEqual && coefficient > 0.)) {
                return false;
            }
        }
        return true;
    };
    auto is_exact = [&](const Row& t_row) {
        bool is_uncertain = false;
        cost_of(t_row.y, is_uncertain);
        if (is_uncertain || !is_down_monotone(t_row.y, t_row.z)) { return false; }
        if (!t_row.z) { return true; }
        const double c_z = cost_of(*t_row.z, is_uncertain);
        if (is_uncertain || c_z < 0. || !is_down_monotone(*t_row.z, std::nullopt)) { return false; }
        unsigned int n_rows = 0;
        for (const auto& other : interdictions) { n_rows += other.z && other.z->id() == t_row.z->id(); }
        if (n_rows != 1) { return false; }
        // z integer when y is: valid since an optimal z is max(0, y - u (1 - d)), integral for an integral u.
        const double u = set.get_var_ub(t_row.y);
        return set.get_var_type(t_row.y) == Continuous || set.get_var_type(*t_row.z) != Continuous
               || std::abs(u - std::round(u)) <= get_tol_integer();
    };
    for (bool changed = true; changed; ) {
        changed = false;
        for (auto it = interdictions.begin(); it != interdictions.end(); ++it) {
            if (!is_exact(*it)) {
                copied_rows.emplace_back(it->ctr);
                interdictions.erase(it);
                changed = true;
                break;
            }
        }
    }

    m_separation = std::make_unique<Model>(set.copy());
    m_separation->unuse();
    m_interdictions.clear();
    m_copies.clear();

    for (const auto& row : interdictions) {
        bool is_uncertain = false;
        const double c_y = cost_of(row.y, is_uncertain);
        if (row.z) {
            if (set.get_var_type(row.y) != Continuous && set.get_var_type(*row.z) == Continuous) {
                m_separation->set_var_type(*row.z, Integer);
            }
            // z <= y (Remark 1), if not a row of the set.
            bool has_bound = false;
            for (const auto& [ctr, coefficient] : set.get_var_column(*row.z)) {
                has_bound = has_bound || is_z_le_y(ctr, row.y, *row.z);
            }
            if (!has_bound) {
                m_separation->add_ctr(*row.z - row.y <= 0., "__z_le_y_" + row.ctr.name());
            }
        }
        m_interdictions.push_back({ row.decision, row.y, row.z, std::max(0., -c_y) });
        m_separation->remove(row.ctr);
    }

    // The other rows: each decision d is replaced by a binary copy c, which must equal d. Only the direction that
    // matters is penalized: c >= d if c has a positive coefficient in some <= row (it tightens it), c <= d if negative.
    auto copy_of = [&](const Var& t_decision) -> Copy& {
        for (auto& copy : m_copies) { if (copy.decision.id() == t_decision.id()) { return copy; } }
        if (!is_binary(decisions, t_decision)) {
            throw Exception("The Lagrangian cut generation requires binary decisions in the constraints; "
                            + t_decision.name() + " is not.");
        }
        const auto var = m_separation->add_var(0., 1., Binary, 0., "__copy_" + t_decision.name());
        m_copies.push_back({ t_decision, var, false, false });
        return m_copies.back();
    };
    for (const auto& ctr : copied_rows) {
        const auto type = set.get_ctr_type(ctr);
        LinExpr<Var> row;
        double rhs = set.get_ctr_rhs(ctr);
        for (const auto& [var, coefficient] : set.get_ctr_row(ctr)) {
            if (coefficient == 0.) { continue; }
            if (!decisions.has(var)) {
                row += coefficient * var;
            } else if (is_fixed(decisions, var)) {
                rhs -= coefficient * decisions.get_var_lb(var);
            } else {
                auto& copy = copy_of(var);
                const double sign = type == LessOrEqual ? 1. : type == GreaterOrEqual ? -1. : 0.;
                if (sign == 0.) {
                    copy.at_least_decision = copy.at_most_decision = true;
                } else if (sign * coefficient > 0.) {
                    copy.at_least_decision = true;
                } else {
                    copy.at_most_decision = true;
                }
                row += coefficient * copy.var;
            }
        }
        m_separation->set_ctr_row(ctr, std::move(row));
        m_separation->set_ctr_rhs(ctr, rhs);
    }

    // The decisions no longer appear in the deterministic set P.
    for (const auto& d : m_decisions) {
        if (m_separation->has(d)) {
            if (!m_separation->get_var_column(d).empty()) {
                throw Exception("The decision " + d.name() + " still appears in the deterministic set.");
            }
            m_separation->remove(d);
        }
    }

    // The penalized cost L'_k of each decision: L_k minus the penalties mu (y - z) of its interdiction constraints.
    m_penalized_costs.clear();
    for (const auto& [d, L] : costs) {
        m_penalized_costs.emplace_back(d, L);
    }
    for (const auto& interdiction : m_interdictions) {
        if (interdiction.penalty == 0.) { continue; }
        AffExpr<Var> penalty = interdiction.penalty * interdiction.y;
        if (interdiction.z) { penalty -= interdiction.penalty * *interdiction.z; }
        bool found = false;
        for (auto& [d, L] : m_penalized_costs) {
            if (d.id() == interdiction.decision.id()) { L -= penalty; found = true; break; }
        }
        if (!found) { m_penalized_costs.emplace_back(interdiction.decision, -1. * penalty); }
    }

    // The big-M of the copies: [r_lo, r_hi] contains sum_k d_k L'_k(xi) and [c_lo, c_hi] the first-stage cost c(d), for
    // all d in D and xi in P. The range of each L'_k on P is that of its LP relaxation (valid at every node, whose
    // bounds are tighter); the products with d_k and c(d) are bounded by interval arithmetic over the bounds of D.
    m_big_M = 0.;
    if (!m_copies.empty()) {
        Model relaxation = m_separation->copy();
        for (const auto& var : relaxation.vars()) { relaxation.set_var_type(var, Continuous); }
        bound_at_optimality(relaxation, decisions);
        relaxation.use(*m_separation_optimizer_factory);
        relaxation.optimizer().set_param_infeasible_or_unbounded_info(true);
        bool is_empty = false;
        auto minimize = [&](const AffExpr<Var>& t_expr) {
            relaxation.set_obj_expr(t_expr);
            with_nested_resource_limits(*this, relaxation.optimizer(), [&] { relaxation.optimize(); });
            const auto status = relaxation.get_status();
            if (status == Infeasible) { is_empty = true; return 0.; }
            if (status != Optimal) {
                throw Exception("The Lagrangian cut generation with copies requires bounded costs on the deterministic set; "
                                "the range of a cost could not be computed (status " + std::to_string(status) + ").");
            }
            return relaxation.get_best_bound();
        };
        double r_lo = 0., r_hi = 0.;
        for (const auto& [d, L] : m_penalized_costs) {
            const double d_lo = decisions.get_var_lb(d), d_hi = decisions.get_var_ub(d);
            if (d_lo == 0. && d_hi == 0.) { continue; }
            const double l_lo = minimize(L), l_hi = -minimize(-1. * L);
            if (is_empty) { break; } // P is empty: detected by the separation
            r_lo += std::min({ d_lo * l_lo, d_lo * l_hi, d_hi * l_lo, d_hi * l_hi });
            r_hi += std::max({ d_lo * l_lo, d_lo * l_hi, d_hi * l_lo, d_hi * l_hi });
        }
        double c_lo = decisions.get_obj_expr().affine().constant(), c_hi = c_lo;
        for (const auto& [var, coefficient] : decisions.get_obj_expr().affine().linear()) {
            const double lb = decisions.get_var_lb(var), ub = decisions.get_var_ub(var);
            if (is_neg_inf(lb) || is_pos_inf(ub)) {
                throw Exception("The Lagrangian cut generation with copies requires bounded decisions; " + var.name() + " is not.");
            }
            c_lo += std::min(coefficient * lb, coefficient * ub);
            c_hi += std::max(coefficient * lb, coefficient * ub);
        }
        const double width = (c_hi + r_hi) - (c_lo + r_lo);
        m_big_M = 2. * width + std::max(1., 1e-6 * std::max({ 1., std::abs(c_hi + r_hi), std::abs(c_lo + r_lo) }));
        m_value_lower_bound = r_lo;
        m_trivial_bound = c_hi + r_hi - m_big_M;
    }

    m_separation->use(*m_separation_optimizer_factory);
    m_separation->optimizer().set_param_infeasible_or_unbounded_info(true);
    m_separation->optimizer().set_tol_mip_relative_gap(0.);

}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::build_master() {

    m_master = std::make_unique<Model>(parent().copy());
    m_master->unuse();
    m_eta = m_master->add_var(-Inf, Inf, Continuous, 0., "__eta");
    m_master->set_obj_expr(parent().get_obj_expr().affine() + *m_eta);

    std::unique_ptr<OptimizerFactory> factory(m_master_optimizer_factory->clone());
    auto& with_callbacks = dynamic_cast<OptimizerFactoryWithUniversalCallbacks&>(*factory);
    with_callbacks.add_callback(SeparationCallbackFactory(*this));
    with_callbacks.with_lazy_cut(true);
    m_master->use(*factory);
    m_master->optimizer().set_param_presolve(false); // lazy cuts are written in the original space

    for (auto& cut : m_cuts) {
        cut.row.reset();
    }

}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::bound_at_optimality(Model& t_relaxation, const Model& t_decisions) const {

    // The separation objectives, written as minimizations, are -sum_k d_k L'_k plus the penalties of the copies, for d
    // in D: on the other variables, their costs lie in the range of -sum_k d_k L'_k[v] over the bounds of D. Bounds
    // deduced from optimality for this range keep, for every d, a best point of P and a best point of Xi(d) (the
    // copies are protected, so that each reduction keeps them), which is all the ranges of the costs need: e.g., an
    // unmet demand, unbounded, but never larger than the demand at an optimum.
    LinExpr<Var> lower, upper;
    for (const auto& var : t_relaxation.vars()) {
        double lo = 0., hi = 0.;
        for (const auto& [d, L] : m_penalized_costs) {
            const double coefficient = -L.linear().get(var);
            if (coefficient == 0.) { continue; }
            const double d_lo = t_decisions.get_var_lb(d), d_hi = t_decisions.get_var_ub(d);
            lo += std::min(coefficient * d_lo, coefficient * d_hi);
            hi += std::max(coefficient * d_lo, coefficient * d_hi);
        }
        if (lo != 0.) { lower += lo * var; }
        if (hi != 0.) { upper += hi * var; }
    }

    const auto is_copy = [this](const Var& t_var) {
        return std::any_of(m_copies.begin(), m_copies.end(), [&](const auto& t_copy) { return t_copy.var.id() == t_var.id(); });
    };

    auto presolver = Presolvers::OptimalityBoundTightening().with_cost_range(std::move(lower), std::move(upper))
                                                              .with_protected_variables(is_copy);
    for (unsigned int round = 0; round < 100 && presolver.execute(t_relaxation) == Presolvers::Status::Modified; ++round) {}

}

idol::AffExpr<idol::Var> idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::separation_objective(const PrimalPoint& t_decisions) const {

    // max sum_k d_k L'_k(xi) - M (violations of c = d), written as a minimization.
    AffExpr<Var> result;
    for (const auto& [d, L] : m_penalized_costs) {
        const double value = t_decisions.get(d);
        if (value != 0.) { result -= value * L; }
    }
    for (const auto& copy : m_copies) {
        const double value = t_decisions.get(copy.decision);
        if (copy.at_least_decision && value != 0.) { result += m_penalty * value * (1 - copy.var); }
        if (copy.at_most_decision && value != 1.) { result += m_penalty * (1. - value) * copy.var; }
    }
    return result;
}

idol::AffExpr<idol::Var> idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::cut_expression(const PrimalPoint& t_point) const {

    // sum_k d_k L'_k(xi^k) - M (violations of c^k = d), affine in d.
    AffExpr<Var> result;
    for (const auto& [d, L] : m_penalized_costs) {
        const double value = evaluate(L, t_point);
        if (value != 0.) { result += value * d; }
    }
    for (const auto& copy : m_copies) {
        const double value = std::round(t_point.get(copy.var));
        if (copy.at_least_decision && value < .5) { result -= m_penalty * copy.decision; }
        if (copy.at_most_decision && value > .5) { result -= m_penalty * (1 - copy.decision); }
    }
    return result;
}

bool idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::satisfies_bounds(const PrimalPoint& t_point) const {
    const double tolerance = get_tol_feasibility();
    for (const auto& var : m_restricted_variables) {
        const double value = t_point.get(var);
        if (value < m_separation->get_var_lb(var) - tolerance || value > m_separation->get_var_ub(var) + tolerance) {
            return false;
        }
    }
    return true;
}

bool idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::is_known(const PrimalPoint& t_point) const {
    const double tolerance = get_tol_feasibility();
    auto same = [&](const PrimalPoint& t_other) {
        for (const auto& var : m_separation->vars()) {
            if (std::abs(t_other.get(var) - t_point.get(var)) > tolerance) { return false; }
        }
        return true;
    };
    for (const auto& cut : m_cuts) { if (same(cut.point)) { return true; } }
    for (const auto& point : m_new_points) { if (same(point)) { return true; } }
    return false;
}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::add_row(Cut& t_cut) {
    t_cut.row = m_master->add_ctr(*m_eta - cut_expression(t_cut.point) >= 0.);
}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::share_information(SharedInformation& t_information) {
    m_shared_information = &t_information;
    m_shared_points.reset();
}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::receive_shared_points() {

    if (!m_shared_information) { return; }

    // A point is a point of the separation problem: it is only understood by the optimizers with the same variables.
    if (!m_shared_points) {
        std::string name = "Lagrangian cut generation points";
        for (const auto& var : m_separation->vars()) { name += ' ' + std::to_string(var.id()); }
        m_shared_points = m_shared_information->channel<PrimalPoint>(name).connect();
    }

    for (auto& point : m_shared_points->receive()) {
        if (!is_known(point)) {
            m_cuts.push_back({ std::move(point), std::nullopt, true });
        }
    }

}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::publish_new_points() {
    if (!m_shared_points) { return; }
    for (const unsigned int n = m_cuts.size() ; m_n_published_cuts < n ; ++m_n_published_cuts) {
        const auto& cut = m_cuts[m_n_published_cuts];
        if (!cut.is_received) { m_shared_points->publish(cut.point); }
    }
}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::synchronize_cuts() {
    for (auto& cut : m_cuts) {
        const bool is_valid = satisfies_bounds(cut.point);
        if (is_valid && !cut.row) {
            add_row(cut);
        } else if (!is_valid && cut.row) {
            m_master->remove(*cut.row);
            cut.row.reset();
        }
    }
}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::set_uncertainty_var_bounds(const Var& t_var, double t_lb, double t_ub) {
    if (!m_separation) {
        m_pending_uncertainty_var_bounds.emplace_back(t_var, t_lb, t_ub);
        return;
    }
    m_separation->set_var_lb(t_var, t_lb);
    m_separation->set_var_ub(t_var, t_ub);
    for (const auto& var : m_restricted_variables) { if (var.id() == t_var.id()) { return; } }
    m_restricted_variables.emplace_back(t_var);
}

std::optional<idol::TempCtr> idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::separate(const PrimalPoint& t_candidate) {

    // The decisions of the candidate, integer ones rounded.
    PrimalPoint decisions;
    for (const auto& d : m_decisions) {
        const double value = t_candidate.get(d);
        decisions.set(d, parent().get_var_type(d) == Continuous ? value : std::round(value));
    }
    const double eta = t_candidate.get(*m_eta);
    const double eps = 10. * get_tol_feasibility() * (is_inf(eta) ? 1. : std::max(1., std::abs(eta)));

    // The separation minimizes minus the value: with an early stop, it stops at a point whose cut exceeds eta + eps.
    auto& optimizer = m_separation->optimizer();
    const bool early_stop = m_first_violated_separation && !is_inf(eta);
    optimizer.set_param_best_obj_stop(early_stop ? -(eta + eps) : -Inf);
    m_separation->set_obj_expr(separation_objective(decisions));
    with_nested_resource_limits(*this, optimizer, [&] { m_separation->optimize(); });

    const auto status = m_separation->get_status();
    // Stopped by the limit: a feasible point whose cut is violated (the reason given by solvers differs).
    const bool stopped_early = early_stop && status == Feasible && -m_separation->get_best_obj() >= eta + eps;
    if (status == Infeasible) {
        m_separation_is_infeasible = true;
        return std::nullopt;
    }
    if (status == Unbounded || status == InfOrUnbnd) {
        throw Exception("The Lagrangian cut generation requires a bounded separation problem.");
    }
    if (status != Optimal && !stopped_early) {
        m_failure = m_separation->get_reason();
        return std::nullopt;
    }

    // The separation minimizes minus the value: S >= -best_obj is attained, U = -best_bound bounds it.
    auto point = save_primal(*m_separation);
    const double attained = -m_separation->get_best_obj();
    const double bound = -m_separation->get_best_bound();

    // With copies, a value below the least value of a point with c = d proves that Xi(d̂) is empty.
    if (!m_copies.empty() && !stopped_early && bound < m_value_lower_bound - eps) {
        m_separation_is_infeasible = true;
        return std::nullopt;
    }

    // Solved to optimality, the separation evaluates d̂, whether its cut is violated or not: c(d̂) + U bounds its value.
    if (!stopped_early) {
        const double value = evaluate(parent().get_obj_expr().affine(), decisions) + std::max(bound, attained);
        if (value < m_best_certified) {
            m_best_certified = value;
            m_solution = decisions;
        }
    }

    const double cut_at_candidate = evaluate(cut_expression(point), t_candidate);
    if (cut_at_candidate > eta + eps / 2.) {
        if (is_known(point) && ++m_n_repeated_cuts > 100) {
            m_failure = Numerical; // the master keeps returning candidates that violate an existing cut
            return std::nullopt;
        }
        auto cut = TempCtr(*m_eta - cut_expression(point) >= 0.);
        m_new_points.emplace_back(std::move(point));
        return cut;
    }

    // Every accepted candidate must be certified, or the incumbent of the master, hence its bound, would be invalid.
    if (stopped_early || bound > eta + eps) {
        m_failure = Numerical; // the separation did not close its gap
        return std::nullopt;
    }

    // A certified point that violates its copies: the penalty is too small for d̂ (or Xi(d̂) is empty).
    if (!is_exact()) {
        for (const auto& copy : m_copies) {
            const double c = std::round(point.get(copy.var)), d = decisions.get(copy.decision);
            if ((copy.at_least_decision && c < d - .5) || (copy.at_most_decision && c > d + .5)) {
                m_node_penalty = std::min(2. * m_node_penalty, m_big_M);
                break;
            }
        }
    }

    ++m_n_certified_candidates;
    return std::nullopt;
}

bool idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::initialize() {

    // A first cut: a point of P, separated at a point of D.
    m_is_initializing = true;
    m_master->set_var_lb(*m_eta, 0.);
    m_master->set_var_ub(*m_eta, 0.);
    with_nested_resource_limits(*this, m_master->optimizer(), [&] { m_master->optimize(); });
    m_is_initializing = false;

    // Read before the master is modified, which discards its solution.
    const auto status = m_master->get_status();
    const auto reason = m_master->get_reason();
    std::optional<PrimalPoint> candidate;
    if (status == Optimal || status == Feasible) {
        candidate = save_primal(*m_master);
    }
    m_master->set_var_lb(*m_eta, -Inf);
    m_master->set_var_ub(*m_eta, Inf);

    if (status == Infeasible) {
        report(Infeasible, Proved, Inf, Inf);
        return false;
    }
    if (!candidate) {
        report(Unknown, reason, Inf, -Inf);
        return false;
    }

    candidate->set(*m_eta, -Inf);
    const auto cut = separate(*candidate);
    if (m_separation_is_infeasible) {
        report(Unbounded, Proved, -Inf, -Inf);
        return false;
    }
    if (m_failure || !cut) {
        report(Unknown, m_failure.value_or(Numerical), Inf, -Inf);
        return false;
    }
    m_cuts.push_back({ std::move(m_new_points.back()), std::nullopt });
    m_new_points.clear();
    add_row(m_cuts.back());
    return true;
}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::report(SolutionStatus t_status, SolutionReason t_reason,
                                                                       double t_best_obj, double t_best_bound) {
    publish_new_points();
    set_status(t_status);
    set_reason(t_reason);
    set_best_obj(t_best_obj);
    set_best_bound(t_best_bound);
}

void idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::hook_optimize() {

    m_solution = PrimalPoint();
    m_best_certified = Inf;
    m_separation_is_infeasible = false;
    m_failure.reset();
    m_n_repeated_cuts = 0;
    m_n_certified_candidates = 0;
    m_new_points.clear();

    // The models and the generated points are kept between optimizations.
    // The penalty of the copies: the cuts are rows written with it, so that the master is rebuilt when it changes.
    const bool is_built = m_separation != nullptr;
    if (!is_built) {
        build_reformulation();
        for (const auto& [var, lb, ub] : m_pending_uncertainty_var_bounds) { set_uncertainty_var_bounds(var, lb, ub); }
        m_pending_uncertainty_var_bounds.clear();
    }
    const double penalty = m_adaptive_copy_penalty && !m_is_exact_required ? std::min(m_node_penalty, m_big_M) : m_big_M;
    if (!is_built || m_is_master_stale || penalty != m_penalty) {
        m_penalty = penalty;
        build_master(); // its cuts become rows again in synchronize_cuts
    }
    m_is_master_stale = false;
    receive_shared_points();
    synchronize_cuts();

    auto& master = m_master->optimizer();
    inherit_tolerances(*this, master);
    // The value of a node whose cuts share their first-stage decisions is that of these decisions only up to the gap of
    // the master: it is closed, so that an incumbent has the value of its decisions (as the separation, see above).
    master.set_tol_mip_relative_gap(0.);

    bool has_cut = false;
    for (const auto& cut : m_cuts) { has_cut = has_cut || cut.row.has_value(); }
    if (!has_cut && !initialize()) {
        return;
    }

    with_nested_resource_limits(*this, master, [&] { m_master->optimize(); });

    // A master unchanged since its last optimization may return its solution without calling the separation callback
    // (CPLEX does, e.g., when strong branching has just solved the same node): it is then separated here.
    while (m_n_certified_candidates == 0 && !m_separation_is_infeasible && !m_failure && m_master->get_status() == Optimal) {
        if (!separate(save_primal(*m_master))) {
            break;
        }
        for (auto& point : m_new_points) {
            m_cuts.push_back({ std::move(point), std::nullopt });
            add_row(m_cuts.back());
        }
        m_new_points.clear();
        with_nested_resource_limits(*this, master, [&] { m_master->optimize(); });
    }

    // Read before the master is modified, which discards its solution.
    const auto status = m_master->get_status();
    const auto master_reason = m_master->get_reason();
    // With copies, the bound of the master bounds min_d c(d) + S_M(d), which is the value of the problem only if no
    // Xi(d) is empty: this holds if it exceeds the trivial bound c_hi + r_hi - M of the decisions with an empty Xi(d).
    double master_bound = m_master->get_best_bound();
    const bool is_bound_valid = m_copies.empty() || (is_exact() && master_bound > m_trivial_bound);
    if (!is_bound_valid) { master_bound = -Inf; }
    const double best_bound = std::min(master_bound, m_best_certified);

    // The cuts generated in the callback become rows of the master.
    for (auto& point : m_new_points) {
        m_cuts.push_back({ std::move(point), std::nullopt });
        add_row(m_cuts.back());
    }
    m_new_points.clear();

    if (m_separation_is_infeasible) {
        report(Unbounded, Proved, -Inf, -Inf);
        return;
    }
    if (status == Infeasible) {
        report(Infeasible, Proved, Inf, Inf);
        return;
    }
    if (m_failure) {
        report(is_pos_inf(m_best_certified) ? Unknown : Feasible, *m_failure, m_best_certified, best_bound);
        return;
    }
    if (m_best_certified <= get_param_best_obj_stop()) {
        report(Feasible, ObjLimit, m_best_certified, best_bound);
        return;
    }
    if (status == Optimal && is_bound_valid && !is_pos_inf(m_best_certified)) {
        report(Optimal, Proved, m_best_certified, best_bound);
        return;
    }
    report(is_pos_inf(m_best_certified) ? Unknown : Feasible, master_reason == Proved ? NotSpecified : master_reason, m_best_certified, best_bound);

}

std::vector<idol::Optimizers::Robust::CutGenerationInterface::ActiveCut>
idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::active_cuts() const {
    std::vector<ActiveCut> result;
    for (const auto& cut : m_cuts) {
        if (cut.row) {
            result.push_back({ cut.point, std::nullopt });
        }
    }
    return result;
}

std::optional<std::vector<unsigned int>>
idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::compute_iis_of_cuts(double t_time_limit) const {

    if (get_status() != Optimal || !m_master) {
        return std::nullopt;
    }

    // The master with its cuts as rows and its objective cut off just below its bound is infeasible (as a MILP).
    const double value = get_best_bound();
    const double cutoff = value - std::max(1e-4 * (1. + std::abs(value)), 10. * m_master->optimizer().get_tol_mip_absolute_gap());

    Model infeasible = m_master->copy();
    infeasible.add_ctr(m_master->get_obj_expr().affine() <= cutoff);
    infeasible.use(*m_master_optimizer_factory); // without the separation callback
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

double idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::get_var_primal(const Var& t_var) const {
    return m_solution.get(t_var);
}

unsigned int idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration::get_n_solutions() const {
    return get_status() == Optimal || get_status() == Feasible ? 1 : 0;
}
