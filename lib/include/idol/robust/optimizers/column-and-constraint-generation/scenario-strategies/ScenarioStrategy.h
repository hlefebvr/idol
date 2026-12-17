//
// Created by henri on 14.12.26.
//

#ifndef IDOL_CCG_SCENARIOSTRATEGY_H
#define IDOL_CCG_SCENARIOSTRATEGY_H

#include "idol/general/utils/Point.h"
#include "idol/general/utils/exceptions/Exception.h"
#include "idol/general/utils/types.h"

namespace idol {
    class OptimizerFactory;

    namespace CCG {
        class Formulation;
    }

    namespace Robust::CCG {
        class ScenarioStrategy;
    }

    namespace Optimizers::Robust {
        class ColumnAndConstraintGeneration;
    }
}

/**
 * Decides how a scenario is represented in the master problem of column-and-constraint generation: by a copy of the
 * second-stage problem (columns and constraints, Zeng and Zhao, 2013), or by Benders cuts on the second-stage value.
 *
 * The strategy is a configuration object; it is cloned into every optimizer, and its run-local state is reset by
 * initialize() at the start of every run.
 */
class idol::Robust::CCG::ScenarioStrategy {
    idol::Optimizers::Robust::ColumnAndConstraintGeneration* m_parent = nullptr;
protected:
    /** The column-and-constraint generation optimizer that runs the strategy. */
    [[nodiscard]] const idol::Optimizers::Robust::ColumnAndConstraintGeneration& get_parent() const { return *m_parent; }

    /** The formulation of the current run, with its master problem. */
    [[nodiscard]] idol::CCG::Formulation& get_formulation() const;

    /** Adds a scenario as a copy of the second-stage problem. */
    void add_copy(const Point<Var>& t_scenario) const;

    /** The optimizer factory of the master problem. */
    [[nodiscard]] const OptimizerFactory& get_master_optimizer() const;

    /** The last master solution. */
    [[nodiscard]] const PrimalPoint& get_master_solution() const;

    /** Ends the run without proof, e.g., when a sub-problem could not be solved. */
    void stop(SolutionReason t_reason) const;

    /** Called at the start of every run, before the initial scenarios are added. */
    virtual void initialize() {}

    /** Adds an initial scenario, before the first master problem is solved. */
    virtual void add_initial_scenario(const Point<Var>& t_scenario) { add_copy(t_scenario); }

    /** Called once all initial scenarios have been added. */
    virtual void after_initial_scenarios() {}

    /** Adds a scenario found by a separation for the current master solution. Returns whether the master problem
     *  changed: if not, the scenario is already represented at the current master solution. */
    virtual bool add_scenario(const Point<Var>& t_scenario) { add_copy(t_scenario); return true; }
public:
    virtual ~ScenarioStrategy() = default;

    /** Returns a copy of the configuration, without run-local state shared with this object. */
    [[nodiscard]] virtual ScenarioStrategy* clone() const = 0;

    /** Casts the strategy to the desired type, or throws. */
    template<class T> [[nodiscard]] const T& as() const {
        const auto* result = dynamic_cast<const T*>(this);
        if (!result) {
            throw Exception("The scenario strategy could not be cast to the desired type.");
        }
        return *result;
    }

    friend class idol::Optimizers::Robust::ColumnAndConstraintGeneration;
};

#endif //IDOL_CCG_SCENARIOSTRATEGY_H
