//
// Created by henri on 22.12.26.
//

#ifndef IDOL_ROBUST_KADAPTABILITYBRANCHANDBOUND_H
#define IDOL_ROBUST_KADAPTABILITYBRANCHANDBOUND_H

#include <list>
#include <memory>
#include <optional>
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/robust/modeling/Description.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/BranchingRuleFactory.h"
#include "ScenarioBranching.h"

namespace idol::Robust {
    class KAdaptabilityBranchAndBound;
}

/**
 * The K-adaptability branch-and-bound of Subramanyam, Gounaris and Wiesemann (2020), which solves
 *
 *     min_{x in X} max_{u in U} min_{k = 1, ..., K} { c(u)^T x + d(u)^T y^k : y^k in Y(x, u) }
 *
 * over x and K second-stage policies y^1, ..., y^K decided here and now. It solves the scenario-based formulation
 * (Robust::KAdaptability::Formulation), whose scenarios are assigned to the policies by branching, with one of:
 *
 * - idol::Cplex: the branch-and-cut of CPLEX with control callbacks, as in the original implementation
 *   (Robust::KAdaptability::CplexBranchAndCut);
 * - idol::BranchAndBound<Robust::KAdaptability::NodeInfo>: a branch-and-bound of idol whose branching rule is replaced
 *   by Robust::KAdaptability::ScenarioBranching, with the variable branching rule given by with_branching_rule
 *   (MostInfeasible by default). With a continuous relaxation as node optimizer, it is the same algorithm as with
 *   CPLEX; with a MILP solver as node optimizer, it is the branch-and-bound over scenario assignments of the paper.
 *
 * The separation problems are MILPs solved by the separation optimizer. Without initial scenario, the search starts
 * from a point of the uncertainty set.
 */
class idol::Robust::KAdaptabilityBranchAndBound : public OptimizerFactoryWithDefaultParameters<KAdaptabilityBranchAndBound> {
    const Description& m_robust_description;
    const Bilevel::Description& m_bilevel_description;
    unsigned int m_n_policies;
    std::unique_ptr<OptimizerFactory> m_optimizer;
    std::unique_ptr<OptimizerFactory> m_separation_optimizer;
    std::unique_ptr<BranchingRuleFactory<KAdaptability::NodeInfo>> m_branching_rule;
    std::optional<bool> m_alternate;
    std::optional<bool> m_static_warm_start;
    std::list<PrimalPoint> m_initial_scenarios;

    template<class ReturnT, class T> using only_if_has_Strategy = typename std::pair<typename T::template Strategy<KAdaptability::NodeInfo>, ReturnT>::second_type;
protected:
    [[nodiscard]] Optimizer* create(const Model& t_model) const override;
public:
    KAdaptabilityBranchAndBound(const Description& t_robust_description,
                                const Bilevel::Description& t_bilevel_description,
                                unsigned int t_n_policies);

    KAdaptabilityBranchAndBound(const KAdaptabilityBranchAndBound& t_src);

    [[nodiscard]] KAdaptabilityBranchAndBound* clone() const override;

    /** The optimizer of the formulation: idol::Cplex or idol::BranchAndBound<Robust::KAdaptability::NodeInfo>. */
    KAdaptabilityBranchAndBound& with_optimizer(const OptimizerFactory& t_optimizer);

    KAdaptabilityBranchAndBound& with_separation_optimizer(const OptimizerFactory& t_optimizer);

    /** The variable branching rule of the idol branch-and-bound. */
    KAdaptabilityBranchAndBound& with_branching_rule(const BranchingRuleFactory<KAdaptability::NodeInfo>& t_branching_rule);

    template<class BranchingRuleFactoryT>
    only_if_has_Strategy<KAdaptabilityBranchAndBound&, BranchingRuleFactoryT> with_branching_rule(const BranchingRuleFactoryT& t_branching_rule) {
        return with_branching_rule(typename BranchingRuleFactoryT::template Strategy<KAdaptability::NodeInfo>(t_branching_rule));
    }

    /** Whether the children of a variable branching are first branched on a violated scenario of the pool (default: true). */
    KAdaptabilityBranchAndBound& with_alternating_branching(bool t_value);

    /**
     * Whether, for K > 1, the static robust problem (K = 1) is solved first, with the same optimizers, as in the
     * original implementation (default: true). Its solution, with K identical policies, is the first incumbent, and
     * the worst-case scenario of its solution is the scenario assigned to the first policy at the root node.
     */
    KAdaptabilityBranchAndBound& with_static_warm_start(bool t_value);

    /** A scenario assigned to the first policy at the root node (without the static warm start). */
    KAdaptabilityBranchAndBound& add_initial_scenario(PrimalPoint t_scenario);
};

#endif //IDOL_ROBUST_KADAPTABILITYBRANCHANDBOUND_H
