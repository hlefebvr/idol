//
// Created by Henri on 21/01/2026.
//

#ifndef IDOL_CCG_UNIFIEDSEPARATION_H
#define IDOL_CCG_UNIFIEDSEPARATION_H
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/robust/optimizers/column-and-constraint-generation/separation/Separation.h"
#include <unordered_map>

namespace idol::Robust::CCG {
    class UnifiedSeparation;
}

namespace idol {
    static double overestimate(const AffExpr<Var>& t_expr,
        const std::function<double(const Var&)>& t_get_var_lb,
        const std::function<double(const Var&)>& t_get_var_ub);
    static double underestimate(const AffExpr<Var>& t_expr,
        const std::function<double(const Var&)>& t_get_var_lb,
        const std::function<double(const Var&)>& t_get_var_ub);
}

class idol::Robust::CCG::UnifiedSeparation : public idol::Robust::CCG::Separation {
    std::unique_ptr<OptimizerFactory> m_single_level_optimizer;
    std::unique_ptr<OptimizerFactory> m_bilevel_optimizer;
    std::optional<bool> m_with_zero_one_uncertainty_set;
    bool m_use_intrinsic_bounds = false;
    double m_M = 1;
    double m_kappa = 0;
    std::vector<Var> m_slack_for_constraints;
    std::optional<Var> m_slack_for_objective;
    // With intrinsic bounds, the second-stage bounds deduced for the master solution (deduce_second_stage_bounds), by id
    std::optional<std::unordered_map<unsigned int, std::pair<double, double>>> m_second_stage_bounds;

    UnifiedSeparation(const UnifiedSeparation& t_src);
    [[nodiscard]] bool uses_intrinsic_bounds() const { return m_use_intrinsic_bounds || !m_bilevel_optimizer; }
    [[nodiscard]] std::pair<double, double> second_stage_bounds(const Var& t_var) const;
    void compute_kappa(const Model& t_separation_model, const Bilevel::Description& t_separation_bilevel_description);
public:
    [[nodiscard]] bool certifies_optimality() const override { return true; }
    [[nodiscard]] bool checks_feasibility() const override { return true; }
    UnifiedSeparation() = default;

    void operator()() override;
    [[nodiscard]] Separation* clone() const override { return new UnifiedSeparation(*this); }

    UnifiedSeparation& with_single_level_optimizer(const OptimizerFactory& t_optimizer);

    /** Solves the unified max-min separation with any compatible bilevel optimizer. */
    UnifiedSeparation& with_bilevel_optimizer(const OptimizerFactory& t_optimizer);

    /** Supplies bounds implied by the unified slack formulation to a Big-M reformulation. */
    UnifiedSeparation& with_intrinsic_bounds(bool t_value = true);

    UnifiedSeparation& with_binary_uncertainty_set(bool t_value);

    std::pair<idol::Model, idol::Bilevel::Description> build_separation_problem() override;

    class BoundProvider : public idol::Reformulators::KKT::BoundProvider {
        const UnifiedSeparation& m_parent;
    public:
        BoundProvider(const UnifiedSeparation& t_parent);

        double get_var_lb(const Var& t_var) override;
        double get_var_ub(const Var& t_var) override;
        double get_ctr_dual_lb(const Ctr &t_ctr) override;
        double get_ctr_dual_ub(const Ctr &t_ctr) override;
        double get_ctr_slack_lb(const Ctr &t_ctr) override;
        double get_ctr_slack_ub(const Ctr &t_ctr) override;
        double get_var_lb_dual_ub(const Var &t_var) override;
        double get_var_ub_dual_lb(const Var &t_var) override;
        [[nodiscard]] BoundProvider *clone() const override { return new BoundProvider(*this); }
    };
};

#endif //IDOL_CCG_UNIFIEDSEPARATION_H
