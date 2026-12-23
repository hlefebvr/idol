//
// Created by henri on 05.02.24.
//

#ifdef IDOL_USE_OSI

#include "idol/mixed-integer/optimizers/wrappers/Osi/Optimizers_Osi.h"
#include "CoinPackedVector.hpp"
#include "CoinPackedMatrix.hpp"
#include "CoinWarmStartBasis.hpp"
#include <cmath>

idol::Optimizers::Osi::Osi(const idol::Model &t_model,
                           const OsiSolverInterface &t_solver_interface,
                           bool t_continuous_relaxation)
                           : OptimizerWithLazyUpdates(t_model),
                             m_solver_interface(t_solver_interface.clone()),
                             m_continuous_relaxation(t_continuous_relaxation) {

    m_solver_interface->messageHandler()->setLogLevel(get_param_logs());

    // TODO, make this optional
    m_solver_interface->setHintParam(OsiHintParam::OsiDoDualInInitial, false, OsiHintStrength::OsiHintDo);
    m_solver_interface->setHintParam(OsiHintParam::OsiDoDualInResolve, true, OsiHintStrength::OsiHintDo);

}

std::string idol::Optimizers::Osi::name() const {
    return "osi";
}

const OsiSolverInterface &idol::Optimizers::Osi::results() const {
    return m_branch_and_bound_interface ? *m_branch_and_bound_interface : *m_solver_interface;
}

idol::SolutionStatus idol::Optimizers::Osi::get_status() const {

    if (results().isAbandoned()) {
        return Unknown;
    }

    if (results().isProvenOptimal()) {
        return Optimal;
    }

    if (results().isProvenPrimalInfeasible()) {
        return Infeasible;
    }

    try {
        if (results().isProvenDualInfeasible()) {
            return Unbounded;
        }
    } catch (const CoinError&) {
        // Some OSI backends do not implement this optional status query.
    }

    if (results().isPrimalObjectiveLimitReached() ||
        results().isDualObjectiveLimitReached()) {
        return Unknown;
    }

    return Unknown;

    throw Exception("Osi::get_status could not infer status.");
}

idol::SolutionReason idol::Optimizers::Osi::get_reason() const {

    if (results().isIterationLimitReached()) {
        return IterLimit;
    }

    if (results().isProvenOptimal() || results().isProvenPrimalInfeasible() || results().isProvenDualInfeasible()) {
        return Proved;
    }

    if (results().isPrimalObjectiveLimitReached()) {
        return ObjLimit;
    }

    if (results().isDualObjectiveLimitReached()) {
        return ObjLimit;
    }

    return NotSpecified;

}

double idol::Optimizers::Osi::get_best_obj() const {

    const auto status = get_status();

    if (status == Infeasible || status == InfOrUnbnd || status == Unknown || status == Loaded) {
        return Inf;
    }

    if (status == Unbounded) {
        return -Inf;
    }

    const auto& objective = parent().get_obj_expr();
    return objective.affine().constant() + results().getObjValue();
}

double idol::Optimizers::Osi::get_best_bound() const {
    const auto status = get_status();
    if (status == Optimal || status == Infeasible || status == Unbounded) {
        return get_best_obj();
    }
    return -Inf;
}

double idol::Optimizers::Osi::get_var_primal(const idol::Var &t_var) const {
    if (const auto status = get_status(); status != Optimal && status != Feasible) {
        throw Exception("Primal not available.");
    }
    if (results().getColSolution() == nullptr) {
        throw Exception("Primal not available.");
    }
    return results().getColSolution()[lazy(t_var).impl()];
}

double idol::Optimizers::Osi::get_var_ray(const idol::Var &t_var) const {
    if (get_status() != Unbounded) {
        throw Exception("Ray not available.");
    }
    auto rays = m_solver_interface->getPrimalRays(1);
    if (rays.empty() || rays.front() == nullptr) {
        throw Exception("Ray not available.");
    }
    const double result = rays.front()[lazy(t_var).impl()];
    for (auto* ray : rays) { delete[] ray; }
    return result;
}

double idol::Optimizers::Osi::get_ctr_dual(const idol::Ctr &t_ctr) const {
    if (m_solver_interface->getRowPrice() == nullptr) {
        throw Exception("Dual not available.");
    }
    return m_solver_interface->getRowPrice()[lazy(t_ctr).impl()];
}

double idol::Optimizers::Osi::get_ctr_farkas(const idol::Ctr &t_ctr) const {
    if (get_status() != Infeasible || m_branch_and_bound_interface) {
        throw Exception("Farkas certificate not available.");
    }
    if (!m_farkas) {
        m_farkas = compute_farkas();
    }
    return (*m_farkas)[lazy(t_ctr).impl()];
}

std::vector<double> idol::Optimizers::Osi::compute_farkas() const {

    const int n_rows = m_solver_interface->getNumRows();

    // The infeasibility ray of the solver, if any, with the sign that certifies infeasibility.
    auto rays = m_solver_interface->getDualRays(1);
    if (!rays.empty() && rays.front() != nullptr) {
        std::vector<double> result(n_rows);
        for (int i = 0 ; i < n_rows ; ++i) {
            result[i] = -rays.front()[i];
        }
        for (auto* ray : rays) { delete[] ray; }
        if (is_farkas_certificate(result)) {
            return result;
        }
        for (auto& value : result) {
            value = -value;
        }
        if (is_farkas_certificate(result)) {
            return result;
        }
    } else {
        for (auto* ray : rays) { delete[] ray; }
    }

    // Otherwise, the phase-one problem  min sum s  s.t.  rows relaxed by nonnegative slacks of cost 1. At its optimum,
    // the row duals y satisfy A^T y <= 0 on the columns at their lower bound and y^T b = total violation > 0: they
    // certify infeasibility for nonnegative columns.
    std::unique_ptr<OsiSolverInterface> phase_one(m_solver_interface->clone());
    const int n_cols = phase_one->getNumCols();
    for (int j = 0 ; j < n_cols ; ++j) {
        phase_one->setObjCoeff(j, 0.);
    }
    const char* senses = m_solver_interface->getRowSense();
    for (int i = 0 ; i < n_rows ; ++i) {
        const char sense = senses[i];
        if (sense == 'G' || sense == 'E' || sense == 'R') { // lhs + s >= rhs
            CoinPackedVector column;
            column.insert(i, 1.);
            phase_one->addCol(column, 0., phase_one->getInfinity(), 1.);
        }
        if (sense == 'L' || sense == 'E' || sense == 'R') { // lhs - s <= rhs
            CoinPackedVector column;
            column.insert(i, -1.);
            phase_one->addCol(column, 0., phase_one->getInfinity(), 1.);
        }
    }
    phase_one->setHintParam(OsiHintParam::OsiDoPresolveInInitial, false, OsiHintStrength::OsiHintDo);
    phase_one->messageHandler()->setLogLevel(0);
    phase_one->initialSolve();

    if (!phase_one->isProvenOptimal() || phase_one->getObjValue() <= get_tol_feasibility() || phase_one->getRowPrice() == nullptr) {
        throw Exception("Farkas certificate not available.");
    }

    const double* duals = phase_one->getRowPrice();
    std::vector<double> result(duals, duals + n_rows);
    if (!is_farkas_certificate(result)) {
        throw Exception("Farkas certificate not available.");
    }
    return result;
}

bool idol::Optimizers::Osi::is_farkas_certificate(const std::vector<double> &t_multipliers) const {

    // Multipliers y of the sign of a minimization dual (>= rows: y >= 0, <= rows: y <= 0) certify infeasibility of
    // { l <= A x (rows) , l_x <= x <= u_x } if  y^T b - sum_j max_{l_x <= x_j <= u_x} (A^T y)_j x_j > 0.
    const double tolerance = get_tol_feasibility();
    const int n_rows = m_solver_interface->getNumRows();
    const int n_cols = m_solver_interface->getNumCols();
    const char* senses = m_solver_interface->getRowSense();
    const double* row_lower = m_solver_interface->getRowLower();
    const double* row_upper = m_solver_interface->getRowUpper();
    const double* col_lower = m_solver_interface->getColLower();
    const double* col_upper = m_solver_interface->getColUpper();
    const double infinity = m_solver_interface->getInfinity();

    double value = 0.;
    for (int i = 0 ; i < n_rows ; ++i) {
        const double y = t_multipliers[i];
        switch (senses[i]) {
            case 'G': if (y < -tolerance) { return false; } value += y * row_lower[i]; break;
            case 'L': if (y > tolerance) { return false; } value += y * row_upper[i]; break;
            case 'E': value += y * row_lower[i]; break;
            case 'R': value += y > 0 ? y * row_lower[i] : y * row_upper[i]; break;
            default: if (std::abs(y) > tolerance) { return false; } // free row
        }
    }

    const CoinPackedMatrix* matrix = m_solver_interface->getMatrixByCol();
    for (int j = 0 ; j < n_cols ; ++j) {
        const auto column = matrix->getVector(j);
        double reduced = 0.;
        for (int k = 0, n = column.getNumElements() ; k < n ; ++k) {
            reduced += t_multipliers[column.getIndices()[k]] * column.getElements()[k];
        }
        if (std::abs(reduced) <= tolerance) {
            continue;
        }
        const double bound = reduced > 0 ? col_upper[j] : col_lower[j];
        if (std::abs(bound) >= infinity) {
            return false;
        }
        value -= reduced * bound;
    }

    return value > tolerance;
}

double idol::Optimizers::Osi::get_relative_gap() const {
    return relative_gap(get_best_bound(), get_best_obj());
}

double idol::Optimizers::Osi::get_absolute_gap() const {
    return absolute_gap(get_best_bound(), get_best_obj());
}

unsigned int idol::Optimizers::Osi::get_n_solutions() const {
    if (results().isProvenOptimal()) {
        return 1;
    }
    return 0;
}

unsigned int idol::Optimizers::Osi::get_solution_index() const {
    return 0;
}

void idol::Optimizers::Osi::hook_optimize() {

    const bool presolve = get_param_presolve();
    m_solver_interface->setHintParam(OsiHintParam::OsiDoPresolveInInitial, presolve, OsiHintStrength::OsiHintDo);
    m_solver_interface->setHintParam(OsiHintParam::OsiDoPresolveInResolve, presolve, OsiHintStrength::OsiHintDo);

    m_branch_and_bound_interface.reset();
    m_farkas.reset();

    if (m_has_warm_start) {
        // Presolve would discard the basis.
        m_has_warm_start = false;
        m_solver_interface->setHintParam(OsiHintParam::OsiDoPresolveInResolve, false, OsiHintStrength::OsiHintDo);
        m_solver_interface->resolve();
    } else {
        m_solver_interface->initialSolve();
    }

    if (m_solver_interface->isProvenOptimal()) {

        if (m_continuous_relaxation || m_solver_interface->getNumIntegers() == 0) {
            return;
        }

        // The persistent interface keeps representing the model; branch-and-bound modifies a copy.
        m_branch_and_bound_interface.reset(m_solver_interface->clone());
        m_branch_and_bound_interface->branchAndBound();
        return;

    }

    if (m_solver_interface->isProvenPrimalInfeasible() || m_solver_interface->isProvenDualInfeasible()){

        if (!get_param_infeasible_or_unbounded_info()) {
            return;
        }

        if (get_param_presolve()) {
            set_param_presolve(false);
            m_solver_interface->initialSolve();
            return;
        }

        return;
    }

}

void idol::Optimizers::Osi::set_solution_index(unsigned int t_index) {
    if (t_index > 0) {
        throw Exception("Index out of bounds.");
    }
}

void idol::Optimizers::Osi::hook_build() {

    const auto& objective = parent().get_obj_expr();

    m_solver_interface->setObjSense(1.);
    set_objective_as_updated();
    set_rhs_as_updated();

}

void idol::Optimizers::Osi::hook_write(const std::string &t_name) {
    const std::string extension = t_name.substr(t_name.find_last_of('.') + 1);

    if (extension.empty()) {
        m_solver_interface->writeLp(t_name.c_str(), ".lp");
        return;
    }

    if (extension == "lp") {
        m_solver_interface->writeLp(t_name.c_str(), "");
        return;
    }

    if (extension == "mps") {
        m_solver_interface->writeMps(t_name.c_str(), "");
        return;
    }

    throw Exception("Osi support for " + extension + "-files is not implemented.");
}

int idol::Optimizers::Osi::hook_add(const idol::Var &t_var, bool t_add_column) {

    const int index = (int) m_solver_interface->getNumCols();

    double lb = parent().get_var_lb(t_var);
    double ub = parent().get_var_ub(t_var);
    const double obj = parent().get_var_obj(t_var);
    const auto& column = parent().get_var_column(t_var);
    const auto type = parent().get_var_type(t_var);

    CoinPackedVector vector;

    if (t_add_column) {

        for (const auto& [ctr, constant] : column) {
            if (!has_lazy(ctr)) { // if the constraint has no lazy, it will be created right after
                continue;
            }
            const int ctr_index = lazy(ctr).impl();
            const double coefficient = constant;
            vector.insert(ctr_index, coefficient);
        }

    }

    if (type == Binary) {
        lb = std::max(0., lb);
        ub = std::min(1., ub);
    }

    m_solver_interface->addCol(vector, lb, ub, obj, t_var.name());

    if (type == Binary || type == Integer) {
        m_solver_interface->setInteger(index);
    }

    return index;
}

int idol::Optimizers::Osi::hook_add(const idol::Ctr &t_ctr) {

    const int index = m_solver_interface->getNumRows();

    const auto& row = parent().get_ctr_row(t_ctr);
    const double rhs = parent().get_ctr_rhs(t_ctr);
    const auto type = parent().get_ctr_type(t_ctr);

    CoinPackedVector vector;
    for (const auto& [var, coeff] : row) {
        if (!has_lazy(var)) { // if the variable has no lazy, it will be created right after, with its column
            continue;
        }
        const int var_index = lazy(var).impl();
        const double coefficient = coeff;
        vector.insert(var_index, coefficient);
    }

    double lb = -Inf, ub = Inf;
    switch (type) {
        case LessOrEqual: ub = rhs; break;
        case GreaterOrEqual: lb = rhs; break;
        case Equal: ub = lb = rhs; break;
    }

    m_solver_interface->addRow(vector, lb, ub, t_ctr.name());

    return index;
}

void idol::Optimizers::Osi::hook_update_matrix(const idol::Ctr &t_ctr, const idol::Var &t_var, double t_constant) {
    const int index = lazy(t_ctr).impl();
    m_solver_interface->deleteRows(1, &index);

    for (auto& lazy_ctr : lazy_ctrs()) {
        if (lazy_ctr.impl() > index) {
            lazy_ctr.impl() -= 1;
        }
    }

    lazy(t_ctr).impl() = hook_add(t_ctr);
}

void idol::Optimizers::Osi::hook_update() {

}

void idol::Optimizers::Osi::hook_update(const idol::Var &t_var) {

    const auto& model = parent();
    auto& impl = lazy(t_var).impl();
    double lb = model.get_var_lb(t_var);
    double ub = model.get_var_ub(t_var);
    const int type = model.get_var_type(t_var);
    const double obj = model.get_var_obj(t_var);

    if (type == Binary) {
        lb = std::max(0., lb);
        ub = std::min(1., ub);
    }

    m_solver_interface->setColLower(impl, lb);
    m_solver_interface->setColUpper(impl, ub);

    if (type == Continuous) {
        if (!m_solver_interface->isContinuous(impl)) {
            m_solver_interface->setContinuous(impl);
        }
    } else if (type == Integer || type == Binary) {
        if (!m_solver_interface->isInteger(impl)) {
            m_solver_interface->setInteger(impl);
        }
    }

    m_solver_interface->setObjCoeff(impl, obj);

}

void idol::Optimizers::Osi::hook_update(const idol::Ctr &t_ctr) {

    const auto& model = parent();
    auto& impl = lazy(t_ctr).impl();
    const auto& rhs = model.get_ctr_rhs(t_ctr);
    const auto type = model.get_ctr_type(t_ctr);

    double lb = -Inf, ub = Inf;
    switch (type) {
        case LessOrEqual: ub = rhs; break;
        case GreaterOrEqual: lb = rhs; break;
        case Equal: ub = lb = rhs; break;
    }

    m_solver_interface->setRowBounds(impl, lb, ub);

}

void idol::Optimizers::Osi::hook_update_objective() {

    const auto& parent = this->parent();

    const unsigned int n_variables = parent.vars().size();

    auto* coefficients = new double[n_variables];
    for (const auto& var : parent.vars()) {
        const unsigned int index = lazy(var).impl();
        coefficients[index] = parent.get_var_obj(var);
    }
    m_solver_interface->setObjective(coefficients);

    delete[] coefficients;

}

void idol::Optimizers::Osi::hook_update_rhs() {
    for (const auto& ctr : parent().ctrs()) {
        hook_update(ctr);
    }
}

void idol::Optimizers::Osi::hook_remove(const idol::Var &t_var) {

    const int index = lazy(t_var).impl();

    m_solver_interface->deleteCols(1, &index);

    for (auto& lazy : lazy_vars()) {
        if (lazy.impl() > index) {
            lazy.impl() -= 1;
        }
    }

}

void idol::Optimizers::Osi::hook_remove(const idol::Ctr &t_ctr) {

    const int index = lazy(t_ctr).impl();

    m_solver_interface->deleteRows(1, &index);

    for (auto& lazy : lazy_ctrs()) {
        if (lazy.impl() > index) {
            lazy.impl() -= 1;
        }
    }

}

void idol::Optimizers::Osi::set_param_logs(bool t_value) {
    Optimizer::set_param_logs(t_value);
    m_solver_interface->messageHandler()->setLogLevel((int) t_value);
}

void idol::Optimizers::Osi::set_param_presolve(bool t_value) {
    Optimizer::set_param_presolve(t_value);
    m_solver_interface->setHintParam(OsiHintParam::OsiDoPresolveInInitial, t_value, OsiHintStrength::OsiHintDo);
    m_solver_interface->setHintParam(OsiHintParam::OsiDoPresolveInResolve, t_value, OsiHintStrength::OsiHintDo);
}

double idol::Optimizers::Osi::get_var_reduced_cost(const idol::Var &t_var) const {
    const auto* reduced_costs = m_solver_interface->getReducedCost();
    if (reduced_costs == nullptr) {
        throw Exception("Reduced costs not available.");
    }
    return reduced_costs[lazy(t_var).impl()];
}

int idol::Optimizers::Osi::hook_add(const idol::QCtr &t_ctr) {
    throw Exception("Quadratic expressions are not supported by Osi.");
}

void idol::Optimizers::Osi::hook_remove(const idol::QCtr &t_ctr) {
    throw Exception("Quadratic expressions are not supported by Osi.");
}

int idol::Optimizers::Osi::hook_add(const idol::SOSCtr &t_ctr) {
    throw Exception("SOS constraints are not supported by Osi.");
}

void idol::Optimizers::Osi::hook_remove(const idol::SOSCtr &t_ctr) {
    throw Exception("SOS constraints are not supported by Osi.");
}

// In a CoinWarmStartBasis, the status of a row is that of its artificial variable, which is the opposite of its
// activity: a tight less-or-equal row is at its lower bound.

bool idol::Optimizers::Osi::has_basis() const {
    if (m_branch_and_bound_interface || parent().qctrs().size() > 0) { return false; }
    std::unique_ptr<CoinWarmStart> warm_start(m_solver_interface->getWarmStart());
    const auto* basis = dynamic_cast<const CoinWarmStartBasis*>(warm_start.get());
    return basis && basis->getNumStructural() == m_solver_interface->getNumCols()
                 && basis->getNumArtificial() == m_solver_interface->getNumRows()
                 && (m_solver_interface->isProvenOptimal() || m_solver_interface->isProvenPrimalInfeasible() || m_solver_interface->isProvenDualInfeasible());
}

idol::Basis idol::Optimizers::Osi::get_basis() const {

    if (!has_basis()) {
        throw Exception("No basis is available.");
    }

    std::unique_ptr<CoinWarmStart> warm_start(m_solver_interface->getWarmStart());
    const auto& basis = dynamic_cast<const CoinWarmStartBasis&>(*warm_start);

    Basis result;
    for (const auto& var : parent().vars()) {
        switch (basis.getStructStatus(lazy(var).impl())) {
            case CoinWarmStartBasis::basic: result.variables.emplace(var, BasisStatus::Basic); break;
            case CoinWarmStartBasis::atUpperBound: result.variables.emplace(var, BasisStatus::AtUpper); break;
            case CoinWarmStartBasis::isFree: result.variables.emplace(var, BasisStatus::Free); break;
            default: result.variables.emplace(var, BasisStatus::AtLower);
        }
    }
    for (const auto& ctr : parent().ctrs()) {
        const bool is_basic = basis.getArtifStatus(lazy(ctr).impl()) == CoinWarmStartBasis::basic;
        result.constraints.emplace(ctr, is_basic ? BasisStatus::Basic : Basis::tight_status(parent().get_ctr_type(ctr)));
    }
    return result;
}

void idol::Optimizers::Osi::set_basis(const Basis& t_basis) {

    const int n_cols = m_solver_interface->getNumCols();
    const int n_rows = m_solver_interface->getNumRows();
    CoinWarmStartBasis basis;
    basis.setSize(n_cols, n_rows);
    for (int j = 0 ; j < n_cols ; ++j) { basis.setStructStatus(j, CoinWarmStartBasis::atLowerBound); }
    for (int i = 0 ; i < n_rows ; ++i) { basis.setArtifStatus(i, CoinWarmStartBasis::basic); }

    for (const auto& var : parent().vars()) {
        auto status = CoinWarmStartBasis::atLowerBound;
        switch (t_basis.status(var, parent().get_var_lb(var), parent().get_var_ub(var))) {
            case BasisStatus::Basic: status = CoinWarmStartBasis::basic; break;
            case BasisStatus::AtLower: status = CoinWarmStartBasis::atLowerBound; break;
            case BasisStatus::AtUpper: status = CoinWarmStartBasis::atUpperBound; break;
            case BasisStatus::Free: status = CoinWarmStartBasis::isFree; break;
        }
        basis.setStructStatus(lazy(var).impl(), status);
    }
    for (const auto& ctr : parent().ctrs()) {
        if (t_basis.is_basic(ctr)) { continue; }
        const auto status = parent().get_ctr_type(ctr) == GreaterOrEqual ? CoinWarmStartBasis::atUpperBound : CoinWarmStartBasis::atLowerBound;
        basis.setArtifStatus(lazy(ctr).impl(), status);
    }

    // A solver that rejects the basis keeps its own: the basis is only a warm start.
    m_has_warm_start = m_solver_interface->setWarmStart(&basis);
}

#endif
