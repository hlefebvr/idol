//
// Created by Henri on 17/04/2026.
//

#ifndef IDOL_OPTIMIZERS_CRITICALVALUECOLUMNANDCONSTRAINTGENERATION_H
#define IDOL_OPTIMIZERS_CRITICALVALUECOLUMNANDCONSTRAINTGENERATION_H

#include <tuple>
#include "Formulation.h"
#include "idol/general/optimizers/Algorithm.h"
#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/robust/modeling/Description.h"
#include "idol/robust/optimizers/RobustOptimizerInterface.h"

namespace idol::Optimizers::Robust {
    class CriticalValueColumnAndConstraintGeneration;
}

class idol::Optimizers::Robust::CriticalValueColumnAndConstraintGeneration : public Algorithm, public CutGenerationInterface {
    const idol::Robust::Description& m_description;
    std::unique_ptr<OptimizerFactory> m_master_optimizer_factory;
    std::unique_ptr<OptimizerFactory> m_deterministic_optimizer_factory;
    const bool m_use_indicator;

    std::unique_ptr<CVCCG::Formulation> m_formulation;
    // Bounds given before the first optimization, applied once the models are built
    std::vector<std::tuple<Var, double, double>> m_pending_uncertainty_var_bounds;
    std::optional<PrimalPoint> m_last_master_primal;
    std::list<Var> m_branching_candidates;
    unsigned int m_n_iterations = 0;
    bool m_is_diving = false;
public:
    void validate_edit(ModelEdit t_edit, const Var* = nullptr, const Ctr* = nullptr) const override {
        Optimizer::validate_edit(t_edit);
        if (t_edit == ModelEdit::AddQCtr || t_edit == ModelEdit::RemoveQCtr) {
            throw Exception("CVCCG does not support quadratic constraints.");
        }
    }

    CriticalValueColumnAndConstraintGeneration(const Model& t_model,
                                               const idol::Robust::Description& t_description,
                                               const OptimizerFactory& t_master_optimizer,
                                               const OptimizerFactory& t_deterministic_optimizer,
                                               bool t_use_indicator
    );

    [[nodiscard]] std::string name() const override { return "CVCCG"; }
    [[nodiscard]] double get_var_primal(const Var& t_var) const override;
    [[nodiscard]] double get_var_reduced_cost(const Var& t_var) const override;
    [[nodiscard]] double get_var_ray(const Var& t_var) const override;
    [[nodiscard]] double get_ctr_dual(const Ctr& t_ctr) const override;
    [[nodiscard]] double get_ctr_farkas(const Ctr& t_ctr) const override;
    [[nodiscard]] unsigned get_n_solutions() const override;
    [[nodiscard]] unsigned get_solution_index() const override;

    [[nodiscard]] const idol::Robust::Description& description() const { return m_description; }
    [[nodiscard]] const OptimizerFactory& get_master_optimizer_factory() const { return *m_master_optimizer_factory; }
    [[nodiscard]] const OptimizerFactory& get_deterministic_optimizer_factory() const { return *m_deterministic_optimizer_factory; }
    [[nodiscard]] bool use_indicator() const { return m_use_indicator; }

    [[nodiscard]] const CVCCG::Formulation& get_formulation() const { return *m_formulation; }

    void declare_branching_on_unc_vars(std::list<Var> t_branching_candidates) { m_branching_candidates = std::move(t_branching_candidates); }
    [[nodiscard]] auto branching_candidates() const { return ConstIteratorForward(m_branching_candidates); }

    [[nodiscard]] std::vector<ActiveCut> active_cuts() const override;

    void set_uncertainty_var_bounds(const Var& t_var, double t_lb, double t_ub) override;
    void set_unc_var_lb(const Var& t_var, double t_lb);
    void set_unc_var_ub(const Var& t_var, double t_ub);
protected:
    void add(const Var& t_var) override { m_formulation.reset(); }
    void add(const Ctr& t_ctr) override { m_formulation.reset(); }
    void add(const QCtr& t_ctr) override { m_formulation.reset(); }
    void add(const SOSCtr& t_ctr) override { m_formulation.reset(); }
    void remove(const Var& t_var) override { m_formulation.reset(); }
    void remove(const Ctr& t_ctr) override { m_formulation.reset(); }
    void remove(const QCtr& t_ctr) override { m_formulation.reset(); }
    void remove(const SOSCtr& t_ctr) override { m_formulation.reset(); }
    void update() override { }
    void write(const std::string& t_name) override;
    void hook_before_optimize() override;
    void hook_optimize() override;
    void set_solution_index(unsigned t_index) override;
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

    void solve_master_problem();
    void analyze_master_problem();
    void check_termination_criterion();
    void solve_sub_problems();
    void log_banner();
    void log_iteration_separator();
    void log_iteration();

};

#endif //IDOL_OPTIMIZERS_CRITICALVALUECOLUMNANDCONSTRAINTGENERATION_H
