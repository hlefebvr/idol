//
// Created by Henri on 04/06/2026.
//

#ifndef IDOL_OPTIMIZERS_MAXMINRELAXATION_H
#define IDOL_OPTIMIZERS_MAXMINRELAXATION_H

#include <list>
#include <memory>
#include <optional>
#include <vector>
#include "idol/bilevel/modeling/Description.h"
#include "idol/general/optimizers/Algorithm.h"
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/RobustOptimizerInterface.h"
#include "idol/general/utils/SharedInformation.h"

namespace idol::Optimizers::Robust {
    class MaxMinRelaxation;
}

/**
 * The max-min relaxation of a two-stage robust problem (see Robust::MaxMinRelaxation), as the relaxation of a
 * branch-and-bound over the first-stage decisions. The branch-and-bound changes the bounds of the first-stage
 * variables; every other edit is rejected.
 *
 * After a solve: Infeasible if the max-min value is +infinity (some scenario has no deterministic point in the node);
 * otherwise get_best_bound is a lower bound on the max-min value, valid for the robust value of the node, and
 * get_best_obj an upper bound on the max-min value. The first-stage variables take the combination of the first-stage
 * decisions of the active cuts weighted by their duals, if the node optimizer provides them, or their average; when a
 * node is certified (see MaxMinBranching.h), the cuts considered share one first-stage decision x̂, and this point is x̂.
 * The recourse variables have no value: they depend on the uncertainty.
 *
 * Information shared with the relaxations of the other threads (see SharesInformation) is passed on to the node optimizer.
 */
class idol::Optimizers::Robust::MaxMinRelaxation : public Algorithm, public SharesInformation {
    const idol::Robust::Description& m_description;
    SharedInformation* m_shared_information = nullptr;
    const idol::Bilevel::Description& m_bilevel_description;
    std::unique_ptr<OptimizerFactory> m_node_optimizer_factory;
    const std::list<PrimalPoint> m_initial_scenarios;

    struct Formulation {
        Model model;
        idol::Robust::Description description;
        Formulation(Model&& t_model, idol::Robust::Description&& t_description);
    };
    std::unique_ptr<Formulation> m_formulation;
    bool m_node_optimizer_has_solved = false;
    std::optional<bool> m_node_optimizer_is_cut_generation;

    std::list<Var> m_first_stage_variables;
    // The bounds of the first-stage variables at the root node, i.e., in the model when the relaxation is created
    std::vector<std::pair<double, double>> m_root_bounds;
    std::vector<CutGenerationInterface::ActiveCut> m_first_stage_cuts;
    PrimalPoint m_branching_point;

    void build_formulation(bool t_with_root_bounds);
    [[nodiscard]] bool has_root_bounds() const;
    void save_first_stage_cuts();
    [[nodiscard]] bool do_cuts_agree() const;
    void throw_unsupported_edit() const;
public:
    MaxMinRelaxation(const Model& t_model,
                     const idol::Robust::Description& t_description,
                     const idol::Bilevel::Description& t_bilevel_description,
                     const OptimizerFactory& t_node_optimizer,
                     const std::list<PrimalPoint>& t_initial_scenarios);

    void validate_edit(ModelEdit t_edit, const Var* = nullptr, const Ctr* = nullptr) const override {
        if (t_edit != ModelEdit::VarLb && t_edit != ModelEdit::VarUb) {
            throw Exception("The max-min relaxation only supports changes of the bounds of the first-stage variables.");
        }
    }

    [[nodiscard]] std::string name() const override { return "max-min relaxation"; }

    [[nodiscard]] const idol::Robust::Description& description() const { return m_description; }
    [[nodiscard]] const idol::Bilevel::Description& bilevel_description() const { return m_bilevel_description; }
    [[nodiscard]] const std::list<Var>& first_stage_variables() const { return m_first_stage_variables; }

    void share_information(SharedInformation& t_information) override { m_shared_information = &t_information; }

    /** See CutGenerationInterface::compute_iis_of_cuts: indices in first_stage_cuts. */
    [[nodiscard]] std::optional<std::vector<unsigned int>> compute_iis_of_cuts(double t_time_limit) const;

    /** The scenario of the uncertainty set chosen by the node optimizer (a worst case of the relaxation). */
    [[nodiscard]] PrimalPoint worst_case_scenario() const;

    /** The active cuts of the node optimizer, with the first-stage decisions of their scenarios. */
    [[nodiscard]] const std::vector<CutGenerationInterface::ActiveCut>& first_stage_cuts() const { return m_first_stage_cuts; }

    [[nodiscard]] double get_var_primal(const Var& t_var) const override;
    [[nodiscard]] double get_var_reduced_cost(const Var& t_var) const override;
    [[nodiscard]] double get_var_ray(const Var& t_var) const override;
    [[nodiscard]] double get_ctr_dual(const Ctr& t_ctr) const override;
    [[nodiscard]] double get_ctr_farkas(const Ctr& t_ctr) const override;
    [[nodiscard]] unsigned int get_n_solutions() const override;
    [[nodiscard]] unsigned int get_solution_index() const override;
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
    void write(const std::string& t_name) override;
    void hook_optimize() override;
    void set_solution_index(unsigned int t_index) override;
    void update_obj() override { throw_unsupported_edit(); }
    void update_rhs() override { throw_unsupported_edit(); }
    void update_obj_constant() override { throw_unsupported_edit(); }
    void update_mat_coeff(const Ctr& t_ctr, const Var& t_var) override { throw_unsupported_edit(); }
    void update_ctr_type(const Ctr& t_ctr) override { throw_unsupported_edit(); }
    void update_ctr_rhs(const Ctr& t_ctr) override { throw_unsupported_edit(); }
    void update_var_type(const Var& t_var) override { throw_unsupported_edit(); }
    void update_var_lb(const Var& t_var) override {}
    void update_var_ub(const Var& t_var) override {}
    void update_var_obj(const Var& t_var) override { throw_unsupported_edit(); }
};

#endif //IDOL_OPTIMIZERS_MAXMINRELAXATION_H
