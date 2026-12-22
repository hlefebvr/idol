//
// Created by henri on 15.12.26.
//

#ifndef IDOL_SCIP_H
#define IDOL_SCIP_H

#include <list>
#include <memory>
#include <optional>
#include <string>
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/general/optimizers/OptimizerFactoryWithUniversalCallbacks.h"
#include "idol/general/utils/Map.h"
#include "idol/mixed-integer/optimizers/callbacks/CallbackFactory.h"

namespace idol {
    class SCIP;
}

/**
 * The SCIP optimization solver (https://scipopt.org), loaded dynamically at run time (SCIP 10 or later).
 *
 * It solves linear and mixed-integer linear problems, with SOS1 and SOS2 constraints, and quadratic, possibly
 * nonconvex, objectives and constraints, to global optimality. Universal callbacks are supported: lazy constraints and
 * user cuts, heuristic solutions and termination. SCIP does not provide duals, reduced costs or Farkas certificates.
 *
 * The library is searched for in the environment variable IDOL_SCIP_PATH, then in standard locations.
 */
class idol::SCIP : public OptimizerFactoryWithDefaultParameters<SCIP>, public OptimizerFactoryWithUniversalCallbacks {
    std::optional<bool> m_continuous_relaxation;
    std::optional<bool> m_lazy_cuts;
    std::optional<unsigned int> m_max_n_solution_in_pool;
    std::list<std::unique_ptr<CallbackFactory>> m_callbacks;
    Map<std::string, int> m_int_params;
    Map<std::string, double> m_real_params;
    Map<std::string, bool> m_bool_params;
protected:
    [[nodiscard]] Optimizer *create(const Model &t_model) const override;
public:
    SCIP() = default;

    SCIP(const SCIP& t_src);
    SCIP(SCIP&&) noexcept = default;

    SCIP& operator=(const SCIP&) = delete;
    SCIP& operator=(SCIP&&) noexcept = default;

    /** Solves the continuous relaxation of the problem. */
    static SCIP ContinuousRelaxation();

    SCIP& with_continuous_relaxation_only(bool t_value);

    /** Declares that callbacks may add lazy constraints. Lazy constraints are always accepted; with this option, SCIP
     *  also refrains from reductions that are only valid without them (this is implied by any callback). */
    SCIP& with_lazy_cut(bool t_value) override;

    /** The maximal number of solutions kept by SCIP (parameter limits/maxsol). */
    SCIP& with_max_n_solution_in_pool(unsigned int t_value);

    SCIP& add_callback(const CallbackFactory& t_callback) override;

    /** Sets a SCIP parameter by name, e.g., with_external_param("presolving/maxrounds", 0). */
    SCIP& with_external_param(const std::string& t_param, int t_value);
    SCIP& with_external_param(const std::string& t_param, double t_value);
    SCIP& with_external_param(const std::string& t_param, bool t_value);

    [[nodiscard]] SCIP *clone() const override;
};

#endif //IDOL_SCIP_H
