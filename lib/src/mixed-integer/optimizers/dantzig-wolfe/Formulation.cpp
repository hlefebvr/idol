//
// Created by henri on 31.10.23.
//
#include <utility>
#include <algorithm>

#include "idol/mixed-integer/optimizers/dantzig-wolfe/Formulation.h"
#include "idol/mixed-integer/modeling/objects/Env.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include "idol/mixed-integer/modeling/constraints/TempCtr.h"

idol::DantzigWolfe::Formulation::Formulation(const idol::Model &t_original_formulation,
                                             const idol::Annotation<unsigned int>& t_decomposition)
    : m_original_formulation(t_original_formulation),
      m_decomposition(t_decomposition),
      m_master(t_original_formulation.env())
{

    unsigned int n_sub_problems = compute_n_sub_problems(t_original_formulation);

    set_decomposition_by_var(t_original_formulation);

    initialize_sub_problems(n_sub_problems);
    m_master.inherit_presolve_info(t_original_formulation);
    for (auto& sub_problem : m_sub_problems) {
        sub_problem.inherit_presolve_info(t_original_formulation);
    }
    initialize_generation_patterns(n_sub_problems);
    initialize_pools(n_sub_problems);
    initialize_present_generators(n_sub_problems);

    dispatch_variables(t_original_formulation);
    dispatch_constraints(t_original_formulation);
    dispatch_objective_function(t_original_formulation);

}

unsigned int idol::DantzigWolfe::Formulation::compute_n_sub_problems(const Model& t_original_formulation) {

    std::optional<unsigned int> n_sub_problems;

    for (const auto& ctr : t_original_formulation.ctrs()) {

        const unsigned int sub_problem_id = ctr.get(m_decomposition);

        if (sub_problem_id == MasterId) {
            continue;
        }

        if (!n_sub_problems.has_value()) {
            n_sub_problems = sub_problem_id;
            continue;
        }

        if (sub_problem_id >= n_sub_problems.value()) {
            n_sub_problems = sub_problem_id;
        }

    }

    for (const auto& var : t_original_formulation.vars()) {

        const unsigned int sub_problem_id = var.get(m_decomposition);

        if (sub_problem_id == MasterId) {
            continue;
        }

        if (!n_sub_problems.has_value()) {
            n_sub_problems = sub_problem_id;
            continue;
        }

        if (sub_problem_id >= n_sub_problems.value()) {
            n_sub_problems = sub_problem_id;
        }

    }

    return n_sub_problems.has_value() ? ++n_sub_problems.value() : 0; // ++ because indices start at 0
}

void idol::DantzigWolfe::Formulation::set_decomposition_by_var(const Model& t_original_formulation) {

    const auto set_decomposition_by_var = [this](const Var &t_var, unsigned int t_sub_problem_id) {

        if (t_sub_problem_id == MasterId) { return; }

        const unsigned int current_sub_problem_id = t_var.get(m_decomposition);

        if (current_sub_problem_id != MasterId && current_sub_problem_id != t_sub_problem_id) {
            throw Exception("Impossible decomposition.");
        }

        t_var.set(m_decomposition, t_sub_problem_id);
    };

    for (const auto &ctr: t_original_formulation.ctrs()) {

        const unsigned int sub_problem_id = ctr.get(m_decomposition);

        const auto &row = t_original_formulation.get_ctr_row(ctr);

        for (const auto &[var, constant]: row) {
            set_decomposition_by_var(var, sub_problem_id);
        }

    }

}

void idol::DantzigWolfe::Formulation::initialize_sub_problems(unsigned int t_n_sub_problems) {

    auto& env = m_master.env();

    m_sub_problems.reserve(t_n_sub_problems);
    for (unsigned int i = 0 ; i < t_n_sub_problems ; ++i) {
        m_sub_problems.emplace_back(env);
    }

}

void idol::DantzigWolfe::Formulation::initialize_generation_patterns(unsigned int t_n_sub_problems) {

    m_generation_patterns = std::vector<GenerationPattern<Var>>(t_n_sub_problems);

}

void idol::DantzigWolfe::Formulation::initialize_pools(unsigned int t_n_sub_problems) {

    m_pools = std::vector<GeneratorPool<Var>>(t_n_sub_problems);
    m_generator_fingerprints.resize(t_n_sub_problems);
    m_point_upper_multiplicities.resize(t_n_sub_problems, Inf);

}

void idol::DantzigWolfe::Formulation::initialize_present_generators(unsigned int t_n_sub_problems) {

    m_present_generators = std::vector<PresentGeneratorsList>(t_n_sub_problems);

}

void idol::DantzigWolfe::Formulation::dispatch_variables(const Model& t_original_formulation) {

    for (const auto& var : t_original_formulation.vars()) {

        const double lb = t_original_formulation.get_var_lb(var);
        const double ub = t_original_formulation.get_var_ub(var);
        const VarType type = t_original_formulation.get_var_type(var);

        auto& model = get_model(var);

        if (model.has(var)) {
            continue;
        }

        model.add(var, TempVar(lb, ub, type, 0., LinExpr<Ctr>()));

    }

}

void idol::DantzigWolfe::Formulation::dispatch_constraints(const idol::Model &t_original_formulation) {

    for (const auto& ctr : t_original_formulation.ctrs()) {

        const unsigned int sub_problem_id = ctr.get(m_decomposition);
        const auto& row = t_original_formulation.get_ctr_row(ctr);
        const double rhs = t_original_formulation.get_ctr_rhs(ctr);
        const auto type = t_original_formulation.get_ctr_type(ctr);

        if (sub_problem_id == MasterId) {
            dispatch_linking_constraint(ctr, row, type, rhs);
        } else {
            m_sub_problems[sub_problem_id].add(ctr, TempCtr(LinExpr<Var>(row), type, rhs));
        }

    }

}

void idol::DantzigWolfe::Formulation::dispatch_linking_constraint(const idol::Ctr &t_original_ctr,
                                                                  const idol::LinExpr<Var> &t_row,
                                                                  idol::CtrType t_type,
                                                                  double t_rhs) {

    const unsigned int n_sub_problems = m_sub_problems.size();

    auto [master_part, sub_problem_parts] = decompose_expression(t_row);

    m_master.add(t_original_ctr, TempCtr(std::move(master_part), t_type, t_rhs));

    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
        m_generation_patterns[i].linear().set(t_original_ctr, std::move(sub_problem_parts[i]));
    }

}

std::pair<idol::LinExpr<idol::Var>, std::vector<idol::LinExpr<idol::Var>>>
idol::DantzigWolfe::Formulation::decompose_expression(const LinExpr<Var> &t_linear) {

    const unsigned int n_sub_problems = m_sub_problems.size();

    LinExpr<Var> master_part;
    std::vector<LinExpr<Var>> sub_problem_parts(n_sub_problems);

    for (const auto& [var, constant] : t_linear) {

        const unsigned int sub_problem_id = var.get(m_decomposition);

        if (sub_problem_id == MasterId) {
            master_part += constant * var;
            continue;
        }

        sub_problem_parts[sub_problem_id] += constant * var;

    }

    return std::make_pair(
            std::move(master_part),
            std::move(sub_problem_parts)
    );

}

void idol::DantzigWolfe::Formulation::dispatch_objective_function(const idol::Model &t_original_formulation) {

    const unsigned int n_subproblems = m_sub_problems.size();

    const auto& objective = t_original_formulation.get_obj_expr();

    auto [master_part, sub_problem_parts] = decompose_expression(objective.affine().linear());

    m_master.set_obj_expr(AffExpr(std::move(master_part)) += objective.affine().constant());

    for (unsigned int i = 0 ; i < n_subproblems ; ++i) {
        m_generation_patterns[i].constant() += std::move(sub_problem_parts[i]);
    }

}

idol::Model &idol::DantzigWolfe::Formulation::get_model(const idol::Var &t_var) {
    const unsigned int sub_problem_id = t_var.get(m_decomposition);
    return sub_problem_id == MasterId ? m_master : m_sub_problems[sub_problem_id];
}

const idol::Model &idol::DantzigWolfe::Formulation::get_model(const idol::Var &t_var) const {
    const unsigned int sub_problem_id = t_var.get(m_decomposition);
    return sub_problem_id == MasterId ? m_master : m_sub_problems[sub_problem_id];
}

idol::Model &idol::DantzigWolfe::Formulation::get_model(const idol::Ctr &t_ctr) {
    const unsigned int sub_problem_id = t_ctr.get(m_decomposition);
    return sub_problem_id == MasterId ? m_master : m_sub_problems[sub_problem_id];
}

const idol::Model &idol::DantzigWolfe::Formulation::get_model(const idol::Ctr &t_ctr) const {
    const unsigned int sub_problem_id = t_ctr.get(m_decomposition);
    return sub_problem_id == MasterId ? m_master : m_sub_problems[sub_problem_id];
}

void idol::DantzigWolfe::Formulation::add_aggregation_constraint(unsigned int t_sub_problem_id,
                                                                 double t_lower_multiplicity,
                                                                 double t_upper_multiplicity) {

    auto& env = m_master.env();
    m_point_upper_multiplicities[t_sub_problem_id] =
        std::min(m_point_upper_multiplicities[t_sub_problem_id], t_upper_multiplicity);
    const double tol_feasibility = m_original_formulation.env().get_tol_feasibility();

    if (!equals(t_lower_multiplicity, 0., tol_feasibility) && !is_neg_inf(t_lower_multiplicity)) {

        Ctr lower(env, GreaterOrEqual, t_lower_multiplicity);
        m_master.add(lower);
        m_generation_patterns[t_sub_problem_id].linear().set(lower, 1);

    }

    if (!is_pos_inf(t_upper_multiplicity)) {

        Ctr upper(env, LessOrEqual, t_upper_multiplicity);
        m_master.add(upper);
        m_generation_patterns[t_sub_problem_id].linear().set(upper, 1);

    }

}

void idol::DantzigWolfe::Formulation::generate_column(unsigned int t_sub_problem_id,
                                                      idol::PrimalPoint t_generator) {

    if (t_generator.status() == Unbounded) {
        throw Exception("Trying to generate a recession ray as an ordinary point column.");
    }

    if (m_point_upper_multiplicities[t_sub_problem_id] <= 1.) {
        if (const auto* existing = find_matching_generator(t_sub_problem_id, t_generator)) {
            if (!m_master.has(existing->first)) {
                activate_column(t_sub_problem_id, existing->first, existing->second);
            }
            return;
        }
    }

    auto generated = m_generation_patterns[t_sub_problem_id](t_generator);

    auto alpha = m_master.add_var(0.,
                                Inf,
                                Continuous,
                                std::move(generated.constant()),
                                std::move(generated.linear())
                                );

    auto& pool = m_pools[t_sub_problem_id];
    auto& present_generators = m_present_generators[t_sub_problem_id];

    pool.add(alpha, std::move(t_generator));
    m_generator_fingerprints[t_sub_problem_id].insert(generator_fingerprint(pool.last_inserted()));
    present_generators.emplace_back(alpha, pool.last_inserted());

}

bool idol::DantzigWolfe::Formulation::add_generator_to_pool(unsigned int t_sub_problem_id, idol::PrimalPoint t_generator) {

    if (find_matching_generator(t_sub_problem_id, t_generator)) {
        return false;
    }

    auto& pool = m_pools[t_sub_problem_id];
    pool.add(Var(m_master.env(), 0., Inf, Continuous, 0.), std::move(t_generator));
    m_generator_fingerprints[t_sub_problem_id].insert(generator_fingerprint(pool.last_inserted()));

    return true;
}

void idol::DantzigWolfe::Formulation::generate_ray(unsigned int t_sub_problem_id, idol::PrimalPoint t_ray) {

    if (t_ray.status() != Unbounded) {
        throw Exception("Trying to generate a ray from a point which is not marked as unbounded.");
    }

    if (!is_recession_direction(t_ray, t_sub_problem_id)) {
        throw Exception("Trying to generate an invalid recession direction.");
    }

    if (const auto* existing = find_matching_generator(t_sub_problem_id, t_ray)) {
        if (!m_master.has(existing->first)) {
            activate_column(t_sub_problem_id, existing->first, existing->second);
        }
        return;
    }

    auto generated = m_generation_patterns[t_sub_problem_id].generate_direction(t_ray);

    auto alpha = m_master.add_var(0.,
                                  Inf,
                                  Continuous,
                                  std::move(generated.constant()),
                                  std::move(generated.linear()));

    auto& pool = m_pools[t_sub_problem_id];
    auto& present_generators = m_present_generators[t_sub_problem_id];

    pool.add(alpha, std::move(t_ray));
    m_generator_fingerprints[t_sub_problem_id].insert(generator_fingerprint(pool.last_inserted()));
    present_generators.emplace_back(alpha, pool.last_inserted());

}

std::size_t idol::DantzigWolfe::Formulation::generator_fingerprint(const PrimalPoint& t_generator) const {
    std::size_t result = t_generator.status() == Unbounded ? 1 : 0;
    for (const auto& [var, value] : t_generator) {
        result += impl::hash_val(var.id(), value);
    }
    return result;
}

const std::pair<idol::Var, idol::PrimalPoint>*
idol::DantzigWolfe::Formulation::find_matching_generator(unsigned int t_sub_problem_id,
                                                         const PrimalPoint& t_generator) const {
    if (!m_generator_fingerprints[t_sub_problem_id].contains(generator_fingerprint(t_generator))) {
        return nullptr;
    }

    const bool is_ray = t_generator.status() == Unbounded;
    for (const auto& entry : m_pools[t_sub_problem_id].values()) {
        const auto& candidate = entry.second;
        if ((candidate.status() == Unbounded) != is_ray || candidate.size() != t_generator.size()) {
            continue;
        }
        bool matches = true;
        for (const auto& [coordinate, value] : t_generator) {
            if (candidate.get(coordinate) != value) {
                matches = false;
                break;
            }
        }
        if (matches) { return &entry; }
    }
    return nullptr;
}

double idol::DantzigWolfe::Formulation::compute_reduced_cost(unsigned int t_sub_problem_id,
                                                             const idol::DualPoint &t_master_dual,
                                                             const idol::PrimalPoint &t_generator) {

    if (t_generator.status() == Unbounded) {
        throw Exception("Trying to compute an ordinary point reduced cost for a recession ray.");
    }

    double result = 0.;

    const auto& generation_pattern = m_generation_patterns[t_sub_problem_id];

    for (const auto &[ctr, constant] : generation_pattern.linear()) {
        const double dual_val = t_master_dual.get(ctr);
        if (is_zero(dual_val, Tolerance::Sparsity)) {
            continue;
        }
        result += evaluate(constant, t_generator) * -dual_val;
    }

    result += evaluate(generation_pattern.constant(), t_generator);

    return result;

}

void idol::DantzigWolfe::Formulation::activate_column(unsigned int t_sub_problem_id,
                                                      const Var& t_var,
                                                      const PrimalPoint& t_generator) {
    auto generated = t_generator.status() == Unbounded ?
        m_generation_patterns[t_sub_problem_id].generate_direction(t_generator) :
        m_generation_patterns[t_sub_problem_id](t_generator);

    m_master.add(t_var, TempVar(0., Inf, Continuous,
                                std::move(generated.constant()),
                                std::move(generated.linear())));
    m_present_generators[t_sub_problem_id].emplace_back(t_var, t_generator);
}

unsigned int idol::DantzigWolfe::Formulation::activate_improving_columns(unsigned int t_sub_problem_id,
                                                                          const DualPoint& t_master_dual,
                                                                          bool t_use_farkas,
                                                                          unsigned int t_max_columns,
                                                                          double t_tolerance) {
    unsigned int activated = 0;
    AffExpr<Var> farkas_objective;
    if (t_use_farkas) {
        farkas_objective = compute_sub_problem_objective(t_sub_problem_id, t_master_dual, true);
    }
    for (const auto& [var, generator] : m_pools[t_sub_problem_id].values()) {
        if (activated >= t_max_columns) { break; }
        if (m_master.has(var)) { continue; }

        const bool is_ray = generator.status() == Unbounded;
        double reduced_cost;
        if (is_ray) {
            reduced_cost = compute_ray_reduced_cost(t_sub_problem_id, t_master_dual, generator, t_use_farkas);
        } else if (t_use_farkas) {
            reduced_cost = evaluate(farkas_objective, generator);
        } else {
            reduced_cost = compute_reduced_cost(t_sub_problem_id, t_master_dual, generator);
        }

        if (reduced_cost >= -t_tolerance) { continue; }
        if (is_ray ? !is_recession_direction(generator, t_sub_problem_id) :
                     !is_feasible(generator, t_sub_problem_id)) { continue; }

        activate_column(t_sub_problem_id, var, generator);
        ++activated;
    }
    return activated;
}

double idol::DantzigWolfe::Formulation::compute_sub_problem_variable_cost(
        unsigned int t_sub_problem_id,
        const idol::DualPoint& t_master_dual,
        const idol::Var& t_var) const {

    const auto& generation_pattern = m_generation_patterns[t_sub_problem_id];
    double result = generation_pattern.constant().linear().get(t_var);
    for (const auto& [ctr, coefficient] : generation_pattern.linear()) {
        result -= t_master_dual.get(ctr) * coefficient.linear().get(t_var);
    }
    return result;
}

double idol::DantzigWolfe::Formulation::compute_ray_reduced_cost(unsigned int t_sub_problem_id,
                                                                 const idol::DualPoint &t_master_dual,
                                                                 const idol::PrimalPoint &t_ray,
                                                                 bool t_use_farkas) {

    const auto& generation_pattern = m_generation_patterns[t_sub_problem_id];
    double result = 0.;

    for (const auto& [ctr, coefficient] : generation_pattern.linear()) {
        const double dual_val = t_master_dual.get(ctr);
        if (is_zero(dual_val, Tolerance::Sparsity)) {
            continue;
        }
        result -= dual_val * evaluate(coefficient.linear(), t_ray);
    }

    if (!t_use_farkas) {
        result += evaluate(generation_pattern.constant().linear(), t_ray);
    }

    return result;

}

idol::AffExpr<idol::Var>
idol::DantzigWolfe::Formulation::compute_sub_problem_objective(unsigned int t_sub_problem_id,
                                                               const idol::DualPoint &t_master_dual,
                                                               bool t_use_farkas) const {
    AffExpr<Var> objective;

    const auto& generation_pattern = m_generation_patterns[t_sub_problem_id];

    for (const auto &[ctr, constant] : generation_pattern.linear()) {
        const double dual_val = t_master_dual.get(ctr);
        if (is_zero(dual_val, Tolerance::Sparsity)) {
            continue;
        }
        objective += constant * -dual_val;
    }

    if (!t_use_farkas) {
        objective += generation_pattern.constant();
    }

    return objective;
}

void idol::DantzigWolfe::Formulation::update_sub_problem_objective(unsigned int t_sub_problem_id,
                                                                   const idol::DualPoint &t_master_dual,
                                                                   bool t_use_farkas) {

    auto objective = compute_sub_problem_objective(t_sub_problem_id, t_master_dual, t_use_farkas);

    m_sub_problems[t_sub_problem_id].set_obj_expr(std::move(objective));
}

double idol::DantzigWolfe::Formulation::get_original_space_var_primal(const idol::Var &t_var,
                                                                      const idol::PrimalPoint &t_master_primal) const {

    const unsigned int sub_problem_id = t_var.get(m_decomposition);

    if (sub_problem_id == MasterId) {
        return t_master_primal.get(t_var);
    }

    double result = 0;
    for (const auto& [alpha, generator] : m_present_generators[sub_problem_id]) {
        const double alpha_val = t_master_primal.get(alpha);
        if (alpha_val > Tolerance::Sparsity) {
            result += alpha_val * generator.get(t_var);
        }
    }

    return result;

}

idol::PrimalPoint idol::DantzigWolfe::Formulation::build_original_space_solution(const PrimalPoint& t_master_primal) const {

    PrimalPoint result = t_master_primal;

    for (unsigned int sub_problem_id = 0 ; sub_problem_id < m_sub_problems.size(); ++sub_problem_id) {
        for (const auto& [alpha, generator] : m_present_generators[sub_problem_id]) {
            const double alpha_val = t_master_primal.get(alpha);
            if (alpha_val > Tolerance::Sparsity) {
                result += alpha_val * generator;
            }
        }
    }

    return result;
}

idol::PrimalPoint idol::DantzigWolfe::Formulation::build_original_space_ray(const PrimalPoint& t_master_ray) const {

    PrimalPoint result = t_master_ray;
    result.set_status(Unbounded);
    result.set_reason(t_master_ray.reason());
    result.set_objective_value(-Inf);

    for (unsigned int sub_problem_id = 0 ; sub_problem_id < m_sub_problems.size(); ++sub_problem_id) {
        for (const auto& [alpha, generator] : m_present_generators[sub_problem_id]) {
            const double alpha_val = t_master_ray.get(alpha);
            if (!is_zero(alpha_val, Tolerance::Sparsity)) {
                result += alpha_val * generator;
            }
        }
    }

    return result;
}

void idol::DantzigWolfe::Formulation::update_var_lb(const idol::Var &t_var, double t_lb, bool t_hard, bool t_remove_infeasible_columns) {

    const unsigned int sub_problem_id = t_var.get(m_decomposition);

    if (sub_problem_id == MasterId) {
        m_master.set_var_lb(t_var, t_lb);
        return;
    }

    const double tol_feasibility = m_original_formulation.optimizer().get_tol_feasibility();

    if (t_remove_infeasible_columns) {
        remove_column_if(sub_problem_id, [&](const Var &t_object, const PrimalPoint &t_generator)-> bool {
            const double value = t_generator.get(t_var);
            if (t_generator.status() == Unbounded) {
                const double ub = sub_problem(sub_problem_id).get_var_ub(t_var);
                return is_neg_inf(t_lb) ? false : is_pos_inf(ub) ? value < -tol_feasibility : !is_zero(value, tol_feasibility);
            }
            return !is(value, GreaterOrEqual, t_lb, tol_feasibility);
        });
    }

    if (t_hard) {
        sub_problem(sub_problem_id).set_var_lb(t_var, t_lb);
        return;
    }

    apply_sub_problem_bound_on_master(true, t_var, sub_problem_id, t_lb);
}

void idol::DantzigWolfe::Formulation::update_var_ub(const idol::Var &t_var, double t_ub, bool t_hard, bool t_remove_infeasible_columns) {

    const unsigned int sub_problem_id = t_var.get(m_decomposition);

    if (sub_problem_id == MasterId) {
        m_master.set_var_ub(t_var, t_ub);
        return;
    }

    const double tol_feasibility = m_original_formulation.optimizer().get_tol_feasibility();

    if (t_remove_infeasible_columns) {
        remove_column_if(sub_problem_id, [&](const Var &t_object, const PrimalPoint &t_generator)-> bool {
            const double value = t_generator.get(t_var);
            if (t_generator.status() == Unbounded) {
                const double lb = sub_problem(sub_problem_id).get_var_lb(t_var);
                return is_pos_inf(t_ub) ? false : is_neg_inf(lb) ? value > tol_feasibility : !is_zero(value, tol_feasibility);
            }
            return !is(value, LessOrEqual, t_ub, tol_feasibility);
        });
    }

    if (t_hard) {
        sub_problem(sub_problem_id).set_var_ub(t_var, t_ub);
        return;
    }

    apply_sub_problem_bound_on_master(false, t_var, sub_problem_id, t_ub);
}

void idol::DantzigWolfe::Formulation::apply_sub_problem_bound_on_master(bool t_is_lb,
                                                                        const idol::Var &t_var,
                                                                        unsigned int t_sub_problem_id, double t_value) {

    auto& applied_bounds = t_is_lb ? m_soft_branching_lower_bound_constraints : m_soft_branching_upper_bound_constraints;
    const auto it = applied_bounds.find(t_var);

    if (it == applied_bounds.end()) { // Create a new constraint

        auto expanded = reformulate_sub_problem_variable(t_var, t_sub_problem_id);
        const CtrType type = t_is_lb ? GreaterOrEqual : LessOrEqual;

        Ctr bound_constraint(m_master.env(), Equal, 0);

        m_master.add(bound_constraint, TempCtr(LinExpr(expanded), type, t_value));
        m_generation_patterns[t_sub_problem_id].linear().set(bound_constraint, t_var);

        applied_bounds.emplace(t_var, bound_constraint);

        return;
    }

    m_master.set_ctr_rhs(it->second, t_value);
}

idol::LinExpr<idol::Var> idol::DantzigWolfe::Formulation::reformulate_sub_problem_variable(const idol::Var &t_var,
                                                                                           unsigned int t_sub_problem_id) {

    LinExpr<Var> result;

    for (const auto& [alpha, generator] : m_present_generators[t_sub_problem_id]) {
        result += generator.get(t_var) * alpha;
    }

    return result;
}

void idol::DantzigWolfe::Formulation::remove_column_if(unsigned int t_sub_problem_id,
                       const std::function<bool(const Var &, const PrimalPoint &)> &t_indicator_for_removal) {

    auto& present_generators = m_present_generators[t_sub_problem_id];
    auto it = present_generators.begin();
    const auto end = present_generators.end();

    while (it != end) {
        const auto& [column_variable, ptr_to_column] = *it;
        if (t_indicator_for_removal(column_variable, ptr_to_column)) {
            m_master.remove(column_variable);
            it = present_generators.erase(it);
        } else {
            ++it;
        }
    }

}

void idol::DantzigWolfe::Formulation::update_obj(const idol::QuadExpr<idol::Var> &t_expr) {

    const unsigned int n_sub_problems = m_sub_problems.size();

    auto [master_part, sub_problem_parts] = decompose_expression(t_expr.affine().linear());

    m_master.set_obj_expr(AffExpr(std::move(master_part)) + t_expr.affine().constant());

    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {

        for (const auto& [var, generator] : m_present_generators[i]) {
            m_master.set_var_obj(var, evaluate(sub_problem_parts[i], generator));
        }

        m_generation_patterns[i].constant() = std::move(sub_problem_parts[i]);

    }
}


void idol::DantzigWolfe::Formulation::update_var_obj(const idol::Var &t_var, double t_obj) {

    const unsigned int sub_problem_id = t_var.get(m_decomposition);

    if (sub_problem_id == MasterId) {
        m_master.set_var_obj(t_var, t_obj);
        return;
    }

    throw Exception("Updating objective of sub-problem's variable is not implemented.");
}


void idol::DantzigWolfe::Formulation::clean_up(unsigned int t_sub_problem_id, double t_ratio, const PrimalPoint& t_master_solution, bool t_keep_active_columns) {

    auto& pool = m_pools[t_sub_problem_id];
    auto& present_generators = m_present_generators[t_sub_problem_id];
    const auto n_to_remove = (unsigned int) ((t_keep_active_columns ? present_generators.size() : pool.size()) * (1. - t_ratio));
    unsigned int n_removed = 0;

    if (t_keep_active_columns) {
        for (auto it = present_generators.begin(); it != present_generators.end() && n_removed < n_to_remove; ) {
            if (t_master_solution.get(it->first) > 0) {
                ++it;
                continue;
            }
            m_master.remove(it->first);
            it = present_generators.erase(it);
            ++n_removed;
        }
        return;
    }

    present_generators.clear();
    std::list<Var> to_remove;

    for (auto it = pool.values().begin(), end = pool.values().end() ; it != end ; ) {

        const auto& var = it->first;
        const bool is_already_in_master = m_master.has(var);
        const bool done_removing = n_removed >= n_to_remove;

        if (done_removing) {

            if (is_already_in_master) {
                present_generators.emplace_back(var, it->second);
            }

            ++it;
            continue;

        }

        if (is_already_in_master) {

            to_remove.push_back(var);

        }

        it = pool.erase(it);
        ++n_removed;

    }

    for (const auto& var : to_remove) {
        m_master.remove(var);
    }

    m_generator_fingerprints[t_sub_problem_id].clear();
    for (const auto& [var, generator] : pool.values()) {
        m_generator_fingerprints[t_sub_problem_id].insert(generator_fingerprint(generator));
    }

}

void idol::DantzigWolfe::Formulation::add(const idol::Var &t_var,
                                          double t_lb,
                                          double t_ub,
                                          idol::VarType t_type,
                                          const idol::LinExpr<Ctr> &t_column) {

    throw Exception("TODO Was using Column::obj");
    /*
    const auto sub_problem_id = t_var.get(m_decomposition);

    if (sub_problem_id == MasterId) {
        m_master.add(t_var, TempVar(t_lb, t_ub, t_type, Column(t_column)));
        return;
    }

    m_sub_problems[sub_problem_id].add(t_var, TempVar(t_lb, t_ub, t_type, Column(t_column)));
    */
}

void idol::DantzigWolfe::Formulation::add(const idol::Ctr &t_ctr, idol::CtrType t_type, const idol::LinExpr<Var> &t_row, double t_rhs) {

    const auto sub_problem_id = t_ctr.get(m_decomposition);

    if (sub_problem_id != MasterId) {

        // This was using Row and Constant
        throw Exception("Adding a constraint to the sub-problem is not implemented");

        /*
        remove_column_if(sub_problem_id, [&](const Var& t_alpha, const PrimalPoint& t_generator) {
            return t_row.is_violated(t_generator, t_type);
        });

        m_sub_problems[sub_problem_id].add(t_ctr, TempCtr(Row(t_row), t_type));

        return;
        */
    }

    const unsigned int n_sub_problems = m_sub_problems.size();
    auto [master_part, sub_problem_parts] = decompose_expression(t_row);

    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
        for (const auto& [var, generator] : m_present_generators[i]) {
            master_part += evaluate(sub_problem_parts[i], generator) * var; // Adds exising generator to constraint
        }
        m_generation_patterns[i].linear().set(t_ctr, std::move(sub_problem_parts[i]));
    }

    m_master.add(t_ctr, TempCtr(std::move(master_part), t_type, t_rhs));

}

void idol::DantzigWolfe::Formulation::remove(const idol::Var &t_var) {

    const auto sub_problem_id = t_var.get(m_decomposition);

    if (sub_problem_id != MasterId) {
        m_generation_patterns[sub_problem_id].constant().linear().remove(t_var);
        m_sub_problems[sub_problem_id].remove(t_var);
        return;
    }

    m_master.remove(t_var);

}

void idol::DantzigWolfe::Formulation::remove(const idol::Ctr &t_ctr) {

    const auto sub_problem_id = t_ctr.get(m_decomposition);

    if (sub_problem_id == MasterId) {
        m_master.remove(t_ctr);
        const unsigned int n_sub_problems = m_sub_problems.size();
        for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
            m_generation_patterns[i].linear().remove(t_ctr);
        }
        return;
    }

    m_sub_problems[sub_problem_id].remove(t_ctr);
    m_generation_patterns[sub_problem_id].linear().remove(t_ctr);

}

unsigned int idol::DantzigWolfe::Formulation::get_n_present_generators() const {

    unsigned int result = 0;

    for (unsigned int i = 0, n = n_sub_problems() ; i < n ; ++i) {
        result += m_present_generators[i].size();
    }

    return result;
}

void idol::DantzigWolfe::Formulation::load_columns_from_pool() {

    const unsigned int n_sub_problems = m_sub_problems.size();

    for (unsigned int sub_problem_id = 0 ; sub_problem_id < n_sub_problems ; ++sub_problem_id) {

        for (const auto& [var, generator] : m_pools[sub_problem_id].values()) {

            const bool is_ray = generator.status() == Unbounded;
            const bool is_valid = is_ray ? is_recession_direction(generator, sub_problem_id) : is_feasible(generator, sub_problem_id);

            if (!m_master.has(var) && is_valid) {
                activate_column(sub_problem_id, var, generator);
            }

        }

    }

}

bool idol::DantzigWolfe::Formulation::is_recession_direction(const idol::PrimalPoint &t_ray,
                                                              unsigned int t_sub_problem_id) const {

    const auto& model = m_sub_problems[t_sub_problem_id];
    const double tolerance = m_original_formulation.optimizer().get_tol_feasibility();

    for (const auto& var : model.vars()) {
        const double lb = model.get_var_lb(var);
        const double ub = model.get_var_ub(var);
        const double value = t_ray.get(var);

        if (!is_neg_inf(lb) && !is_pos_inf(ub)) {
            if (!is_zero(value, tolerance)) { return false; }
        } else if (!is_neg_inf(lb)) {
            if (value < -tolerance) { return false; }
        } else if (!is_pos_inf(ub)) {
            if (value > tolerance) { return false; }
        }
    }

    for (const auto& ctr : model.ctrs()) {
        const double lhs = evaluate(model.get_ctr_row(ctr), t_ray);
        if (!is(lhs, model.get_ctr_type(ctr), 0., tolerance)) {
            return false;
        }
    }

    return true;
}

bool
idol::DantzigWolfe::Formulation::is_feasible(const idol::PrimalPoint &t_primal, unsigned int t_sub_problem_id) {

    const auto& model = m_sub_problems[t_sub_problem_id];
    const double tol_feasibility = m_original_formulation.optimizer().get_tol_feasibility();

    // Check bounds
    for (const auto& var : model.vars()) {

        const double lb = model.get_var_lb(var);
        const double ub = model.get_var_ub(var);
        const double value = t_primal.get(var);

        if (
                !is(value, GreaterOrEqual, lb, tol_feasibility)
                ||
                !is(value, LessOrEqual, ub, tol_feasibility)
            ) {
            return false;
        }

    }

    // Check constraints
    for (const auto& ctr : model.ctrs()) {

        const auto& row = model.get_ctr_row(ctr);
        const double lhs = evaluate(row, t_primal);
        const double rhs = model.get_ctr_rhs(ctr);
        const auto& type = model.get_ctr_type(ctr);

        if (!is(lhs, type, rhs, tol_feasibility)) {
            return false;
        }

    }

    return true;
}

void idol::DantzigWolfe::Formulation::add_sub_problem() {
    m_sub_problems.emplace_back(m_master.env());
    m_generation_patterns.emplace_back();
    m_pools.emplace_back();
    m_generator_fingerprints.emplace_back();
    m_point_upper_multiplicities.push_back(Inf);
    m_present_generators.emplace_back();
}

const idol::GenerationPattern<idol::Var> &
idol::DantzigWolfe::Formulation::generation_pattern(const idol::Var &t_var) const {
    const unsigned int sub_problem_id = t_var.get(m_decomposition);
    if (sub_problem_id == MasterId) {
        throw Exception("Master variable does not have a generation pattern.");
    }
    return m_generation_patterns[sub_problem_id];
}
