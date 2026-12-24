//
// Created by henri on 22.12.26.
//

#ifndef IDOL_ROBUST_KADAPTABILITY_SCENARIOBRANCHING_H
#define IDOL_ROBUST_KADAPTABILITY_SCENARIOBRANCHING_H

#include <map>
#include <set>
#include <memory>
#include "Formulation.h"
#include "Separation.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeUpdator.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/impls/BranchingRule.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/branching-rules/factories/BranchingRuleFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/Optimizers_BranchAndBound.h"

namespace idol::Robust::KAdaptability {
    class NodeInfo;
    class ScenarioBranching;
}

/**
 * A node of the K-adaptability branch-and-bound: the number of policies that have a scenario (the other ones are
 * interchangeable), and whether the node was created by assigning a scenario to a policy.
 */
class idol::Robust::KAdaptability::NodeInfo : public DefaultNodeInfo {
    unsigned int m_n_active_policies = 1;
    bool m_is_scenario_child = false;
public:
    NodeInfo() = default;

    [[nodiscard]] unsigned int n_active_policies() const { return m_n_active_policies; }
    void set_n_active_policies(unsigned int t_n) { m_n_active_policies = t_n; }
    [[nodiscard]] bool is_scenario_child() const { return m_is_scenario_child; }
    void set_scenario_child(bool t_value) { m_is_scenario_child = t_value; }

    [[nodiscard]] NodeInfo* clone() const override { return new NodeInfo(*this); }

    [[nodiscard]] NodeInfo* create_child() const override {
        auto* result = new NodeInfo();
        result->m_n_active_policies = m_n_active_policies;
        return result;
    }

    static DefaultNodeUpdator<NodeInfo>* create_updator(const Model& t_src_model, Model& t_relaxation) {
        return new DefaultNodeUpdator<NodeInfo>(t_src_model, t_relaxation);
    }
};

/**
 * The branching of Subramanyam, Gounaris and Wiesemann (2020) within a branch-and-bound on the K-adaptability
 * formulation. A node is valid if the variable branching rule accepts it (e.g., its solution is integer) and the
 * separation finds no violated scenario; otherwise, a violated scenario is assigned, in turn, to each candidate policy
 * (Formulation::candidate_policies), which gives one child per policy with the scenario constraints of the policy.
 *
 * Nodes with a fractional solution are branched on by the variable branching rule, except, as in the original
 * implementation, the root node, which is first branched on a violated scenario if the separation finds one; with
 * alternation, the children of a variable branching are first branched on a scenario of the pool that the solution
 * violates by more than 1e-2, if any.
 */
class idol::Robust::KAdaptability::ScenarioBranching : public BranchingRuleFactory<NodeInfo> {
    Formulation& m_formulation;
    Separation& m_separation;
    std::unique_ptr<BranchingRuleFactory<NodeInfo>> m_variable_branching;
    bool m_alternate;
public:
    class Rule;

    ScenarioBranching(Formulation& t_formulation,
                      Separation& t_separation,
                      const BranchingRuleFactory<NodeInfo>& t_variable_branching,
                      bool t_alternate)
        : m_formulation(t_formulation),
          m_separation(t_separation),
          m_variable_branching(t_variable_branching.clone()),
          m_alternate(t_alternate) {}

    ScenarioBranching(const ScenarioBranching& t_src)
        : m_formulation(t_src.m_formulation),
          m_separation(t_src.m_separation),
          m_variable_branching(t_src.m_variable_branching->clone()),
          m_alternate(t_src.m_alternate) {}

    BranchingRule<NodeInfo>* operator()(const Optimizers::BranchAndBound<NodeInfo>& t_parent) const override;

    [[nodiscard]] BranchingRuleFactory<NodeInfo>* clone() const override { return new ScenarioBranching(*this); }
};

class idol::Robust::KAdaptability::ScenarioBranching::Rule : public BranchingRule<NodeInfo> {
    static constexpr double s_pool_tolerance = 1e-2;
    Formulation& m_formulation;
    Separation& m_separation;
    std::unique_ptr<BranchingRule<NodeInfo>> m_variable_branching;
    const bool m_alternate;
    std::map<unsigned int, unsigned int> m_violated_scenario_of_node;
    std::set<unsigned int> m_nodes_not_separated; // the separation was stopped by the time limit

    std::list<NodeInfo*> assign_to_policies(const Node<NodeInfo>& t_node, unsigned int t_scenario) {
        auto& env = m_formulation.model().env();
        const auto& scenario = m_separation.scenario(t_scenario);
        const unsigned int n_active_policies = t_node.info().n_active_policies();
        std::list<NodeInfo*> result;
        for (const unsigned int policy : m_formulation.candidate_policies(n_active_policies)) {
            auto* child = t_node.info().create_child();
            child->set_n_active_policies(std::max(n_active_policies, policy + 1));
            child->set_scenario_child(true);
            for (auto& ctr : m_formulation.scenario_constraints(policy, scenario)) {
                child->add_branching_constraint(Ctr(env, ctr), ctr);
            }
            result.emplace_back(child);
        }
        return result;
    }

    // The node itself, as its only child: no part of the tree is lost while the branch-and-bound stops.
    static std::list<NodeInfo*> keep(const Node<NodeInfo>& t_node) {
        auto* child = t_node.info().create_child();
        child->set_scenario_child(t_node.info().is_scenario_child());
        return { child };
    }
public:
    Rule(const Optimizers::BranchAndBound<NodeInfo>& t_parent,
             Formulation& t_formulation,
             Separation& t_separation,
             BranchingRule<NodeInfo>* t_variable_branching,
             bool t_alternate)
        : BranchingRule<NodeInfo>(t_parent),
          m_formulation(t_formulation),
          m_separation(t_separation),
          m_variable_branching(t_variable_branching),
          m_alternate(t_alternate) {}

    void initialize() override { m_variable_branching->initialize(); }

    bool is_valid(const Node<NodeInfo>& t_node) override {
        if (!m_variable_branching->is_valid(t_node)) {
            return false;
        }
        try {
            const auto index = m_separation.find_violated_scenario(t_node.info().primal_solution(), this->parent().get_remaining_time());
            if (!index) {
                return true;
            }
            m_violated_scenario_of_node[t_node.id()] = *index;
        } catch (const SeparationTimeLimit&) {
            m_nodes_not_separated.insert(t_node.id());
        }
        return false;
    }

    std::list<NodeInfo*> create_child_nodes(const Node<NodeInfo>& t_node) override {

        if (const auto it = m_violated_scenario_of_node.find(t_node.id()) ; it != m_violated_scenario_of_node.end()) {
            const unsigned int scenario = it->second;
            m_violated_scenario_of_node.erase(it);
            return assign_to_policies(t_node, scenario);
        }

        if (m_nodes_not_separated.erase(t_node.id())) {
            return keep(t_node);
        }

        if (t_node.level() == 0) {
            try {
                if (const auto scenario = m_separation.find_violated_scenario(t_node.info().primal_solution(), this->parent().get_remaining_time())) {
                    return assign_to_policies(t_node, *scenario);
                }
            } catch (const SeparationTimeLimit&) {
                return keep(t_node);
            }
        } else if (m_alternate && !t_node.info().is_scenario_child()) {
            if (const auto scenario = m_separation.most_violated_in_pool(t_node.info().primal_solution(), s_pool_tolerance)) {
                return assign_to_policies(t_node, *scenario);
            }
        }

        return m_variable_branching->create_child_nodes(t_node);
    }

    void on_node_solved(const Node<NodeInfo>& t_node) override { m_variable_branching->on_node_solved(t_node); }

    void on_nodes_have_been_created() override { m_variable_branching->on_nodes_have_been_created(); }
};

inline idol::BranchingRule<idol::Robust::KAdaptability::NodeInfo>*
idol::Robust::KAdaptability::ScenarioBranching::operator()(const Optimizers::BranchAndBound<NodeInfo>& t_parent) const {
    return new Rule(t_parent, m_formulation, m_separation, (*m_variable_branching)(t_parent), m_alternate);
}

#endif //IDOL_ROBUST_KADAPTABILITY_SCENARIOBRANCHING_H
