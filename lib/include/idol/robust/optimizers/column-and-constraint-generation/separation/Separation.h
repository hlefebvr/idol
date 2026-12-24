//
// Created by Henri on 21/01/2026.
//

#ifndef IDOL_CCG_SEPARATION_H
#define IDOL_CCG_SEPARATION_H
#include "idol/general/utils/IteratorForward.h"
#include "idol/general/utils/Point.h"
#include "idol/robust/modeling/Description.h"
#include "idol/bilevel/modeling/Description.h"
#include <optional>

namespace idol {
    namespace Bilevel {
        class Description;
    }

    namespace CCG {
        class Formulation;
    }

    namespace Robust::CCG {
        class Separation;
        class ScenarioStrategy;
    }

    namespace Optimizers::Robust {
        class ColumnAndConstraintGeneration;
    }
}

class idol::Robust::CCG::Separation {
    std::optional<VarType> m_uncertainty_var_type;
    std::vector<PrimalPoint> m_scenarios;
    std::optional<double> m_submitted_upper_bound;
    std::optional<double> m_submitted_estimate;
    bool m_master_updated = false;
    SolutionStatus m_status = Loaded;
    SolutionReason m_reason = NotSpecified;
    idol::Optimizers::Robust::ColumnAndConstraintGeneration* m_parent = nullptr;
protected:
    [[nodiscard]] VarType uncertainty_var_type(VarType t_original) const {
        return m_uncertainty_var_type.value_or(t_original);
    }
    virtual void operator()() = 0;
    // Called at the start of every outer optimization run; state kept across separation calls is reset here.
    virtual void initialize() {}
    void submit_upper_bound(double t_value);
    // Submits an uncertified estimate of the robust value of the current master solution (deferred certification).
    void submit_estimated_upper_bound(double t_value);

    struct Certification {
        SolutionStatus status = Loaded;
        SolutionReason reason = NotSpecified;
        std::optional<double> upper_bound; // certified upper bound on the robust value of the estimated incumbent
    };
    // Certifies the best estimate submitted by this separation during the current run.
    virtual Certification certify_best_estimate();
    void add_scenario(PrimalPoint t_scenario) { m_scenarios.emplace_back(std::move(t_scenario)); }
    // Reports that the separation changed the master problem itself (e.g., Benders cuts for pooled scenarios).
    void notify_master_updated() { m_master_updated = true; }
    [[nodiscard]] idol::Robust::CCG::ScenarioStrategy& get_scenario_strategy() const;
    void clear_scenarios() { m_scenarios.clear(); }
    void terminate();
    void set_status(SolutionStatus t_status, SolutionReason t_reason);

    [[nodiscard]] const PrimalPoint& get_master_solution() const;
    [[nodiscard]] Env& get_env() const;
    [[nodiscard]] const idol::Optimizers::Robust::ColumnAndConstraintGeneration& get_parent() const { return *m_parent; }
    [[nodiscard]] const idol::Robust::Description& get_robust_description() const;
    [[nodiscard]] const idol::Bilevel::Description& get_bilevel_description() const;
    [[nodiscard]] const idol::CCG::Formulation& get_formulation() const;
public:
    virtual ~Separation() = default;

    /** Chooses a local uncertainty representation. The caller must certify that it preserves
     *  worst-case separation values for the problem class. */
    void with_uncertainty_var_type(VarType t_type) { m_uncertainty_var_type = t_type; }

    [[nodiscard]] auto scenarios() const { return ConstIteratorForward(m_scenarios); }

    [[nodiscard]] virtual Separation* clone() const = 0;

    // Whether the separation refines the representation of scenarios already in the master problem (an inner loop),
    // rather than searching for new scenarios. Iterations ending with an inner separation are not counted as
    // iterations of column-and-constraint generation.
    [[nodiscard]] virtual bool is_inner() const { return false; }

    // An optimal solve with no new scenario certifies the current recourse value.
    [[nodiscard]] virtual bool certifies_optimality() const { return false; }
    // Override for a separator that can prove robust recourse feasibility.
    [[nodiscard]] virtual bool checks_feasibility() const { return false; }
    // Override when the separator's bound is valid only after that proof, or
    // under the complete-recourse assumption when no feasibility check exists.
    [[nodiscard]] virtual bool requires_feasibility_certificate() const { return false; }

    virtual std::pair<idol::Model, idol::Bilevel::Description> build_separation_problem();

    friend class idol::Optimizers::Robust::ColumnAndConstraintGeneration;
};

#endif //IDOL_CCG_SEPARATION_H
