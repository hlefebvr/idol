//
// Created by henri on 31.10.23.
//
#include "idol/mixed-integer/optimizers/dantzig-wolfe/Optimizers_DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/modeling/objects/Versions.h"
#include "idol/general/optimizers/NestedOptimizer.h"

idol::Optimizers::DantzigWolfeDecomposition::DantzigWolfeDecomposition(const Model& t_model,
                                                                       idol::DantzigWolfe::Formulation &&t_formulation,
                                                                       const OptimizerFactory& t_master_optimizer_factory,
                                                                       const DantzigWolfe::DualPriceSmoothingStabilization& t_stabilization,
                                                                       unsigned int t_max_parallel_pricing,
                                                                       bool t_use_hard_branching,
                                                                       bool t_remove_infeasible_columns,
                                                                       std::vector<idol::DantzigWolfe::SubProblem>&& t_sub_problem_specifications,
                                                                       std::optional<DantzigWolfe::SubProblem> t_default_sub_problem_spec,
                                                                       const idol::DantzigWolfe::InfeasibilityStrategyFactory& t_strategy,
                                                                       const Logs::DantzigWolfe::Factory& t_logger_factory)
    : Algorithm(t_model),
      m_formulation(std::move(t_formulation)),
      m_master_optimizer_factory(t_master_optimizer_factory.clone()),
      m_max_parallel_pricing(t_max_parallel_pricing),
      m_use_hard_branching(t_use_hard_branching),
      m_remove_infeasible_columns(t_remove_infeasible_columns),
      m_sub_problem_specifications(std::move(t_sub_problem_specifications)),
      m_default_sub_problem_spec(std::move(t_default_sub_problem_spec)),
      m_stabilization(t_stabilization()),
      m_strategy(t_strategy()),
      m_logger(t_logger_factory())
{

}

void idol::Optimizers::DantzigWolfeDecomposition::set_master_optimizer_factory(const OptimizerFactory& t_factory) {
    m_master_optimizer_factory.reset(t_factory.clone());
}

void idol::Optimizers::DantzigWolfeDecomposition::build() {
    validate_objective(parent().get_obj_expr());
    if (parent().qctrs().size() > 0 || parent().sosctrs().size() > 0) {
        throw Exception("Quadratic and SOS constraints are not supported by Dantzig-Wolfe decomposition.");
    }
}

void idol::Optimizers::DantzigWolfeDecomposition::hook_before_optimize() {

    Optimizer::hook_before_optimize();

    set_status(Loaded);
    set_reason(NotSpecified);
    set_best_bound(-Inf);
    set_best_obj(+Inf);
    m_original_space_solution.reset();
    m_original_space_ray.reset();
    m_n_total_cg_iterations = 0;
    m_n_root_cg_iterations = 0;
    m_is_root_node = true;

    auto& master = m_formulation.master();

    if (!master.has_optimizer()) {
        master.use(*m_master_optimizer_factory);
    }

}

void idol::Optimizers::DantzigWolfeDecomposition::share_information(SharedInformation& t_information) {
    m_shared_information = &t_information;
    m_shared_generators.clear();
}

void idol::Optimizers::DantzigWolfeDecomposition::receive_shared_generators() {

    if (!m_shared_information) { return; }

    const unsigned int n_sub_problems = m_formulation.n_sub_problems();
    m_shared_generators.resize(n_sub_problems);

    for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {

        // A generator is a point of a sub-problem: it is only understood by the sub-problems with the same variables.
        auto& endpoint = m_shared_generators[i];
        if (!endpoint) {
            std::string name = "Dantzig-Wolfe generators";
            for (const auto& var : m_formulation.sub_problem(i).vars()) { name += ' ' + std::to_string(var.id()); }
            endpoint = m_shared_information->channel<PrimalPoint>(name).connect();
        }

        for (auto& generator : endpoint->receive()) {
            m_formulation.add_generator_to_pool(i, std::move(generator));
        }

    }

}

void idol::Optimizers::DantzigWolfeDecomposition::publish_last_generator(unsigned int t_sub_problem_id) {
    if (t_sub_problem_id >= m_shared_generators.size() || !m_shared_generators[t_sub_problem_id]) { return; }
    m_shared_generators[t_sub_problem_id]->publish(m_formulation.column_pool(t_sub_problem_id).last_inserted());
}

void idol::Optimizers::DantzigWolfeDecomposition::hook_optimize() {
    m_strategy->execute(*this);

    set_status(m_strategy->status());
    set_reason(m_strategy->reason());
    set_best_obj(m_strategy->best_obj());
    set_best_bound(m_strategy->best_bound());

    m_is_root_node = false;

}

void idol::Optimizers::DantzigWolfeDecomposition::hook_after_optimize() {
    Optimizer::hook_after_optimize();
}

std::string idol::Optimizers::DantzigWolfeDecomposition::name() const {
    return "Column Generation";
}

void idol::Optimizers::DantzigWolfeDecomposition::validate_objective(const QuadExpr<Var>& t_objective) const {
    if (t_objective.has_quadratic()) {
        throw Exception("Quadratic objectives are not supported by an active Dantzig-Wolfe formulation.");
    }
}

void idol::Optimizers::DantzigWolfeDecomposition::validate_edit(ModelEdit t_edit, const Var* t_var, const Ctr* t_ctr) const {
    switch (t_edit) {
        case ModelEdit::AddVar:
            throw Exception("Adding a variable to an active Dantzig-Wolfe formulation is not supported.");
        case ModelEdit::AddCtr:
            if (t_ctr && t_ctr->get(m_formulation.decomposition()) != MasterId) {
                throw Exception("Adding a subproblem constraint to an active Dantzig-Wolfe formulation is not supported.");
            }
            return;
        case ModelEdit::RemoveVar:
            if (t_var && t_var->get(m_formulation.decomposition()) != MasterId) {
                throw Exception("Removing a decomposed variable from an active Dantzig-Wolfe formulation is not supported.");
            }
            return;
        case ModelEdit::VarObj:
            if (t_var && t_var->get(m_formulation.decomposition()) != MasterId) {
                throw Exception("Updating the objective of a decomposed variable is not supported by an active Dantzig-Wolfe formulation.");
            }
            return;
        case ModelEdit::AddQCtr:
        case ModelEdit::AddSOSCtr:
        case ModelEdit::RemoveQCtr:
        case ModelEdit::RemoveSOSCtr:
        case ModelEdit::Rhs:
        case ModelEdit::Matrix:
        case ModelEdit::CtrType:
        case ModelEdit::CtrRhs:
        case ModelEdit::VarType:
            throw Exception("This edit is not supported by an active Dantzig-Wolfe formulation.");
        default:
            return;
    }
}

void idol::Optimizers::DantzigWolfeDecomposition::add(const idol::Var &t_var) {
    const auto& parent = this->parent();
    const auto lb = parent.get_var_lb(t_var);
    const auto ub = parent.get_var_ub(t_var);
    const auto type = parent.get_var_type(t_var);
    const auto& column = parent.get_var_column(t_var);
    const auto& sub_problem_id = t_var.get(m_formulation.decomposition());

    if (sub_problem_id != MasterId) {
        const unsigned int n_sub_problems = m_formulation.n_sub_problems();
        if (m_with_dynamic_sub_problems && sub_problem_id == n_sub_problems) {
            add_sub_problem();
        } else if (sub_problem_id >= n_sub_problems) {
            throw Exception("Sub-Problem ID out of bounds. If you to use dynamic sub-problems, set the option with_dynamic_sub_problems to true.");
        }
    }

    m_formulation.add(t_var, lb, ub, type, column);
}

void idol::Optimizers::DantzigWolfeDecomposition::add(const idol::Ctr &t_ctr) {
    const auto& parent = this->parent();
    const auto type = parent.get_ctr_type(t_ctr);
    const auto& row = parent.get_ctr_row(t_ctr);
    const double rhs = parent.get_ctr_rhs(t_ctr);
    m_formulation.add(t_ctr, type, row, rhs);
}

void idol::Optimizers::DantzigWolfeDecomposition::remove(const idol::Var &t_var) {
    m_formulation.remove(t_var);
}

void idol::Optimizers::DantzigWolfeDecomposition::remove(const idol::Ctr &t_ctr) {
    m_formulation.remove(t_ctr);
}

void idol::Optimizers::DantzigWolfeDecomposition::update() {

    if (m_formulation.master().has_optimizer()) {
        m_formulation.master().update();
    }

    for (auto& sub_problem : m_formulation.sub_problems()) {
        if( sub_problem.has_optimizer() ) {
            sub_problem.update();
        }
    }

}

void idol::Optimizers::DantzigWolfeDecomposition::write(const std::string &t_name) {

    const auto extension_index = t_name.find_last_of('.');
    const auto base_name = (extension_index != std::string::npos) ? t_name.substr(0, extension_index) : t_name;
    const auto extension = (extension_index != std::string::npos) ? t_name.substr(extension_index) : "";


    m_formulation.master().write( base_name + ".master" + extension );
    for (unsigned int sub_problem_index = 0, n_sub_problems = m_formulation.n_sub_problems() ; sub_problem_index < n_sub_problems ; ++sub_problem_index) {
        m_formulation.sub_problem(sub_problem_index)
            .write( base_name + ".sub_problem." + std::to_string(sub_problem_index) + extension );
    }
}

double idol::Optimizers::DantzigWolfeDecomposition::get_var_primal(const idol::Var &t_var) const {

    const unsigned int sub_problem_id = t_var.get(m_formulation.decomposition());

    if (sub_problem_id == MasterId) {
        return m_formulation.master().get_var_primal(t_var);
    }

    if (!m_original_space_solution) {
        const_cast<DantzigWolfeDecomposition*>(this)->m_original_space_solution = m_formulation.build_original_space_solution(m_strategy->primal_solution());
    }

    return m_original_space_solution->get(t_var);
}

double idol::Optimizers::DantzigWolfeDecomposition::get_var_ray(const idol::Var &t_var) const {

    if (get_status() != Unbounded) {
        throw Exception("Ray not available.");
    }

    if (!m_original_space_ray) {
        const_cast<DantzigWolfeDecomposition*>(this)->m_original_space_ray =
            m_formulation.build_original_space_ray(m_strategy->ray());
    }

    return m_original_space_ray->get(t_var);
}

double idol::Optimizers::DantzigWolfeDecomposition::get_ctr_dual(const idol::Ctr &t_ctr) const {
    return m_formulation.master().get_ctr_dual(t_ctr);
}

double idol::Optimizers::DantzigWolfeDecomposition::get_ctr_farkas(const idol::Ctr &t_ctr) const {
    throw Exception("Not implemented get_ctr_farkas");
}

unsigned int idol::Optimizers::DantzigWolfeDecomposition::get_n_solutions() const {
    if (const auto status = m_strategy->status() ; status == Feasible || status == Optimal) {
        return 1;
    }
    return 0;
}

unsigned int idol::Optimizers::DantzigWolfeDecomposition::get_solution_index() const {
    if (const auto status = m_strategy->status() ; status == Feasible || status == Optimal) {
        return 1;
    }
    return 0;
}

void idol::Optimizers::DantzigWolfeDecomposition::set_solution_index(unsigned int t_index) {
    if (t_index == 0) {
        return;
    }
    throw Exception("Solution index out of bounds.");
}

void idol::Optimizers::DantzigWolfeDecomposition::update_obj() {
    m_formulation.update_obj(parent().get_obj_expr());
}

void idol::Optimizers::DantzigWolfeDecomposition::update_rhs() {
    throw Exception("Not implemented update_rhs");
}

void idol::Optimizers::DantzigWolfeDecomposition::update_obj_constant() {
    m_formulation.master().set_obj_const(parent().get_obj_expr().affine().constant());
}

void idol::Optimizers::DantzigWolfeDecomposition::update_mat_coeff(const idol::Ctr &t_ctr, const idol::Var &t_var) {
    throw Exception("Not implemented update_mat_coeff");
}

void idol::Optimizers::DantzigWolfeDecomposition::update_ctr_type(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented update_ctr_type");
}

void idol::Optimizers::DantzigWolfeDecomposition::update_ctr_rhs(const idol::Ctr &t_ctr) {
    throw Exception("Not implemented update_ctr_rhs");
}

void idol::Optimizers::DantzigWolfeDecomposition::update_var_type(const idol::Var &t_var) {
    throw Exception("Not implemented update_var_type");
}

void idol::Optimizers::DantzigWolfeDecomposition::update_var_lb(const idol::Var &t_var) {
    m_formulation.update_var_lb(t_var, parent().get_var_lb(t_var), m_use_hard_branching, m_remove_infeasible_columns);
}

void idol::Optimizers::DantzigWolfeDecomposition::update_var_ub(const idol::Var &t_var) {
    m_formulation.update_var_ub(t_var, parent().get_var_ub(t_var), m_use_hard_branching, m_remove_infeasible_columns);
}

void idol::Optimizers::DantzigWolfeDecomposition::update_var_obj(const idol::Var &t_var) {
    m_formulation.update_var_obj(t_var, parent().get_var_obj(t_var));
}

double idol::Optimizers::DantzigWolfeDecomposition::get_var_reduced_cost(const idol::Var &t_var) const {
    const auto& master = m_formulation.master();
    if (t_var.get(m_formulation.decomposition()) == MasterId) {
        return master.get_var_reduced_cost(t_var);
    }

    if (get_status() != Optimal || parent().get_var_type(t_var) == Continuous) {
        return 0.;
    }

    const unsigned int sub_problem_id = t_var.get(m_formulation.decomposition());
    const auto& specification = m_sub_problem_specifications[sub_problem_id];
    const double tol_feasibility = get_tol_feasibility();
    if (!equals(specification.lower_multiplicity(), 1., tol_feasibility) ||
        !equals(specification.upper_multiplicity(), 1., tol_feasibility)) {
        return 0.;
    }

    const double primal = get_var_primal(t_var);
    const double lb = parent().get_var_lb(t_var);
    const double ub = parent().get_var_ub(t_var);
    const bool at_lower = !is_neg_inf(lb) && equals(primal, lb, get_tol_integer());
    const bool at_upper = !is_pos_inf(ub) && equals(primal, ub, get_tol_integer());
    if (at_lower == at_upper) {
        return 0.;
    }

    if ((at_lower && lb + 1. > ub + tol_feasibility) ||
        (at_upper && ub - 1. < lb - tol_feasibility)) {
        return at_lower ? Inf : -Inf;
    }

    const auto& sub_problem = m_formulation.sub_problem(sub_problem_id);
    if (!sub_problem.has_optimizer_factory()) {
        return 0.;
    }

    Model conditional = sub_problem.copy();
    if (at_lower) {
        conditional.set_var_lb(t_var, lb + 1.);
    } else {
        conditional.set_var_ub(t_var, ub - 1.);
    }
    conditional.use(sub_problem.optimizer_factory());
    with_nested_resource_limits(*this, conditional.optimizer(), [&] { conditional.optimize(); });

    double conditional_pricing_bound = -Inf;
    if (conditional.get_status() == Infeasible && conditional.get_reason() == Proved) {
        conditional_pricing_bound = Inf;
    } else if (conditional.get_status() == Optimal) {
        conditional_pricing_bound = conditional.get_best_obj();
    } else if (conditional.get_status() == Feasible) {
        conditional_pricing_bound = conditional.get_best_bound();
    }

    double degradation = conditional_pricing_bound;
    for (unsigned int i = 0; i < m_formulation.n_sub_problems(); ++i) {
        if (i == sub_problem_id) {
            continue;
        }
        const auto& other = m_formulation.sub_problem(i);
        double pricing_bound = -Inf;
        if (other.get_status() == Optimal) {
            pricing_bound = other.get_best_obj();
        } else if (other.get_status() == Feasible &&
                   other.get_best_bound() <= other.get_best_obj() + get_tol_optimality()) {
            pricing_bound = other.get_best_bound();
        } else {
            return 0.;
        }
        if (pricing_bound < 0.) {
            const double upper_multiplicity = m_sub_problem_specifications[i].upper_multiplicity();
            if (is_pos_inf(upper_multiplicity)) {
                return 0.;
            }
            degradation += upper_multiplicity * pricing_bound;
        }
    }

    if (degradation <= get_tol_optimality()) {
        return 0.;
    }
    return at_lower ? degradation : -degradation;
}

void idol::Optimizers::DantzigWolfeDecomposition::add_sub_problem() {

    if (!m_default_sub_problem_spec.has_value()) {
        throw Exception("Trying to add a sub-problem without a default specification.");
    }

    const unsigned int sub_problem_id = m_formulation.n_sub_problems();
    m_sub_problem_specifications.emplace_back(*m_default_sub_problem_spec);
    m_formulation.add_sub_problem();
    m_formulation.add_aggregation_constraint(sub_problem_id, m_default_sub_problem_spec->lower_multiplicity(), m_default_sub_problem_spec->upper_multiplicity());
}

void idol::Optimizers::DantzigWolfeDecomposition::add(const idol::QCtr &t_ctr) {
    throw Exception("Not implemented add(QCtr)");
}

void idol::Optimizers::DantzigWolfeDecomposition::remove(const idol::QCtr &t_ctr) {
    throw Exception("Not implemented remove(QCtr)");
}
