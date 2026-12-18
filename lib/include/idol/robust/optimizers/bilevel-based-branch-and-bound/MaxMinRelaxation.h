//
// Created by Henri on 01/06/2026.
//

#ifndef IDOL_ROBUST_BBBB_H
#define IDOL_ROBUST_BBBB_H

#include <list>
#include <memory>
#include <idol/general/optimizers/OptimizerFactory.h>
#include <idol/robust/modeling/Description.h>
#include <idol/bilevel/modeling/Description.h>

namespace idol::Robust {
    class MaxMinRelaxation;
}

/**
 * The max-min relaxation of a two-stage robust problem with integer first-stage decisions,
 *
 *     min_{x in X} max_{u in U} min_{y in Y(x, u)} f(x, y, u),
 *
 * to be used as the relaxation of a branch-and-bound over x (Lefebvre, Malaguti and Monaci, 2021). At a node, it is
 *
 *     L_N = max_{u in U} min_{(x, y) in D_N(u)} f(x, y, u),
 *
 * in which x may depend on u: L_N is at most the robust value of the node by the minimax inequality. L_N is the value of
 * a single-stage robust problem in which u is decided and the deterministic point (x, y) lies in a set that depends on
 * u; the relaxation builds it at each node and solves it with the node optimizer, a robust optimizer factory that
 * receives the description of this problem (Robust::OptimizerInterface), e.g., critical-value column-and-constraint
 * generation. If L_N is +infinity, i.e., some scenario has no deterministic point, the node is infeasible.
 *
 * The branching rules (Robust::MaxMin::ConvexCombination, Robust::MaxMin::Centroid) use the cuts of the node optimizer
 * (Optimizers::Robust::CutGenerationInterface), saved in Robust::MaxMin::NodeInfo.
 */
class idol::Robust::MaxMinRelaxation : public OptimizerFactoryWithDefaultParameters<MaxMinRelaxation> {
    const Description& m_description;
    const Bilevel::Description& m_bilevel_description;
    std::unique_ptr<OptimizerFactory> m_node_optimizer_factory;
    std::list<PrimalPoint> m_initial_scenarios;
protected:
    [[nodiscard]] Optimizer* create(const Model& t_model) const override;
    MaxMinRelaxation(const MaxMinRelaxation& t_src);
public:
    MaxMinRelaxation(const Robust::Description& t_description, const Bilevel::Description& t_bilevel_description);

    [[nodiscard]] OptimizerFactory* clone() const override;

    MaxMinRelaxation& with_node_optimizer(const OptimizerFactory& t_optimizer);

    MaxMinRelaxation& add_initial_scenario(PrimalPoint t_scenario);
};

#endif //IDOL_ROBUST_BBBB_H
