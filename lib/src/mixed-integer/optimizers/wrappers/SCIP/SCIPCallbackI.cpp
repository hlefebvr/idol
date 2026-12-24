//
// Created by henri on 15.12.26.
//
#include "idol/mixed-integer/optimizers/wrappers/SCIP/SCIPCallbackI.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.h"
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"
#include <iostream>
#include "idol/general/utils/ModelingLock.h"

// Exceptions must not cross the C API of SCIP: they are reported and turned into an error code.
#define SCIP_CALLBACK_GUARD(body)                                                               \
    ModelingLock::Hold hold;                                                                    \
    try {                                                                                       \
        body                                                                                    \
    } catch (const std::exception& t_error) {                                                   \
        std::cerr << "Error in a SCIP callback: " << t_error.what() << std::endl;              \
        return SCIP_ERROR;                                                                      \
    }                                                                                           \
    return SCIP_OKAY;

#define SCIP_CHECK(call) {                                                                      \
    const SCIP_RETCODE retcode = (call);                                                        \
    if (retcode != SCIP_OKAY) {                                                                 \
        throw Exception("SCIP returned error code " + std::to_string((int) retcode) + " in " + #call + "."); \
    }                                                                                           \
}

namespace {
    // Below every constraint handler of SCIP, in particular integrality (0) and linear constraints.
    constexpr int enforcement_priority = -9999998;
    constexpr int check_priority = -9999998;
}

idol::SCIPCallbackI::SCIPCallbackI(Optimizers::SCIP &t_parent) : m_parent(t_parent) {

}

void idol::SCIPCallbackI::add_callback(Callback *t_callback) {
    m_callbacks.emplace_back(t_callback);
}

void idol::SCIPCallbackI::include() {

    if (m_is_included) {
        return;
    }

    auto& lib = Optimizers::SCIP::get_dynamic_lib();
    auto* scip = m_parent.scip();

    SCIP_CONSHDLR* constraint_handler = nullptr;
    SCIP_CHECK(lib.SCIPincludeConshdlrBasic(scip, &constraint_handler, "idol_callbacks",
                                            "universal callbacks of idol: candidate solutions and lazy constraints",
                                            enforcement_priority, check_priority, 1, false,
                                            enforce_lp, enforce_pseudo, check, lock,
                                            reinterpret_cast<SCIP_CONSHDLRDATA*>(this)));

    SCIP_SEPA* separator = nullptr;
    SCIP_CHECK(lib.SCIPincludeSepaBasic(scip, &separator, "idol_callbacks",
                                        "universal callbacks of idol: LP solutions and user cuts",
                                        0, 1, 1., false, false,
                                        separate_lp, nullptr,
                                        reinterpret_cast<SCIP_SEPADATA*>(this)));

    m_is_included = true;
}

// ---------------------------------------------------------------------------------------------------------------------
// C callbacks
// ---------------------------------------------------------------------------------------------------------------------

SCIP_DECL_CONSENFOLP(idol::SCIPCallbackI::enforce_lp) {
    SCIP_CALLBACK_GUARD(
        auto* self = reinterpret_cast<SCIPCallbackI*>(Optimizers::SCIP::get_dynamic_lib().SCIPconshdlrGetData(conshdlr));
        *result = self->run(IncumbentSolution, Mode::Enforce, nullptr);
    )
}

SCIP_DECL_CONSENFOPS(idol::SCIPCallbackI::enforce_pseudo) {
    SCIP_CALLBACK_GUARD(
        auto* self = reinterpret_cast<SCIPCallbackI*>(Optimizers::SCIP::get_dynamic_lib().SCIPconshdlrGetData(conshdlr));
        *result = self->run(IncumbentSolution, Mode::Enforce, nullptr);
    )
}

SCIP_DECL_CONSCHECK(idol::SCIPCallbackI::check) {
    SCIP_CALLBACK_GUARD(
        auto* self = reinterpret_cast<SCIPCallbackI*>(Optimizers::SCIP::get_dynamic_lib().SCIPconshdlrGetData(conshdlr));
        *result = self->run(IncumbentSolution, Mode::Check, sol);
    )
}

SCIP_DECL_CONSLOCK(idol::SCIPCallbackI::lock) {
    // The variables are not accessible when SCIP locks them (problem transformation); dual reductions, which lazy
    // constraints could invalidate, are disabled by the lazy-cut option instead (see Optimizers::SCIP::set_lazy_cut).
    return SCIP_OKAY;
}

SCIP_DECL_SEPAEXECLP(idol::SCIPCallbackI::separate_lp) {
    SCIP_CALLBACK_GUARD(
        auto* self = reinterpret_cast<SCIPCallbackI*>(Optimizers::SCIP::get_dynamic_lib().SCIPsepaGetData(sepa));
        *result = self->run(InvalidSolution, Mode::Separate, nullptr);
    )
}

// ---------------------------------------------------------------------------------------------------------------------
// Running the callbacks
// ---------------------------------------------------------------------------------------------------------------------

SCIP_RESULT idol::SCIPCallbackI::run(CallbackEvent t_event, Mode t_mode, SCIP_SOL *t_solution) {

    m_mode = t_mode;
    m_solution = t_solution;
    m_cuts.clear();

    for (auto& callback : m_callbacks) {
        execute(*callback, t_event);
    }

    bool violated = false;
    for (const auto& [cut, is_lazy] : m_cuts) {
        violated |= is_violated(cut);
    }

    SCIP_RESULT result;
    if (t_mode == Mode::Check) {
        // Constraints cannot be added while a solution is checked: they are added at the next opportunity, and the
        // solution is rejected if a cut is violated.
        for (auto& cut : m_cuts) {
            m_pending_cuts.emplace_back(std::move(cut));
        }
        result = violated ? SCIP_INFEASIBLE : SCIP_FEASIBLE;
    } else {
        for (const auto& [cut, is_lazy] : m_pending_cuts) {
            violated |= is_violated(cut);
        }
        for (auto& cut : m_cuts) {
            m_pending_cuts.emplace_back(std::move(cut));
        }
        flush_pending();
        // Only violated cuts change the current solution; otherwise, the solution is accepted (or not separated).
        if (violated) {
            result = SCIP_CONSADDED;
        } else {
            result = t_mode == Mode::Enforce ? SCIP_FEASIBLE : SCIP_DIDNOTFIND;
        }
    }

    m_mode = Mode::None;
    m_solution = nullptr;
    m_cuts.clear();

    return result;
}

void idol::SCIPCallbackI::flush_pending() {

    for (const auto& [cut, is_lazy] : m_pending_cuts) {
        add_constraint(cut, is_lazy);
    }
    m_pending_cuts.clear();

    auto solutions = std::move(m_pending_solutions);
    m_pending_solutions.clear();
    for (const auto& solution : solutions) {
        try_solution(solution);
    }
}

bool idol::SCIPCallbackI::is_violated(const TempCtr &t_cut) const {

    auto& lib = Optimizers::SCIP::get_dynamic_lib();
    double lhs = 0.;
    for (const auto& [var, coefficient] : t_cut.lhs()) {
        lhs += coefficient * lib.SCIPgetSolVal(m_parent.scip(), m_solution, m_parent.lazy(var).impl().var);
    }

    const double tolerance = m_parent.get_tol_feasibility();
    switch (t_cut.type()) {
        case LessOrEqual: return lhs > t_cut.rhs() + tolerance;
        case GreaterOrEqual: return lhs < t_cut.rhs() - tolerance;
        case Equal: return std::abs(lhs - t_cut.rhs()) > tolerance;
        default: throw Exception("Unexpected constraint type.");
    }
}

void idol::SCIPCallbackI::add_constraint(const TempCtr &t_cut, bool t_is_lazy) {

    auto& lib = Optimizers::SCIP::get_dynamic_lib();
    auto* scip = m_parent.scip();

    // During the solve, constraints are expressed with the variables of the transformed problem.
    std::vector<SCIP_VAR*> vars;
    std::vector<double> coefficients;
    for (const auto& [var, coefficient] : t_cut.lhs()) {
        SCIP_VAR* transformed = nullptr;
        SCIP_CHECK(lib.SCIPgetTransformedVar(scip, m_parent.lazy(var).impl().var, &transformed));
        vars.push_back(transformed);
        coefficients.push_back(coefficient);
    }

    const double infinity = lib.SCIPinfinity(scip);
    double lhs = -infinity, rhs = infinity;
    switch (t_cut.type()) {
        case LessOrEqual: rhs = t_cut.rhs(); break;
        case GreaterOrEqual: lhs = t_cut.rhs(); break;
        case Equal: lhs = rhs = t_cut.rhs(); break;
        default: throw Exception("Unexpected constraint type.");
    }

    // Lazy constraints are part of the problem (checked and enforced); user cuts are only separated, and removable.
    SCIP_CONS* constraint = nullptr;
    SCIP_CHECK(lib.SCIPcreateConsLinear(scip, &constraint, t_is_lazy ? "idol_lazy_cut" : "idol_user_cut",
                                        (int) vars.size(), vars.data(), coefficients.data(), lhs, rhs,
                                        true,           // initial
                                        true,           // separate
                                        t_is_lazy,      // enforce
                                        t_is_lazy,      // check
                                        true,           // propagate
                                        false,          // local
                                        false,          // modifiable
                                        false,          // dynamic
                                        !t_is_lazy,     // removable
                                        false));        // sticking at node
    SCIP_CHECK(lib.SCIPaddCons(scip, constraint));
    SCIP_CHECK(lib.SCIPreleaseCons(scip, &constraint));
}

void idol::SCIPCallbackI::try_solution(const PrimalPoint &t_solution) {

    auto& lib = Optimizers::SCIP::get_dynamic_lib();
    auto* scip = m_parent.scip();

    // A solution of the original problem, which SCIP checks before storing it.
    SCIP_SOL* solution = nullptr;
    SCIP_CHECK(lib.SCIPcreateOrigSol(scip, &solution, nullptr));
    for (const auto& var : m_parent.parent().vars()) {
        SCIP_CHECK(lib.SCIPsetSolVal(scip, solution, m_parent.lazy(var).impl().var, t_solution.get(var)));
    }
    SCIP_Bool stored = false;
    SCIP_CHECK(lib.SCIPtrySolFree(scip, &solution, false, false, true, true, true, &stored));
}

// ---------------------------------------------------------------------------------------------------------------------
// Callback interface
// ---------------------------------------------------------------------------------------------------------------------

const idol::Model &idol::SCIPCallbackI::original_model() const {
    return m_parent.parent();
}

void idol::SCIPCallbackI::add_lazy_cut(const TempCtr &t_lazy_cut) {
    if (m_mode == Mode::None) {
        throw Exception("Lazy cuts can only be added during a callback.");
    }
    if (!m_parent.m_lazy_cuts) {
        throw Exception("Lazy cuts with SCIP require the lazy-cut option, see SCIP::with_lazy_cut.");
    }
    m_cuts.emplace_back(t_lazy_cut, true);
}

void idol::SCIPCallbackI::add_user_cut(const TempCtr &t_user_cut) {
    if (m_mode == Mode::None) {
        throw Exception("User cuts can only be added during a callback.");
    }
    m_cuts.emplace_back(t_user_cut, false);
}

void idol::SCIPCallbackI::submit_heuristic_solution(PrimalPoint t_solution) {
    // Trying a solution while another one is checked would check recursively: it is postponed.
    if (m_mode == Mode::Check) {
        m_pending_solutions.emplace_back(std::move(t_solution));
        return;
    }
    try_solution(t_solution);
}

idol::PrimalPoint idol::SCIPCallbackI::primal_solution() const {

    auto& lib = Optimizers::SCIP::get_dynamic_lib();
    auto* scip = m_parent.scip();
    const auto& model = m_parent.parent();

    PrimalPoint result;
    for (const auto& var : model.vars()) {
        result.set(var, lib.SCIPgetSolVal(scip, m_solution, m_parent.lazy(var).impl().var));
    }

    if (m_solution) {
        result.set_objective_value(lib.SCIPgetSolOrigObj(scip, m_solution));
    } else {
        result.set_objective_value(evaluate(model.get_obj_expr(), result));
    }

    result.set_status(Optimal);
    result.set_reason(Proved);
    return result;
}

const idol::Timer &idol::SCIPCallbackI::time() const {
    return m_parent.time();
}

double idol::SCIPCallbackI::best_obj() const {
    auto& lib = Optimizers::SCIP::get_dynamic_lib();
    const double value = lib.SCIPgetPrimalbound(m_parent.scip());
    return value >= lib.SCIPinfinity(m_parent.scip()) ? Inf : value;
}

double idol::SCIPCallbackI::best_bound() const {
    auto& lib = Optimizers::SCIP::get_dynamic_lib();
    const double value = lib.SCIPgetDualbound(m_parent.scip());
    return value <= -lib.SCIPinfinity(m_parent.scip()) ? -Inf : value;
}

unsigned int idol::SCIPCallbackI::node_count() const {
    return (unsigned int) Optimizers::SCIP::get_dynamic_lib().SCIPgetNNodes(m_parent.scip());
}

void idol::SCIPCallbackI::terminate() {
    m_parent.terminate();
}
