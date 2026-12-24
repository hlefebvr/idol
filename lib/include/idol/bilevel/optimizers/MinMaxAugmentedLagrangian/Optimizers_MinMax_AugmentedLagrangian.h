//
// Created by henri on 14.12.26.
//

#ifndef IDOL_OPTIMIZERS_MINMAX_AUGMENTEDLAGRANGIAN_H
#define IDOL_OPTIMIZERS_MINMAX_AUGMENTEDLAGRANGIAN_H

#include <memory>
#include <optional>
#include <vector>
#include "idol/general/optimizers/Algorithm.h"
#include "idol/bilevel/optimizers/DeferredCertification.h"
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/general/utils/Point.h"
#include "idol/mixed-integer/modeling/expressions/LinExpr.h"

namespace idol::Bilevel {
    class Description;
}

namespace idol::Optimizers::Bilevel::MinMax {
    class AugmentedLagrangian;
}

class idol::Optimizers::Bilevel::MinMax::AugmentedLagrangian
        : public Algorithm,
          public idol::Bilevel::DeferredCertificationInterface {
public:
    struct Problem;
    struct InnerResult;
    class CertificationContext;
private:
    const idol::Bilevel::Description& m_description;
    std::unique_ptr<OptimizerFactory> m_master_optimizer;
    std::unique_ptr<OptimizerFactory> m_sub_problem_optimizer;
    std::unique_ptr<OptimizerFactory> m_verification_optimizer;
    const std::optional<double> m_initial_penalty;
    const std::optional<double> m_exact_penalty;
    const bool m_follower_feasibility_check;
    const bool m_penalty_verification;
    const bool m_configuration_reuse;
    const bool m_direct_continuous_recourse;

    // Whether the configurations of the last solve cover every leader decision (saved with a certification context).
    bool m_coverage_guaranteed = false;
    // Uncertified estimate of the optimal value, available when the penalty was not verified.
    std::optional<double> m_estimated_bound;
    unsigned int m_n_verifications = 0;

    std::optional<PrimalPoint> m_solution;
    double m_last_penalty = 0.;
    bool m_uses_exact_penalty = false;
    unsigned int m_n_penalty_increases = 0;

    // Leader decisions excluded by the follower feasibility check (reset at every solve).
    std::vector<std::pair<LinExpr<Var>, double>> m_no_good_cuts;

    // Warm start kept across solves (the configurations only with configuration reuse) and cleared when variables are
    // edited: the discrete follower configurations enumerated by the optimality and feasibility problems, and the
    // last penalty. The penalty is only a starting
    // value; it is never treated as exact for a new solve.
    std::vector<PrimalPoint> m_configurations;
    std::vector<PrimalPoint> m_covering_scenarios;
    std::optional<double> m_penalty_warm_start;
    bool m_coverage_established = false;

    void clear_configurations();
    void stop(SolutionReason t_reason);
    bool update_bound(double t_bound);

    void check_follower_feasibility(const Problem& t_problem);
    void solve_optimality_problem(const Problem& t_problem);
    [[nodiscard]] double compute_initial_penalty(const Problem& t_problem);
    bool prove_empty_leader_set(const Problem& t_problem);
    void add_no_good_cut(const Problem& t_problem, const PrimalPoint& t_leader);
    SolutionReason set_exact_solution(const Problem& t_problem, const PrimalPoint& t_leader);
    void stop_with_inner_result(const Problem& t_problem, const InnerResult& t_result, bool t_slack_mode);
public:
    AugmentedLagrangian(const Model& t_parent,
                        const idol::Bilevel::Description& t_description,
                        const OptimizerFactory& t_master_optimizer,
                        const OptimizerFactory& t_sub_problem_optimizer,
                        const OptimizerFactory* t_verification_optimizer,
                        std::optional<double> t_initial_penalty,
                        std::optional<double> t_exact_penalty,
                        bool t_follower_feasibility_check,
                        bool t_penalty_verification = true,
                        bool t_configuration_reuse = false,
                        bool t_direct_continuous_recourse = false);

    ~AugmentedLagrangian() override;

    [[nodiscard]] std::string name() const override { return "min-max-augmented-lagrangian"; }

    /** The penalty used in the last fixed-penalty reformulation. */
    [[nodiscard]] double get_last_penalty() const { return m_last_penalty; }

    [[nodiscard]] unsigned int get_n_no_good_cuts() const { return m_no_good_cuts.size(); }

    /** True if the last solve used an exact penalty, given by the user or deduced from slack variables. */
    [[nodiscard]] bool uses_exact_penalty() const { return m_uses_exact_penalty; }

    /** The number of penalty increases during the last solve. */
    [[nodiscard]] unsigned int get_n_penalty_increases() const { return m_n_penalty_increases; }

    /** The number of solves of the penalty verification problem T during the last solve. */
    [[nodiscard]] unsigned int get_n_verifications() const { return m_n_verifications; }

    [[nodiscard]] bool has_estimated_bound() const override { return m_estimated_bound.has_value(); }
    [[nodiscard]] double get_estimated_bound() const override;
    [[nodiscard]] std::unique_ptr<idol::Bilevel::DeferredCertificationContext> save_certification_context() const override;
    void update_from_certification(const idol::Bilevel::DeferredCertificationContext& t_context) override;

    /** The number of discrete follower configurations kept for warm starting the next solve. */
    [[nodiscard]] unsigned int get_n_follower_configurations() const { return m_configurations.size(); }

    [[nodiscard]] double get_var_primal(const Var& t_var) const override;
    [[nodiscard]] double get_var_reduced_cost(const Var& t_var) const override;
    [[nodiscard]] double get_var_ray(const Var& t_var) const override;
    [[nodiscard]] double get_ctr_dual(const Ctr& t_ctr) const override;
    [[nodiscard]] double get_ctr_farkas(const Ctr& t_ctr) const override;
    [[nodiscard]] unsigned int get_n_solutions() const override;
    [[nodiscard]] unsigned int get_solution_index() const override;
protected:
    void add(const Var& t_var) override { clear_configurations(); }
    void add(const Ctr& t_ctr) override {}
    void add(const QCtr& t_ctr) override {}
    void remove(const Var& t_var) override { clear_configurations(); }
    void remove(const Ctr& t_ctr) override {}
    void remove(const QCtr& t_ctr) override {}
    void update() override {}
    void write(const std::string& t_name) override;
    void hook_before_optimize() override;
    void hook_optimize() override;
    void set_solution_index(unsigned int t_index) override;
    void update_obj() override {}
    void update_rhs() override {}
    void update_obj_constant() override {}
    void update_mat_coeff(const Ctr& t_ctr, const Var& t_var) override {}
    void update_ctr_type(const Ctr& t_ctr) override {}
    void update_ctr_rhs(const Ctr& t_ctr) override {}
    void update_var_type(const Var& t_var) override { clear_configurations(); }
    void update_var_lb(const Var& t_var) override { clear_configurations(); }
    void update_var_ub(const Var& t_var) override { clear_configurations(); }
    void update_var_obj(const Var& t_var) override {}
};

#endif //IDOL_OPTIMIZERS_MINMAX_AUGMENTEDLAGRANGIAN_H
