//
// Created by henri on 22.12.26.
//

#ifndef IDOL_OPTIMIZERS_ROBUST_KADAPTABILITYBRANCHANDBOUND_H
#define IDOL_OPTIMIZERS_ROBUST_KADAPTABILITYBRANCHANDBOUND_H

#include <list>
#include <memory>
#include "idol/general/optimizers/Algorithm.h"
#include "idol/general/optimizers/OptimizerFactory.h"
#include "Formulation.h"
#include "Separation.h"
#include "ScenarioBranching.h"

namespace idol::Optimizers::Robust {
    class KAdaptabilityBranchAndBound;
}

class idol::Optimizers::Robust::KAdaptabilityBranchAndBound : public Algorithm {
    const ::idol::Robust::Description& m_robust_description;
    const ::idol::Bilevel::Description& m_bilevel_description;
    const unsigned int m_n_policies;
    std::unique_ptr<OptimizerFactory> m_optimizer;
    std::unique_ptr<OptimizerFactory> m_separation_optimizer;
    std::unique_ptr<BranchingRuleFactory<::idol::Robust::KAdaptability::NodeInfo>> m_branching_rule;
    const bool m_alternate;
    const bool m_static_warm_start;
    const std::list<PrimalPoint> m_initial_scenarios;

    std::unique_ptr<::idol::Robust::KAdaptability::Formulation> m_formulation;
    std::unique_ptr<::idol::Robust::KAdaptability::Separation> m_separation;

    void build_formulation(unsigned int t_n_policies, std::list<PrimalPoint> t_initial_scenarios);
    bool solve_with_static_warm_start();
    void solve(const std::optional<PrimalPoint>& t_initial_solution);
    void solve_with_idol_branch_and_bound(const std::optional<PrimalPoint>& t_initial_solution);
    void solve_with_cplex(const std::optional<PrimalPoint>& t_initial_solution);
    void save_results();
public:
    KAdaptabilityBranchAndBound(const Model& t_parent,
                                const ::idol::Robust::Description& t_robust_description,
                                const ::idol::Bilevel::Description& t_bilevel_description,
                                unsigned int t_n_policies,
                                const OptimizerFactory& t_optimizer,
                                const OptimizerFactory& t_separation_optimizer,
                                const BranchingRuleFactory<::idol::Robust::KAdaptability::NodeInfo>& t_branching_rule,
                                bool t_alternate,
                                bool t_static_warm_start,
                                std::list<PrimalPoint> t_initial_scenarios);

    [[nodiscard]] std::string name() const override { return "K-adaptability branch-and-bound"; }

    /** The formulation, whose solution gives the K policies (Formulation::policy_variable). */
    [[nodiscard]] const ::idol::Robust::KAdaptability::Formulation& formulation() const;

    [[nodiscard]] double get_var_primal(const Var& t_var) const override;
    [[nodiscard]] double get_var_reduced_cost(const Var& t_var) const override;
    [[nodiscard]] double get_var_ray(const Var& t_var) const override;
    [[nodiscard]] double get_ctr_dual(const Ctr& t_ctr) const override;
    [[nodiscard]] double get_ctr_farkas(const Ctr& t_ctr) const override;
    [[nodiscard]] unsigned int get_n_solutions() const override;
    [[nodiscard]] unsigned int get_solution_index() const override { return 0; }
protected:
    void add(const Var& t_var) override { m_formulation.reset(); }
    void add(const Ctr& t_ctr) override { m_formulation.reset(); }
    void add(const QCtr& t_ctr) override { m_formulation.reset(); }
    void add(const SOSCtr& t_ctr) override { m_formulation.reset(); }
    void remove(const Var& t_var) override { m_formulation.reset(); }
    void remove(const Ctr& t_ctr) override { m_formulation.reset(); }
    void remove(const QCtr& t_ctr) override { m_formulation.reset(); }
    void remove(const SOSCtr& t_ctr) override { m_formulation.reset(); }
    void update() override {}
    void write(const std::string& t_name) override;
    void hook_optimize() override;
    void set_solution_index(unsigned int t_index) override;
    void update_obj() override { m_formulation.reset(); }
    void update_rhs() override { m_formulation.reset(); }
    void update_obj_constant() override { m_formulation.reset(); }
    void update_mat_coeff(const Ctr& t_ctr, const Var& t_var) override { m_formulation.reset(); }
    void update_ctr_type(const Ctr& t_ctr) override { m_formulation.reset(); }
    void update_ctr_rhs(const Ctr& t_ctr) override { m_formulation.reset(); }
    void update_var_type(const Var& t_var) override { m_formulation.reset(); }
    void update_var_lb(const Var& t_var) override { m_formulation.reset(); }
    void update_var_ub(const Var& t_var) override { m_formulation.reset(); }
    void update_var_obj(const Var& t_var) override { m_formulation.reset(); }
};

#endif //IDOL_OPTIMIZERS_ROBUST_KADAPTABILITYBRANCHANDBOUND_H
