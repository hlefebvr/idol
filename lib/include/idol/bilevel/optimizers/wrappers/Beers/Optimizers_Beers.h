//
// Created by henri on 16.12.26.
//

#ifndef IDOL_OPTIMIZERS_BILEVEL_BEERS_H
#define IDOL_OPTIMIZERS_BILEVEL_BEERS_H

#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "idol/general/optimizers/Optimizer.h"
#include "idol/bilevel/modeling/Description.h"

namespace idol::Optimizers::Bilevel {
    class Beers;
}

/**
 * The Beers optimizer. The problem is passed to Beers at each solve, through its C interface; an edit of the model
 * discards the results of the last solve.
 */
class idol::Optimizers::Bilevel::Beers : public Optimizer {
public:
    class DynamicLib;
private:
    static std::unique_ptr<DynamicLib> m_dynamic_lib;

    const idol::Bilevel::Description& m_description;
    const std::vector<std::pair<std::string, std::string>> m_external_params;

    // The results of the last solve; reset by every edit of the model.
    bool m_has_results = false;
    int m_beers_status = 0;
    double m_best_obj = Inf;
    double m_best_bound = -Inf;
    std::vector<double> m_solution;

    void reset_results();
    void throw_if_no_results() const;
    void check_problem_class() const;
public:
    Beers(const idol::Model& t_parent,
          const idol::Bilevel::Description& t_description,
          std::vector<std::pair<std::string, std::string>> t_external_params);

    void validate_edit(ModelEdit t_edit, const Var* = nullptr, const Ctr* = nullptr) const override;

    [[nodiscard]] std::string name() const override { return "beers"; }

    [[nodiscard]] SolutionStatus get_status() const override;
    [[nodiscard]] SolutionReason get_reason() const override;
    [[nodiscard]] double get_best_obj() const override;
    [[nodiscard]] double get_best_bound() const override;
    [[nodiscard]] double get_var_primal(const Var &t_var) const override;
    [[nodiscard]] double get_var_reduced_cost(const Var &t_var) const override;
    [[nodiscard]] double get_var_ray(const Var &t_var) const override;
    [[nodiscard]] double get_ctr_dual(const Ctr &t_ctr) const override;
    [[nodiscard]] double get_ctr_farkas(const Ctr &t_ctr) const override;
    [[nodiscard]] double get_relative_gap() const override;
    [[nodiscard]] double get_absolute_gap() const override;
    [[nodiscard]] unsigned int get_n_solutions() const override;
    [[nodiscard]] unsigned int get_solution_index() const override;

    [[nodiscard]] const idol::Bilevel::Description& bilevel_description() const { return m_description; }

    static DynamicLib& get_dynamic_lib(bool t_throw_on_fail = true);
    static bool is_available();
    static std::string get_version();
protected:
    void build() override;
    void add(const Var &t_var) override;
    void add(const Ctr &t_ctr) override;
    void add(const QCtr &t_ctr) override;
    void add(const SOSCtr &t_ctr) override;
    void remove(const Var &t_var) override;
    void remove(const Ctr &t_ctr) override;
    void remove(const QCtr &t_ctr) override;
    void remove(const SOSCtr &t_ctr) override;
    void update() override;
    void write(const std::string &t_name) override;
    void hook_optimize() override;
    void set_solution_index(unsigned int t_index) override;
    void update_obj() override;
    void update_rhs() override;
    void update_obj_constant() override;
    void update_mat_coeff(const Ctr &t_ctr, const Var &t_var) override;
    void update_ctr_type(const Ctr &t_ctr) override;
    void update_ctr_rhs(const Ctr &t_ctr) override;
    void update_var_type(const Var &t_var) override;
    void update_var_lb(const Var &t_var) override;
    void update_var_ub(const Var &t_var) override;
    void update_var_obj(const Var &t_var) override;
};

#endif //IDOL_OPTIMIZERS_BILEVEL_BEERS_H
