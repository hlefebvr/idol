//
// Created by henri on 22.12.26.
//

#ifndef IDOL_ROBUST_MAXMIN_LAGRANGIANCUTGENERATION_H
#define IDOL_ROBUST_MAXMIN_LAGRANGIANCUTGENERATION_H

#include <memory>
#include <optional>
#include <vector>
#include <tuple>
#include "idol/general/optimizers/Algorithm.h"
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/RobustOptimizerInterface.h"
#include "idol/general/utils/SharedInformation.h"

namespace idol::Robust::MaxMin {
    class LagrangianCutGeneration;
}

namespace idol::Optimizers::Robust::MaxMin {
    class LagrangianCutGeneration;
}

/**
 * Solves single-stage robust problems with decisions d and a deterministic set Xi(d),
 *
 *     min_{d in D} c(d) + max_{xi in Xi(d)} sum_k d_k L_k(xi),
 *
 * by the cut generation of Lefebvre, Malaguti and Monaci (2024), Algorithm 1, after their reformulation with objective
 * uncertainty only (Section 3.1). As the node optimizer of Robust::MaxMinRelaxation, d is the uncertainty xi of the
 * two-stage problem and Xi(d) its first- and second-stage decisions (x, y) in the node, so that minus the value is the
 * max-min relaxation max_{xi} min_{x, y} f.
 *
 * Reformulation (Section 2.2 and 3.1 of the paper). The constraints of Xi(d) that contain d are of two kinds.
 *
 * Interdiction constraints (14) of the paper,
 *
 *     y - z <= u (1 - d_i),    u = ub(y), lb(y) = 0, d_i binary, z >= 0 absent or with lb(z) = 0,
 *
 * written in any scaling, with <= or >=; e.g., y_ij <= 1 - xi_i (facility disruption, no z) or y_jk - z_jk <= 1 - u_j
 * (the linearization z = u y of a weight deviation). Each is dropped and penalized by mu_y d_i (y - z) in the
 * second-stage cost, with the exact multiplier mu_y = max(0, -c_y) of Lemma 1 (c_y the cost of y), generalized: the
 * penalty is exact if y and z are down-monotone (nonnegative coefficients in the <= rows of Xi, nonpositive in its >=
 * rows, absent from its equations, deterministic costs; the interdiction constraints and the rows z <= y aside), z has
 * a nonnegative cost and appears in one interdiction constraint, and z is integer when y is (or can be made so, u
 * being integral). The rows z <= y are then added when missing (Remark 1). Under these conditions, for every d, the
 * penalized value equals the true value (Lemma 1: from any point of P, ŷ_j = min_{i: d_i = 1} z_ij and
 * ẑ_ij = d_i ŷ_j gives a point of Xi(d) of no larger cost).
 *
 * Any other constraint (e.g., sum_j y_j >= 1 + sum_i d_i, or an interdiction constraint whose penalty cannot be proved
 * exact) is kept in P with each decision d replaced by a binary copy c (the variable fixed to 1 of Section 2.2, for
 * right-hand side uncertainty, linearized with d). The copy must equal d; only the direction that matters is required
 * (c >= d if c tightens a row when it increases, c <= d if it relaxes it, both in equations), and the violation, 0 or
 * 1, is penalized by a big-M from interval arithmetic over the bounds of the variables, M = 2 (h - l) + 1, where
 * [l, h] contains c(d) + sum_k d_k L'_k(xi) for all d in D and xi in P. Then, for every d, the penalized value equals
 * the true value if Xi(d) is not empty, and is below the least value r_lo of a point with c = d otherwise. This is
 * exact for any problem, without the multiplier search of Subramanyam (2022) to which the paper refers when Lemma 1
 * does not apply, at the price of weaker cuts. The range of each L'_k on P is computed on the LP relaxation of P;
 * the copies are rejected if it is unbounded (e.g., a variable without upper bound bounded only at an optimum), as
 * is a continuous decision in such a constraint.
 *
 * Algorithm. Since P does not depend on d, every point xi^k of P gives a cut eta >= sum_k d_k L'_k(xi^k), linear in d
 * and valid for every d (L' includes the penalty). The master min_{d in D} c(d) + eta is one MILP, solved by an
 * optimizer with universal callbacks (OptimizerFactoryWithUniversalCallbacks: Cplex, Gurobi, SCIP, GLPK) without
 * presolve. At each integer candidate (d̂, etâ), the separation max_{xi in P} sum_k d̂_k L'_k(xi) is solved with a zero
 * relative gap and an absolute gap eps/2, where eps = 10 * tol_feasibility * max(1, |etâ|); the best point gives a lazy
 * cut if it is violated by more than eps/2, and otherwise its bound U certifies the candidate: c(d̂) + U is a valid upper
 * bound (get_best_obj is the best such value, never the solver's incumbent value). get_best_bound is the bound of the
 * master, which is a relaxation. The cuts are kept as rows of the master between optimizations; those whose point is
 * outside the bounds of the uncertainty set (the node) stop being rows, and are rows again when it contains them.
 *
 * Outcomes. Unbounded (Proved) if P is empty, or (with copies) if a candidate d̂ has a penalized value below r_lo: then
 * Xi(d̂) is empty (the node is infeasible). With copies, the bound of the master is only valid if it exceeds
 * c_hi + r_hi - M, the largest value of a decision with an empty Xi(d); otherwise it is replaced by -infinity and the
 * node optimizer is not Optimal. Infeasible if D is empty. Feasible with reason ObjLimit when a certified value reaches the best objective stop (the master is
 * terminated from the callback); Optimal when the master is solved within its tolerances; otherwise Feasible or
 * Unknown, with the reason of the failure, the bounds being valid in every case.
 */
class idol::Robust::MaxMin::LagrangianCutGeneration : public OptimizerFactoryWithDefaultParameters<LagrangianCutGeneration>, public Robust::OptimizerInterface {
    const Description* m_description = nullptr;
    std::unique_ptr<OptimizerFactory> m_master_optimizer_factory;
    std::unique_ptr<OptimizerFactory> m_separation_optimizer_factory;
    bool m_first_violated_separation = false;
    bool m_adaptive_copy_penalty = false;
protected:
    [[nodiscard]] Optimizer* create(const Model& t_model) const override;
public:
    LagrangianCutGeneration() = default;

    explicit LagrangianCutGeneration(const Description& t_description);

    LagrangianCutGeneration(const LagrangianCutGeneration& t_src);

    void set_robust_description(const Description& t_description) override;

    [[nodiscard]] OptimizerFactory* clone() const override;

    /** The optimizer of the master MILP; it must implement OptimizerFactoryWithUniversalCallbacks. */
    LagrangianCutGeneration& with_master_optimizer(const OptimizerFactory& t_optimizer);

    /** The optimizer of the separation problems (MILPs over the deterministic set). */
    LagrangianCutGeneration& with_separation_optimizer(const OptimizerFactory& t_optimizer);

    /**
     * Stops each separation at its first point whose cut is violated by the candidate, instead of solving it to
     * optimality; a candidate is still certified by a separation solved to optimality.
     */
    LagrangianCutGeneration& with_first_violated_separation(bool t_value);

    /**
     * With copies, solves the nodes with a penalty smaller than the exact big-M, doubled whenever a certified point
     * violates its copies: the values found remain valid (the penalized value is never below the true one), and the
     * exact penalty is used when the bound is required (require_exact).
     */
    LagrangianCutGeneration& with_adaptive_copy_penalty(bool t_value);
};

/**
 * With shared information (see SharesInformation), the points generated by the separation are published, and those
 * published by the optimizers with the same separation variables become cuts, valid in the nodes that contain them.
 */
class idol::Optimizers::Robust::MaxMin::LagrangianCutGeneration : public Algorithm, public CutGenerationInterface, public SharesInformation {
public:
    class SeparationCallback;
private:
    const idol::Robust::Description& m_description;
    std::unique_ptr<OptimizerFactory> m_master_optimizer_factory; // without the separation callback (IIS)
    std::unique_ptr<OptimizerFactory> m_separation_optimizer_factory;
    const bool m_first_violated_separation;
    const bool m_adaptive_copy_penalty;
    double m_node_penalty = 1.; // the penalty of the copies when the exact one is not required (adaptive)
    double m_penalty = 0.; // the penalty of the copies in the current master and separations
    bool m_is_exact_required = false;

    // A penalized interdiction constraint y - z <= u (1 - d): mu d (y - z) in the second-stage cost.
    struct Interdiction {
        Var decision;
        Var y;
        std::optional<Var> z;
        double penalty;
    };
    std::vector<Interdiction> m_interdictions;

    // A binary copy c of a decision d in the other constraints: c >= d, c <= d, or both, penalized by M.
    struct Copy {
        Var decision;
        Var var;
        bool at_least_decision;
        bool at_most_decision;
    };
    std::vector<Copy> m_copies;
    double m_big_M = 0.;
    double m_value_lower_bound = -Inf; // r_lo: the least value of sum_k d_k L'_k on P, for d in D
    double m_trivial_bound = -Inf; // c_hi + r_hi - M: no decision with an empty Xi(d) has a larger value

    // The penalized costs L'_k (L_k minus the penalties of the interdiction constraints of d_k).
    std::vector<std::pair<Var, AffExpr<Var>>> m_penalized_costs;

    struct Cut {
        PrimalPoint point;
        std::optional<Ctr> row;
        bool is_received = false; // published by another optimizer
    };
    std::vector<Cut> m_cuts;

    // Bounds given before the first optimization, applied once the models are built
    std::vector<std::tuple<Var, double, double>> m_pending_uncertainty_var_bounds;

    SharedInformation* m_shared_information = nullptr;
    std::optional<SharedChannel<PrimalPoint>::Endpoint> m_shared_points;
    unsigned int m_n_published_cuts = 0;
    std::vector<PrimalPoint> m_new_points; // generated in the current master solve

    std::unique_ptr<Model> m_separation;
    std::unique_ptr<Model> m_master;
    std::optional<Var> m_eta;
    std::vector<Var> m_decisions;
    std::vector<Var> m_restricted_variables;

    // State of the current optimization, written by the separation callback.
    bool m_is_initializing = false;
    bool m_separation_is_infeasible = false;
    std::optional<SolutionReason> m_failure;
    double m_best_certified = Inf;
    PrimalPoint m_solution;
    unsigned int m_n_repeated_cuts = 0;
    unsigned int m_n_certified_candidates = 0; // candidates of the master whose cut is not violated
    bool m_is_master_stale = false; // stopped at a candidate neither cut off nor certified

    void build_reformulation();
    void bound_at_optimality(Model& t_relaxation, const Model& t_decisions) const;
    void build_master();
    [[nodiscard]] AffExpr<Var> separation_objective(const PrimalPoint& t_decisions) const;
    [[nodiscard]] AffExpr<Var> cut_expression(const PrimalPoint& t_point) const;
    [[nodiscard]] bool satisfies_bounds(const PrimalPoint& t_point) const;
    [[nodiscard]] bool is_known(const PrimalPoint& t_point) const;
    void synchronize_cuts();
    void receive_shared_points();
    void publish_new_points();
    void add_row(Cut& t_cut);
    bool initialize();
    void report(SolutionStatus t_status, SolutionReason t_reason, double t_best_obj, double t_best_bound);
    void throw_unsupported_edit() const;

    /** Separates a candidate of the master (called by the callback); returns the cut to add, if any. */
    std::optional<TempCtr> separate(const PrimalPoint& t_candidate);
public:
    LagrangianCutGeneration(const Model& t_model,
                            const idol::Robust::Description& t_description,
                            const OptimizerFactory& t_master_optimizer,
                            const OptimizerFactory& t_separation_optimizer,
                            bool t_first_violated_separation = false,
                            bool t_adaptive_copy_penalty = false);

    [[nodiscard]] std::string name() const override { return "Lagrangian cut generation max-min"; }

    [[nodiscard]] bool is_exact() const override { return m_copies.empty() || m_penalty >= m_big_M; }

    void require_exact(bool t_value) override { m_is_exact_required = t_value; }

    [[nodiscard]] std::vector<ActiveCut> active_cuts() const override;

    [[nodiscard]] std::optional<std::vector<unsigned int>> compute_iis_of_cuts(double t_time_limit) const override;

    void set_uncertainty_var_bounds(const Var& t_var, double t_lb, double t_ub) override;

    void share_information(SharedInformation& t_information) override;

    /** The number of cuts generated so far (in all optimizations). */
    [[nodiscard]] unsigned int get_n_cuts() const { return m_cuts.size(); }

    [[nodiscard]] double get_var_primal(const Var& t_var) const override;
    [[nodiscard]] double get_var_reduced_cost(const Var& t_var) const override { throw Exception("Not available."); }
    [[nodiscard]] double get_var_ray(const Var& t_var) const override { throw Exception("Not available."); }
    [[nodiscard]] double get_ctr_dual(const Ctr& t_ctr) const override { throw Exception("Not available."); }
    [[nodiscard]] double get_ctr_farkas(const Ctr& t_ctr) const override { throw Exception("Not available."); }
    [[nodiscard]] unsigned int get_n_solutions() const override;
    [[nodiscard]] unsigned int get_solution_index() const override { return 0; }
protected:
    void add(const Var& t_var) override { throw_unsupported_edit(); }
    void add(const Ctr& t_ctr) override { throw_unsupported_edit(); }
    void add(const QCtr& t_ctr) override { throw_unsupported_edit(); }
    void add(const SOSCtr& t_ctr) override { throw_unsupported_edit(); }
    void remove(const Var& t_var) override { throw_unsupported_edit(); }
    void remove(const Ctr& t_ctr) override { throw_unsupported_edit(); }
    void remove(const QCtr& t_ctr) override { throw_unsupported_edit(); }
    void remove(const SOSCtr& t_ctr) override { throw_unsupported_edit(); }
    void update() override {}
    void write(const std::string& t_name) override { throw Exception("Not available."); }
    void hook_optimize() override;
    void set_solution_index(unsigned int t_index) override {}
    void update_obj() override { throw_unsupported_edit(); }
    void update_rhs() override { throw_unsupported_edit(); }
    void update_obj_constant() override { throw_unsupported_edit(); }
    void update_mat_coeff(const Ctr& t_ctr, const Var& t_var) override { throw_unsupported_edit(); }
    void update_ctr_type(const Ctr& t_ctr) override { throw_unsupported_edit(); }
    void update_ctr_rhs(const Ctr& t_ctr) override { throw_unsupported_edit(); }
    void update_var_type(const Var& t_var) override { throw_unsupported_edit(); }
    void update_var_lb(const Var& t_var) override { throw_unsupported_edit(); }
    void update_var_ub(const Var& t_var) override { throw_unsupported_edit(); }
    void update_var_obj(const Var& t_var) override { throw_unsupported_edit(); }
};

#endif //IDOL_ROBUST_MAXMIN_LAGRANGIANCUTGENERATION_H
