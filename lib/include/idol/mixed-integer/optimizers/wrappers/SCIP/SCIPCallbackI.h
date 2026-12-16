//
// Created by henri on 15.12.26.
//

#ifndef IDOL_SCIPCALLBACKI_H
#define IDOL_SCIPCALLBACKI_H

#include <list>
#include <memory>
#include "idol/mixed-integer/modeling/constraints/TempCtr.h"
#include "idol/mixed-integer/optimizers/callbacks/Callback.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/headers/header_scip.h"

namespace idol {
    namespace Optimizers {
        class SCIP;
    }
    class SCIPCallbackI;
}

/**
 * Universal callbacks for SCIP, through a constraint handler and a separator.
 *
 * - IncumbentSolution: candidate integer solutions. The constraint handler checks every candidate (CONSCHECK): if a
 *   callback adds a cut violated by the candidate, the candidate is rejected. It enforces integral LP and pseudo
 *   solutions (CONSENFOLP, CONSENFOPS, with a priority below integrality): the cuts are added as constraints.
 * - InvalidSolution: LP solutions of the nodes, given to the separator; the cuts are added as constraints.
 *
 * Lazy cuts become globally valid constraints that are checked and enforced; user cuts become removable constraints
 * that are only separated. Constraints cannot be added while a solution is checked: the cuts found then are added at
 * the next enforcement or separation, and heuristic solutions submitted then are tried at the next opportunity. Lazy
 * cuts require the lazy-cut option (SCIP::with_lazy_cut), which disables the dual reductions they could invalidate
 * (misc/allowstrongdualreds, misc/allowweakdualreds); otherwise, SCIP keeps its default settings.
 */
class idol::SCIPCallbackI : public CallbackI {
public:
    enum class Mode { None, Check, Enforce, Separate };
private:
    Optimizers::SCIP& m_parent;
    std::list<std::unique_ptr<Callback>> m_callbacks;
    bool m_is_included = false;

    // Context of the current call
    Mode m_mode = Mode::None;
    SCIP_SOL* m_solution = nullptr;               // nullptr: the current LP or pseudo solution
    std::list<std::pair<TempCtr, bool>> m_cuts;   // cuts of the current call, and whether they are lazy
    std::list<std::pair<TempCtr, bool>> m_pending_cuts;   // found while checking a solution
    std::list<PrimalPoint> m_pending_solutions;           // submitted while checking a solution

    [[nodiscard]] bool is_violated(const TempCtr& t_cut) const;
    void add_constraint(const TempCtr& t_cut, bool t_is_lazy);
    void try_solution(const PrimalPoint& t_solution);
    void flush_pending();
public:
    explicit SCIPCallbackI(Optimizers::SCIP& t_parent);

    void add_callback(Callback* t_callback);

    /** Includes the constraint handler and the separator in SCIP, once. */
    void include();

    /** Runs the callbacks for an event and acts on their cuts according to the mode. */
    SCIP_RESULT run(CallbackEvent t_event, Mode t_mode, SCIP_SOL* t_solution);

    static SCIP_DECL_CONSENFOLP(enforce_lp);
    static SCIP_DECL_CONSENFOPS(enforce_pseudo);
    static SCIP_DECL_CONSCHECK(check);
    static SCIP_DECL_CONSLOCK(lock);
    static SCIP_DECL_SEPAEXECLP(separate_lp);
protected:
    [[nodiscard]] const Model& original_model() const override;
    void add_lazy_cut(const TempCtr& t_lazy_cut) override;
    void add_user_cut(const TempCtr& t_user_cut) override;
    void submit_heuristic_solution(PrimalPoint t_solution) override;
    [[nodiscard]] PrimalPoint primal_solution() const override;
    [[nodiscard]] const Timer &time() const override;
    [[nodiscard]] double best_obj() const override;
    [[nodiscard]] double best_bound() const override;
    [[nodiscard]] unsigned int node_count() const override;
    void terminate() override;
};

#endif //IDOL_SCIPCALLBACKI_H
