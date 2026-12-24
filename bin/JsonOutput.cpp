#include "JsonOutput.h"
#include "Arguments.h"
#include "idol/modeling.h"
#include "idol/bilevel/modeling/Description.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/robust/optimizers/column-and-constraint-generation/scenario-strategies/BendersCuts.h"
#include "idol/robust/optimizers/column-and-constraint-generation/master-strategies/InexactMaster.h"
#include "idol/robust/optimizers/bilevel-based-branch-and-bound/MaxMinBranching.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/Optimizers_BranchAndBound.h"
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <algorithm>
#include <stdexcept>
#include <vector>

namespace {

class JsonObjectWriter {
    std::ostream& m_out;
    std::vector<bool> m_first;
    std::vector<bool> m_array;

    static void string(std::ostream& t_out, const std::string& t_value) {
        static constexpr char hex[] = "0123456789abcdef";
        t_out << '"';
        for (unsigned char c : t_value) {
            switch (c) {
                case '"': t_out << "\\\""; break;
                case '\\': t_out << "\\\\"; break;
                case '\n': t_out << "\\n"; break;
                case '\r': t_out << "\\r"; break;
                case '\t': t_out << "\\t"; break;
                default:
                    if (c < 0x20) {
                        t_out << "\\u00" << hex[c >> 4] << hex[c & 0x0f];
                    } else {
                        t_out << static_cast<char>(c);
                    }
            }
        }
        t_out << '"';
    }

    void key(const std::string& t_name) {
        if (m_array.back()) { throw std::logic_error("JSON key outside object"); }
        if (!m_first.back()) { m_out << ",\n"; }
        m_first.back() = false;
        m_out << std::string(m_first.size() * 2, ' ');
        string(m_out, t_name);
        m_out << ": ";
    }
public:
    explicit JsonObjectWriter(std::ostream& t_out) : m_out(t_out), m_first(1, true), m_array(1, false) {
        m_out << "{\n" << std::setprecision(std::numeric_limits<double>::max_digits10);
    }

    void begin(const std::string& t_name) {
        key(t_name);
        m_out << "{\n";
        m_first.push_back(true);
        m_array.push_back(false);
    }

    void begin_array(const std::string& t_name) {
        key(t_name);
        m_out << "[\n";
        m_first.push_back(true);
        m_array.push_back(true);
    }

    void begin_element() {
        if (!m_array.back()) { throw std::logic_error("JSON element outside array"); }
        if (!m_first.back()) { m_out << ",\n"; }
        m_first.back() = false;
        m_out << std::string(m_first.size() * 2, ' ') << "{\n";
        m_first.push_back(true);
        m_array.push_back(false);
    }

    void end() {
        const bool array = m_array.back();
        m_array.pop_back();
        m_first.pop_back();
        m_out << '\n' << std::string(m_first.size() * 2, ' ') << (array ? ']' : '}');
    }

    void field(const std::string& t_name, const std::string& t_value) {
        key(t_name);
        string(m_out, t_value);
    }

    void field(const std::string& t_name, bool t_value) {
        key(t_name);
        m_out << (t_value ? "true" : "false");
    }

    void field(const std::string& t_name, unsigned int t_value) {
        key(t_name);
        m_out << t_value;
    }

    void field(const std::string& t_name, double t_value) {
        key(t_name);
        if (std::isfinite(t_value) && !idol::is_pos_inf(t_value) && !idol::is_neg_inf(t_value)) {
            m_out << t_value;
        } else {
            m_out << "null";
        }
    }

    void finish() { m_out << "\n}\n"; }
};

template<class T>
std::string as_string(const T& t_value) {
    std::ostringstream stream;
    stream << t_value;
    return stream.str();
}

}

void write_json_output(idol::Model& t_model, const Arguments& t_args,
                       const idol::Bilevel::Description* t_bilevel_description) {
    if (t_args.json_output_file.empty()) { return; }
    std::ofstream file(t_args.json_output_file);
    if (!file) { throw std::runtime_error("Cannot open JSON output file: " + t_args.json_output_file); }
    JsonObjectWriter json(file);
    json.field("idol_version", std::string(IDOL_VERSION));
    json.field("problem_type", std::string(t_args.problem_type == MILP ? "milp" :
        t_args.problem_type == BilevelProblem ? "bilevel" : "robust"));
    json.begin("inputs");
    json.field("model", t_args.file);
    json.field("aux", t_args.aux_file);
    json.field("counterfactual", t_args.ce_file);
    json.field("uncertainty_parameters", t_args.uncertainty_param_file);
    json.field("uncertainty_set", t_args.uncertainty_set_file);
    json.end();
    json.begin("configuration");
    json.field("algorithm", t_args.algorithm);
    json.field("json_include", t_args.json_include);
    json.field("separation", t_args.separation);
    json.field("separation_type", t_args.separation_type);
    json.field("heuristic", t_args.heuristic);
    json.field("verification", t_args.verification);
    json.field("inexact", t_args.inexact);
    json.field("pooled_separation", t_args.pooled_separation);
    json.field("cut_selection", t_args.cut_selection);
    json.field("pool_expansion", t_args.pool_expansion);
    json.field("violation_norm", t_args.violation_norm);
    json.field("elastic_rows", t_args.elastic_rows);
    json.field("mountain_climbing", t_args.mountain_climbing);
    json.field("intermediate_scenarios", t_args.intermediate_scenarios);
    json.field("intermediate_cuts", t_args.intermediate_cuts);
    json.field("bbbb_branching", t_args.max_min_branching);
    json.field("bbbb_node_selection", t_args.max_min_node_selection);
    json.field("bbbb_threads", t_args.bbbb_threads);
    json.field("bbbb_branch_diagnostics", t_args.max_min_branch_diagnostics);
    json.field("iis", t_args.max_min_use_iis);
    json.field("bbbb_cut_stop", t_args.bbbb_cut_stop);
    json.field("bbbb_copy_penalty", t_args.bbbb_copy_penalty);
    json.field("complete_recourse", t_args.complete_recourse);
    json.field("zero_one_polytope", t_args.zero_one_polytope);
    json.field("pessimistic", t_args.pessimistic);
    json.field("no_kleinert_vi", t_args.no_kleinert_vi);
    if (t_args.n_policies != static_cast<unsigned int>(-1)) { json.field("n_policies", t_args.n_policies); }
    json.field("bound_provider", t_args.bound_provider);
    json.field("julia_using", t_args.julia_using);
    json.field("jump_optimizer", t_args.jump_optimizer);
    json.field("save_primal", t_args.save_primal_file);
    json.field("logs", !t_args.mute);
    json.field("solver", t_args.solver);
    json.field("lp_solver", t_args.lp_solver);
    json.field("milp_solver", t_args.milp_solver);
    json.field("nlp_solver", t_args.nlp_solver);
    json.field("time_limit_seconds", t_args.time_limit);
    json.field("thread_limit", t_args.n_threads);
    json.field("feasibility_tolerance", t_args.tol_feasibility < 0. ? idol::Inf : t_args.tol_feasibility);
    json.field("optimality_tolerance", t_args.tol_optimality < 0. ? idol::Inf : t_args.tol_optimality);
    json.field("integrality_tolerance", t_args.tol_integrality < 0. ? idol::Inf : t_args.tol_integrality);
    json.field("mip_relative_gap_tolerance", t_args.tol_mip_relative_gap < 0. ? idol::Inf : t_args.tol_mip_relative_gap);
    json.field("mip_absolute_gap_tolerance", t_args.tol_mip_absolute_gap < 0. ? idol::Inf : t_args.tol_mip_absolute_gap);
    json.end();
    json.begin("result");
    json.field("optimizer", t_model.optimizer().name());
    json.field("status", as_string(t_model.get_status()));
    json.field("reason", as_string(t_model.get_reason()));
    json.field("time_seconds", t_model.optimizer().time().count());
    json.field("best_objective", t_model.get_best_obj());
    json.field("best_bound", t_model.get_best_bound());
    json.field("relative_gap", idol::relative_gap(t_model.get_best_bound(), t_model.get_best_obj()));
    json.field("absolute_gap", idol::absolute_gap(t_model.get_best_bound(), t_model.get_best_obj()));
    json.end();
    json.begin("effective_tolerances");
    json.field("feasibility", t_model.optimizer().get_tol_feasibility());
    json.field("optimality", t_model.optimizer().get_tol_optimality());
    json.field("integrality", t_model.optimizer().get_tol_integer());
    json.field("mip_relative_gap", t_model.optimizer().get_tol_mip_relative_gap());
    json.field("mip_absolute_gap", t_model.optimizer().get_tol_mip_absolute_gap());
    json.end();
    json.begin("metrics");
    json.field("solutions", t_model.optimizer().get_n_solutions());
    if (const auto* ccg = dynamic_cast<const idol::Optimizers::Robust::ColumnAndConstraintGeneration*>(&t_model.optimizer())) {
        json.field("outer_iterations", ccg->get_n_iterations());
        json.field("master_solves", ccg->get_n_master_solves());
        json.field("master_time_seconds", ccg->get_master_timer().cumulative_count());
        json.field("separation_time_seconds", ccg->get_separation_timer().cumulative_count());
        json.field("scenarios_in_master", ccg->get_n_scenarios());
        json.field("feasibility_scenarios_added", ccg->get_n_feasibility_scenarios_added());
        json.field("optimality_scenarios_added", ccg->get_n_optimality_scenarios_added());
        json.field("unified_scenarios_added", ccg->get_n_unified_scenarios_added());
        json.field("heuristic_scenarios_added", ccg->get_n_heuristic_scenarios_added());
        json.field("certifications", ccg->get_n_certifications());
        if (const auto* cuts = dynamic_cast<const idol::Robust::CCG::BendersCuts*>(&ccg->get_scenario_strategy())) {
            json.field("benders_cuts", cuts->get_n_cuts());
            json.field("pooled_scenarios", cuts->get_n_pooled_scenarios());
            json.field("separated_scenarios", cuts->get_n_separated_scenarios());
            json.field("recourse_solves", cuts->get_n_recourse_solves());
        }
        if (const auto* inexact = dynamic_cast<const idol::Robust::CCG::InexactMaster*>(&ccg->get_master_strategy())) {
            json.field("inexact_exploitations", inexact->get_n_exploitations());
            json.field("inexact_valid_master_bounds", inexact->get_n_valid_bounds());
        }
    }
    if (const auto* bbbb = dynamic_cast<const idol::Optimizers::BranchAndBound<idol::Robust::MaxMin::NodeInfo>*>(&t_model.optimizer())) {
        json.field("nodes_created", bbbb->n_created_nodes());
        json.field("nodes_solved", bbbb->n_solved_nodes());
        json.field("nodes_active", bbbb->n_active_nodes());
    }
    json.end();
    json.begin_array("solutions");
    const auto* ccg = dynamic_cast<const idol::Optimizers::Robust::ColumnAndConstraintGeneration*>(&t_model.optimizer());
    const auto original_index = t_model.get_n_solutions() ? t_model.get_solution_index() : 0u;
    try {
        for (unsigned int index = 0; index < t_model.get_n_solutions(); ++index) {
            const auto solution_index = t_model.get_n_solutions() == 1 && !ccg
                                        ? original_index : index;
            if (solution_index != t_model.get_solution_index() ||
                (ccg && !ccg->selected_solution_is_incumbent())) {
                t_model.set_solution_index(solution_index);
            }
            json.begin_element();
            json.field("index", solution_index);
            const bool master_candidate = ccg && !ccg->selected_solution_is_incumbent();
            json.field("role", std::string(master_candidate ? "master_candidate" : "incumbent"));
            if (master_candidate) {
                const auto& point = ccg->get_selected_iteration_solution();
                json.field("status", as_string(point.status()));
                json.field("reason", as_string(point.reason()));
                json.field("master_objective", point.objective_value());
            } else {
                json.field("status", as_string(t_model.get_status()));
                json.field("reason", as_string(t_model.get_reason()));
            }
            json.begin("values");
            std::vector<std::string> names;
            for (const auto& var : t_model.vars()) {
                if (t_bilevel_description && t_bilevel_description->is_lower(var)) { continue; }
                if (var.name().empty() || std::find(names.begin(), names.end(), var.name()) != names.end()) {
                    throw std::runtime_error("JSON solutions require unique nonempty variable names: " + var.name());
                }
                names.push_back(var.name());
                json.field(var.name(), t_model.get_var_primal(var));
            }
            json.end();
            json.end();
        }
    } catch (...) {
        if (t_model.get_n_solutions() && t_model.get_solution_index() != original_index) {
            t_model.set_solution_index(original_index);
        }
        throw;
    }
    if (t_model.get_n_solutions() && t_model.get_solution_index() != original_index) {
        t_model.set_solution_index(original_index);
    }
    json.end();
    json.finish();
    if (!file) { throw std::runtime_error("Cannot write JSON output file: " + t_args.json_output_file); }
}
