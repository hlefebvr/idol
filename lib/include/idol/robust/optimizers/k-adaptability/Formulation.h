//
// Created by henri on 22.12.26.
//

#ifndef IDOL_ROBUST_KADAPTABILITY_FORMULATION_H
#define IDOL_ROBUST_KADAPTABILITY_FORMULATION_H

#include <list>
#include <optional>
#include <vector>
#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/robust/modeling/Description.h"
#include "idol/bilevel/modeling/Description.h"

namespace idol::Robust::KAdaptability {
    class Formulation;
}

/**
 * The scenario-based K-adaptability problem of Subramanyam, Gounaris and Wiesemann (2020). For a two-stage robust
 * problem min_{x in X} max_{u in U} min_{y in Y(x, u)} c(u)^T x + d(u)^T y, and K second-stage policies y^1, ..., y^K,
 * it reads
 *
 *     min  c^T x + eta
 *     s.t. x in X, y^k satisfies the deterministic second-stage constraints,  k = 1, ..., K,
 *          eta >= c(u)^T x - c^T x + d(u)^T y^k and T(u) x + W y^k >= h(u),  for every scenario u assigned to policy k.
 *
 * A row is a scenario constraint if one of its coefficients or its right-hand side is uncertain; every other row with
 * a second-stage variable is copied once per policy, and the rows with first-stage variables only are copied once.
 * The deterministic first-stage cost c^T x is in the objective; its uncertain part is in the epigraph.
 */
class idol::Robust::KAdaptability::Formulation {
    const Model& m_parent;
    const Description& m_robust_description;
    const Bilevel::Description& m_bilevel_description;
    const unsigned int m_n_policies;
    Model m_model;
    std::optional<Var> m_epigraph;
    std::vector<std::vector<std::optional<Var>>> m_policy_variables; // [policy][index of the variable in the parent]
    std::vector<Ctr> m_scenario_constraints;

    void add_first_stage_variables();
    void add_policies();
    void add_deterministic_constraints();
    [[nodiscard]] const Var& variable_of_policy(unsigned int t_policy, const Var& t_var) const;
    [[nodiscard]] LinExpr<Var> second_stage_cost(unsigned int t_policy, const Point<Var>& t_scenario) const;
    [[nodiscard]] TempCtr scenario_constraint(unsigned int t_policy, const Ctr& t_ctr, const Point<Var>& t_scenario) const;
public:
    Formulation(const Model& t_parent,
                const Description& t_robust_description,
                const Bilevel::Description& t_bilevel_description,
                unsigned int t_n_policies);

    [[nodiscard]] Model& model() { return m_model; }
    [[nodiscard]] const Model& model() const { return m_model; }
    [[nodiscard]] const Model& parent() const { return m_parent; }
    [[nodiscard]] const Description& robust_description() const { return m_robust_description; }
    [[nodiscard]] unsigned int n_policies() const { return m_n_policies; }
    [[nodiscard]] bool is_first_stage(const Var& t_var) const { return !m_bilevel_description.is_lower(t_var); }
    [[nodiscard]] const Var& epigraph() const { return *m_epigraph; }

    /** The copy of a second-stage variable for a policy, or the variable itself if it is first-stage. */
    [[nodiscard]] const Var& policy_variable(unsigned int t_policy, const Var& t_var) const { return variable_of_policy(t_policy, t_var); }

    /** The constraints that make the policy feasible and cheaper than eta for the scenario. */
    [[nodiscard]] std::list<TempCtr> scenario_constraints(unsigned int t_policy, const Point<Var>& t_scenario) const;

    void add_scenario(unsigned int t_policy, const Point<Var>& t_scenario);

    /**
     * The point of this formulation in which every policy is policy 0 of a point of another formulation of the same
     * problem (e.g., a static robust solution when the other formulation has one policy), with the given epigraph value.
     */
    [[nodiscard]] PrimalPoint point_with_identical_policies(const Formulation& t_other, const Point<Var>& t_point, double t_epigraph) const;

    /**
     * The violations of the scenario constraints of a policy at a point of the formulation, as affine functions of
     * the uncertain parameters: the policy is feasible and cheaper than eta for a scenario u if and only if all of
     * them are nonpositive at u. An equality gives two violations.
     */
    [[nodiscard]] std::list<AffExpr<Var>> violations(unsigned int t_policy, const Point<Var>& t_point) const;

    /**
     * The policies to which a new scenario is assigned at a node in which the first t_n_active_policies policies
     * have scenarios: the unused policies are interchangeable, so that only the first of them is a candidate.
     */
    [[nodiscard]] std::vector<unsigned int> candidate_policies(unsigned int t_n_active_policies) const;
};

#endif //IDOL_ROBUST_KADAPTABILITY_FORMULATION_H
