//
// Created by Henri on 21/01/2026.
//

#ifndef IDOL_CCG_FEASIBILITYSEPARATION_H
#define IDOL_CCG_FEASIBILITYSEPARATION_H
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/Separation.h"
#include "idol/robust/optimizers/column-and-constraint-generation/ViolationNorm.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include <functional>

namespace idol::Robust::CCG {
    class FeasibilitySeparation;
}

class idol::Robust::CCG::FeasibilitySeparation : public idol::Robust::CCG::Separation {
    std::unique_ptr<OptimizerFactory> m_bilevel_optimizer;
    std::optional<bool> m_with_integer_slack_variables;
    std::optional<bool> m_with_slack_variable_bounding;
    std::optional<bool> m_lazy_certification;
    bool m_intrinsic_dual_bounds = false;
    std::optional<ViolationNorm> m_violation_norm;
    std::optional<bool> m_elastic_linking_rows_only;
    std::unique_ptr<Reformulators::KKT::BoundProvider> m_rigid_row_dual_bounds;

    [[nodiscard]] bool is_rigid(const Ctr& t_ctr) const;

    FeasibilitySeparation(const FeasibilitySeparation& t_src);
public:
    [[nodiscard]] bool checks_feasibility() const override { return true; }
    FeasibilitySeparation() = default;

    void operator()() override;
    [[nodiscard]] Separation* clone() const override { return new FeasibilitySeparation(*this); }

    FeasibilitySeparation& with_bilevel_optimizer(const OptimizerFactory& t_optimizer);

    /** Each unit-cost feasibility slack bounds the dual of its constraint by one. */
    FeasibilitySeparation& with_intrinsic_dual_bounds(bool t_value = true) {
        m_intrinsic_dual_bounds = t_value;
        return *this;
    }

    /**
     * Lets the bilevel optimizer stop at the first scenario with a positive minimal slack, through its best-objective
     * stop; the separation is then solved to proved optimality only when no such scenario exists. Robust feasibility
     * is certified only if the bilevel lower bound is at least minus the feasibility tolerance.
     */
    FeasibilitySeparation& with_lazy_certification(bool t_value);

    FeasibilitySeparation& with_integer_slack_variables(bool t_value);

    FeasibilitySeparation& with_bounds_on_slack_variables(bool t_value);

    /** The norm of the violation that the separation maximizes (L1, by default). */
    FeasibilitySeparation& with_violation_norm(ViolationNorm t_norm);

    /**
     * Relaxes only the second-stage rows with first-stage variables (all rows, by default). The other rows must then
     * be satisfiable for every scenario, or the separation problem has no optimal solution. Their duals are no longer
     * bounded by the slack costs: with intrinsic dual bounds, they are taken from with_rigid_row_dual_bounds.
     */
    FeasibilitySeparation& with_elastic_linking_rows_only(bool t_value);

    /** Bounds on the duals of the rows without slack, for intrinsic dual bounds with elastic linking rows only. They
     *  must be valid for the violation norm: with LInf the duals of the relaxed rows sum to at most one in absolute
     *  value, with L1 each is at most one. */
    FeasibilitySeparation& with_rigid_row_dual_bounds(const Reformulators::KKT::BoundProvider& t_bounds);

    /** Converts a continuous-recourse separation problem into its feasibility-slack problem: the follower minimizes
     *  the sum of the slacks (L1) or the largest slack (LInf) of the lower-level rows; with t_is_rigid, only of the
     *  rows that are not rigid. */
    static void add_feasibility_slacks(Model& t_model, Bilevel::Description& t_description,
                                       bool t_integer_slacks = false, bool t_bound_slacks = false,
                                       ViolationNorm t_norm = ViolationNorm::L1,
                                       const std::function<bool(const Ctr&)>& t_is_rigid = {});

    std::pair<idol::Model, idol::Bilevel::Description> build_separation_problem() override;
};

#endif //IDOL_CCG_FEASIBILITYSEPARATION_H
