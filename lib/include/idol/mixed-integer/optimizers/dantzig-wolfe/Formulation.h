//
// Created by henri on 31.10.23.
//

#ifndef IDOL_FORMULATION_H
#define IDOL_FORMULATION_H

#include "idol/mixed-integer/modeling/models/Model.h"
#include "idol/general/utils/GeneratorPool.h"
#include "idol/general/utils/GenerationPattern.h"
#include "idol/general/utils/Map.h"
#include <unordered_set>

namespace idol::DantzigWolfe {
    class Formulation;
}

class idol::DantzigWolfe::Formulation {
    using PresentGeneratorsList = std::list<std::pair<Var, const PrimalPoint&>>;

    Annotation<unsigned int> m_decomposition;

    const Model& m_original_formulation;
    Model m_master;
    std::vector<Model> m_sub_problems;
    std::vector<GenerationPattern<Var>> m_generation_patterns;
    std::vector<GeneratorPool<Var>> m_pools;
    std::vector<std::unordered_set<std::size_t>> m_generator_fingerprints;
    std::vector<double> m_point_upper_multiplicities;
    std::vector<PresentGeneratorsList> m_present_generators;

    Map<Var, Ctr> m_soft_branching_lower_bound_constraints;
    Map<Var, Ctr> m_soft_branching_upper_bound_constraints;

    unsigned int compute_n_sub_problems(const Model& t_original_formulation);
    void set_decomposition_by_var(const Model& t_original_formulation);
    void initialize_sub_problems(unsigned int t_n_sub_problems);
    void initialize_generation_patterns(unsigned int t_n_sub_problems);
    void initialize_pools(unsigned int t_n_sub_problems);
    void initialize_present_generators(unsigned int t_n_sub_problems);
    void dispatch_variables(const Model& t_original_formulation);
    void dispatch_constraints(const Model& t_original_formulation);
    void dispatch_linking_constraint(const Ctr& t_original_ctr, const LinExpr<Var>& t_row, CtrType t_type, double t_rhs);
    std::pair<LinExpr<Var>, std::vector<LinExpr<Var>>> decompose_expression(const LinExpr<Var> &t_linear);
    void dispatch_objective_function(const Model& t_original_formulation);
    bool is_feasible(const PrimalPoint& t_primal, unsigned int t_sub_problem_id);
    void activate_column(unsigned int t_sub_problem_id, const Var& t_var, const PrimalPoint& t_generator);
    std::size_t generator_fingerprint(const PrimalPoint& t_generator) const;
    const std::pair<Var, PrimalPoint>* find_matching_generator(unsigned int t_sub_problem_id, const PrimalPoint& t_generator) const;

    void apply_sub_problem_bound_on_master(bool t_is_lb, const idol::Var &t_var, unsigned int t_sub_problem_id, double t_value);
    LinExpr<Var> reformulate_sub_problem_variable(const Var &t_var, unsigned int t_sub_problem_id);
public:
    Formulation(const Model& t_original_formulation, const Annotation<unsigned int>& t_decomposition);

    Model& master() { return m_master; }
    const Model& master() const { return m_master; }

    auto sub_problems() { return IteratorForward(m_sub_problems); }
    auto sub_problems() const { return ConstIteratorForward(m_sub_problems); }

    auto present_generators(unsigned int t_id) const { return ConstIteratorForward(m_present_generators[t_id]); }

    Model& sub_problem(unsigned int t_id) { return m_sub_problems[t_id]; }
    const Model& sub_problem(unsigned int t_id) const { return m_sub_problems[t_id]; }

    Model& get_model(const Var& t_var);
    const Model& get_model(const Var& t_var) const;

    Model& get_model(const Ctr& t_ctr);
    const Model& get_model(const Ctr& t_ctr) const;

    const Annotation<unsigned int>& decomposition() const { return m_decomposition; }

    GeneratorPool<Var>& column_pool(unsigned int t_sub_problem_id) { return m_pools[t_sub_problem_id]; }

    const GeneratorPool<Var>& column_pool(unsigned int t_sub_problem_id) const { return m_pools[t_sub_problem_id]; }

    unsigned int n_sub_problems() const { return m_sub_problems.size(); }

    void add_aggregation_constraint(unsigned int t_sub_problem_id, double t_lower_multiplicity, double t_upper_multiplicity);

    AffExpr<Var> compute_sub_problem_objective(unsigned int t_sub_problem_id, const DualPoint& t_master_dual, bool t_use_farkas = false) const;

    void update_sub_problem_objective(unsigned int t_sub_problem_id, const DualPoint& t_master_dual, bool t_use_farkas = false);

    void generate_column(unsigned int t_sub_problem_id, PrimalPoint t_generator);

    void generate_ray(unsigned int t_sub_problem_id, PrimalPoint t_ray);

    /** Stores a point or ray of the sub-problem in its pool, unless it is there already, without adding its column to
     * the master: the column enters the master when it is feasible for the sub-problem and improves the master (see
     * activate_improving_columns). Returns true if the generator is new. */
    bool add_generator_to_pool(unsigned int t_sub_problem_id, PrimalPoint t_generator);

    double compute_reduced_cost(unsigned int t_sub_problem_id, const DualPoint& t_master_dual, const PrimalPoint& t_generator);

    unsigned int activate_improving_columns(unsigned int t_sub_problem_id, const DualPoint& t_master_dual,
                                            bool t_use_farkas, unsigned int t_max_columns,
                                            double t_tolerance);

    double compute_sub_problem_variable_cost(unsigned int t_sub_problem_id,
                                             const DualPoint& t_master_dual,
                                             const Var& t_var) const;

    double compute_ray_reduced_cost(unsigned int t_sub_problem_id, const DualPoint& t_master_dual, const PrimalPoint& t_ray, bool t_use_farkas = false);

    bool is_recession_direction(const PrimalPoint& t_ray, unsigned int t_sub_problem_id) const;

    const GenerationPattern<Var>& generation_pattern(const Var& t_var) const;

    const GenerationPattern<Var>& generation_pattern(unsigned int t_sub_problem_id) const {
        return m_generation_patterns[t_sub_problem_id];
    }

    double get_original_space_var_primal(const Var& t_var, const PrimalPoint& t_master_primal) const;

    PrimalPoint build_original_space_solution(const PrimalPoint& t_master_primal) const;

    PrimalPoint build_original_space_ray(const PrimalPoint& t_master_ray) const;

    void update_var_lb(const Var& t_var, double t_lb, bool t_hard, bool t_remove_infeasible_columns);

    void update_var_ub(const Var& t_var, double t_ub, bool t_hard, bool t_remove_infeasible_columns);

    void remove_column_if(unsigned int t_sub_problem_id, const std::function<bool(const Var &, const PrimalPoint &)> &t_indicator_for_removal);

    void update_obj(const QuadExpr<Var>& t_expr);

    void update_var_obj(const Var& t_var, double t_obj);

    void clean_up(unsigned int t_sub_problem_id, double t_ratio, const PrimalPoint& t_master_solution, bool t_keep_active_columns);

    void add(const Var& t_var, double t_lb, double t_ub, VarType t_type, const LinExpr<Ctr>& t_column);

    void add(const Ctr& t_ctr, CtrType t_type, const LinExpr<Var>& t_row, double t_rhs);

    void remove(const Var& t_var);

    void remove(const Ctr& t_ctr);

    unsigned int get_n_present_generators() const;

    void load_columns_from_pool();

    void add_sub_problem();
};

#endif //IDOL_FORMULATION_H
