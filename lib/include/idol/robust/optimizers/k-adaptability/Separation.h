//
// Created by henri on 22.12.26.
//

#ifndef IDOL_ROBUST_KADAPTABILITY_SEPARATION_H
#define IDOL_ROBUST_KADAPTABILITY_SEPARATION_H

#include <memory>
#include <optional>
#include <vector>
#include "Formulation.h"
#include "idol/general/optimizers/OptimizerFactory.h"

namespace idol::Robust::KAdaptability {
    class Separation;
    class SeparationTimeLimit;
}

/** Thrown when the time limit is reached while solving a separation problem: whether the point is covered is unknown. */
class idol::Robust::KAdaptability::SeparationTimeLimit : public Exception {
public:
    SeparationTimeLimit() : Exception("The time limit was reached while solving a K-adaptability separation problem.") {}
};

/**
 * The separation problem of K-adaptability: given a point (x, eta, y^1, ..., y^K) of the formulation, find a scenario
 * u for which no policy is feasible and cheaper than eta, i.e., for which
 *
 *     min_k max_j v_{kj}(u) > tolerance,
 *
 * where v_{kj} are the violations of the scenario constraints of policy k (Formulation::violations). The scenarios
 * found are kept in a pool, which is searched first.
 *
 * The exact separation problem is the MILP of Subramanyam, Gounaris and Wiesemann (2020),
 *
 *     max  tau
 *     s.t. u in U,  sum_j z_{kj} = 1,  tau <= sum_j v_{kj}(u) z_{kj},  z_{kj} binary,  k = 1, ..., K,
 *
 * in which the products u_i z_{kj} are linearized exactly with the bounds of u (McCormick).
 */
class idol::Robust::KAdaptability::Separation {
    const Formulation& m_formulation;
    std::unique_ptr<OptimizerFactory> m_optimizer_factory;
    const double m_tolerance;
    std::vector<PrimalPoint> m_pool;
    std::optional<Map<Var, std::pair<double, double>>> m_uncertainty_bounds;

    [[nodiscard]] std::vector<std::list<AffExpr<Var>>> policy_violations(const Point<Var>& t_point) const;
    [[nodiscard]] static double violation(const std::vector<std::list<AffExpr<Var>>>& t_policy_violations, const Point<Var>& t_scenario);
    const Map<Var, std::pair<double, double>>& uncertainty_bounds();
public:
    Separation(const Formulation& t_formulation, const OptimizerFactory& t_optimizer_factory, double t_tolerance);

    unsigned int add_to_pool(PrimalPoint t_scenario);
    [[nodiscard]] const PrimalPoint& scenario(unsigned int t_index) const { return m_pool.at(t_index); }
    [[nodiscard]] unsigned int pool_size() const { return m_pool.size(); }
    [[nodiscard]] const std::vector<PrimalPoint>& pool() const { return m_pool; }
    [[nodiscard]] double tolerance() const { return m_tolerance; }

    /** By how much the best policy violates the scenario at the point: positive if the scenario is not covered. */
    [[nodiscard]] double violation(const Point<Var>& t_point, const Point<Var>& t_scenario) const;

    /** The scenario of the pool with the largest violation, if it exceeds the tolerance. */
    [[nodiscard]] std::optional<unsigned int> most_violated_in_pool(const Point<Var>& t_point, double t_tolerance) const;

    /** The pool first, then the exact separation problem (worst_case_scenario), whose scenario is added to the pool. */
    std::optional<unsigned int> find_violated_scenario(const Point<Var>& t_point, double t_time_limit);

    /** The scenario with the largest violation at the point, and its violation, whether positive or not. */
    std::pair<PrimalPoint, double> worst_case_scenario(const Point<Var>& t_point, double t_time_limit);

    /** A point of the uncertainty set. */
    PrimalPoint any_scenario(double t_time_limit) const;
};

#endif //IDOL_ROBUST_KADAPTABILITY_SEPARATION_H
