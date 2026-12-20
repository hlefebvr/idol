//
// Created by henri on 29.11.24.
//

#ifndef IDOL_BILEVEL_MINMAX_DUALIZE_H
#define IDOL_BILEVEL_MINMAX_DUALIZE_H

#include <optional>
#include <utility>
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"
#include "idol/mixed-integer/modeling/models/KKT.h"

namespace idol::Bilevel::MinMax {
    class Dualize;
}

class idol::Bilevel::MinMax::Dualize : public OptimizerFactoryWithDefaultParameters<Dualize>, public Bilevel::OptimizerInterface {
public:
    enum class UncertaintyReformulation { None, KKT_NLP, KKT_SOS1, KKT_BigM, StrongDuality_NLP, Bilevel_BEERS };
private:
    const Bilevel::Description* m_description = nullptr;
    std::unique_ptr<OptimizerFactory> m_single_level_optimizer;
    std::unique_ptr<OptimizerFactory> m_uncertainty_optimizer;
    std::unique_ptr<Reformulators::KKT::BoundProvider> m_bound_provider;
    std::optional<bool> m_linearize;
    std::vector<Var> m_binary_leader_conversion;
    UncertaintyReformulation m_uncertainty_reformulation = UncertaintyReformulation::None;
protected:
    [[nodiscard]] Optimizer *create(const Model &t_model) const override;
public:
    Dualize();

    explicit Dualize(const Bilevel::Description& t_description);

    Dualize(const Dualize& t_src);

    [[nodiscard]] OptimizerFactory *clone() const override;

    void set_bilevel_description(const Description &t_bilevel_description) override;

    Dualize& with_single_level_optimizer(const OptimizerFactory& t_deterministic_optimizer);

    /**
     * Sets bounds on the duals of the follower's constraints. By default, the products of the leader's binary variables
     * and these duals in the objective are then linearized (see with_linearization).
     */
    Dualize& with_bound_provider(const Reformulators::KKT::BoundProvider& t_bound_provider);

    /**
     * Whether the products of the leader's variables and the duals in the objective are linearized, which requires bounds
     * on the duals (with_bound_provider) and binary leader variables in these products. Without linearization, the
     * products stay in the objective (a nonconvex problem for the single-level optimizer), and the duals are bounded if
     * bounds are given. By default, the products are linearized if and only if bounds are given.
     */
    Dualize& with_linearization(bool t_value);

    /** Use certified binary vertices for continuous leader variables in the local dualized formulation. */
    Dualize& with_binary_leader_conversion(const std::vector<Var>& t_variables);

    /** After dualizing continuous recourse, enforce optimality of the continuous uncertainty maximization. */
    Dualize& with_uncertainty_reformulation(UncertaintyReformulation t_value);

    /** Bilevel solver for the dualized continuous-uncertainty problem (Bilevel_BEERS mode). */
    Dualize& with_uncertainty_optimizer(const OptimizerFactory& t_optimizer);

    Dualize& operator+=(const OptimizerFactory& t_optimizer) { return with_single_level_optimizer(t_optimizer); }

    static Model make_model(const Model& t_model, const Bilevel::Description& t_description);

    static Model make_model(const Model& t_model, const Bilevel::Description& t_description, ::idol::Reformulators::KKT::BoundProvider& t_bound_provider, bool t_linearize = true);

    static Model make_model(const Model& t_model, const Bilevel::Description& t_description,
                            UncertaintyReformulation t_reformulation,
                            ::idol::Reformulators::KKT::BoundProvider* t_bound_provider = nullptr);

    static std::pair<Model, Bilevel::Description> make_uncertainty_bilevel_model(
        const Model& t_model, const Bilevel::Description& t_description);

    static std::pair<Model, Bilevel::Description> make_uncertainty_bilevel_model(
        const Model& t_model, const Bilevel::Description& t_description, const Model& t_recourse_dual);
};

namespace idol {
    static Bilevel::MinMax::Dualize operator+(const Bilevel::MinMax::Dualize& t_MINMAX_DUALIZE, const OptimizerFactory& t_optimizer) {
        Bilevel::MinMax::Dualize result(t_MINMAX_DUALIZE);
        result += t_optimizer;
        return result;
    }
}

#endif //IDOL_BILEVEL_MINMAX_DUALIZE_H
