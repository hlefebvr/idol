//
// Created by henri on 14.12.26.
//

#ifndef IDOL_CCG_MASTERSTRATEGY_H
#define IDOL_CCG_MASTERSTRATEGY_H

#include <optional>
#include "idol/general/utils/exceptions/Exception.h"

namespace idol {
    class Model;

    namespace Robust::CCG {
        class MasterStrategy;
    }

    namespace Optimizers::Robust {
        class ColumnAndConstraintGeneration;
    }
}

/**
 * Decides how the master problem of column-and-constraint generation is solved and which lower bound it provides.
 *
 * The strategy is a configuration object; it is cloned into every optimizer, and its run-local state is reset by
 * initialize() at the start of every run.
 */
class idol::Robust::CCG::MasterStrategy {
    idol::Optimizers::Robust::ColumnAndConstraintGeneration* m_parent = nullptr;
protected:
    /** The column-and-constraint generation optimizer that runs the strategy. */
    [[nodiscard]] const idol::Optimizers::Robust::ColumnAndConstraintGeneration& get_parent() const { return *m_parent; }

    /** The master problem of the current run. */
    [[nodiscard]] Model& get_master() const;

    /** Called at the start of every run, once the master problem has its optimizer. */
    virtual void initialize() {}

    /** Solves the master problem. */
    virtual void solve_master_problem();

    /** Whether a master solve that stopped with a feasible solution, before the time budget of the run is exhausted,
     *  provides a usable first-stage solution. */
    [[nodiscard]] virtual bool accepts_stopped_master_problem() const { return false; }

    /** Returns a lower bound on the robust problem that is valid from the last master solve, if any. */
    virtual std::optional<double> process_master_problem();

    /**
     * Called after the separation of a master solution. Returns true if the master problem will be solved more
     * accurately at the next iteration, false if solving it again would bring nothing new.
     */
    virtual bool backtrack(bool t_scenarios_added) { return false; }
public:
    virtual ~MasterStrategy() = default;

    /** Returns a copy of the configuration, without run-local state shared with this object. */
    [[nodiscard]] virtual MasterStrategy* clone() const = 0;

    /** Casts the strategy to the desired type, or throws. */
    template<class T> [[nodiscard]] const T& as() const {
        const auto* result = dynamic_cast<const T*>(this);
        if (!result) {
            throw Exception("The master strategy could not be cast to the desired type.");
        }
        return *result;
    }

    friend class idol::Optimizers::Robust::ColumnAndConstraintGeneration;
};

#endif //IDOL_CCG_MASTERSTRATEGY_H
