//
// Created by henri on 22.12.26.
//

#include "idol/robust/optimizers/k-adaptability/CplexBranchAndCut.h"
#include <algorithm>

idol::Robust::KAdaptability::CplexBranchAndCut::CplexBranchAndCut(Formulation& t_formulation,
                                                                  Separation& t_separation,
                                                                  Optimizers::Cplex& t_cplex,
                                                                  bool t_alternate)
    : m_formulation(t_formulation),
      m_separation(t_separation),
      m_cplex(t_cplex),
      m_alternate(t_alternate) {

}

void idol::Robust::KAdaptability::CplexBranchAndCut::solve(const std::optional<PrimalPoint>& t_initial_solution) {

    auto& lib = Optimizers::Cplex::get_dynamic_lib();
    auto* env = m_cplex.cplex_env();

    m_formulation.model().update();
    m_cplex.solve_as_mip();

    // As the original implementation: the callbacks see the original problem, whose rows remain valid when scenario
    // constraints are added, and are called by a single thread.
    m_cplex.check_cplex_error(lib.CPXsetintparam(env, idol_CPXPARAM_MIP_Strategy_Search, idol_CPX_MIPSEARCH_TRADITIONAL));
    m_cplex.check_cplex_error(lib.CPXsetintparam(env, idol_CPXPARAM_MIP_Strategy_CallbackReducedLP, 0));
    m_cplex.check_cplex_error(lib.CPXsetintparam(env, idol_CPXPARAM_Preprocessing_Reduce, idol_CPX_PREREDUCE_PRIMALONLY));
    m_cplex.check_cplex_error(lib.CPXsetintparam(env, idol_CPXPARAM_Preprocessing_Linear, 0));
    m_cplex.check_cplex_error(lib.CPXsetintparam(env, idol_CPXPARAM_Threads, 1));

    m_cplex.check_cplex_error(lib.CPXsetincumbentcallbackfunc(env, incumbent_callback, this));
    m_cplex.check_cplex_error(lib.CPXsetbranchcallbackfunc(env, branch_callback, this));
    m_cplex.check_cplex_error(lib.CPXsetdeletenodecallbackfunc(env, delete_node_callback, this));

    if (t_initial_solution) {
        add_mip_start(*t_initial_solution);
    }

    m_exception = nullptr;
    try {
        m_formulation.model().optimize();
    } catch (...) {
        if (!m_exception) { throw; }
    }
    if (m_exception) {
        std::rethrow_exception(m_exception);
    }

}

void idol::Robust::KAdaptability::CplexBranchAndCut::add_mip_start(const PrimalPoint& t_solution) {

    std::vector<int> indices;
    std::vector<double> values;
    for (const auto& var : m_formulation.model().vars()) {
        indices.emplace_back(m_cplex.cplex_index(var));
        values.emplace_back(t_solution.get(var));
    }

    const int begin = 0;
    const int effort = idol_CPX_MIPSTART_CHECKFEAS;
    m_cplex.check_cplex_error(Optimizers::Cplex::get_dynamic_lib().CPXaddmipstarts(
            m_cplex.cplex_env(), m_cplex.cplex_problem(), 1, (int) indices.size(), &begin, indices.data(), values.data(), &effort, nullptr));

}

idol::PrimalPoint idol::Robust::KAdaptability::CplexBranchAndCut::point(const double* t_values) const {
    PrimalPoint result;
    for (const auto& var : m_formulation.model().vars()) {
        result.set(var, t_values[m_cplex.cplex_index(var)]);
    }
    return result;
}

idol::PrimalPoint idol::Robust::KAdaptability::CplexBranchAndCut::node_point(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom) const {
    std::vector<double> values(m_formulation.model().vars().size());
    m_cplex.check_cplex_error(Optimizers::Cplex::get_dynamic_lib().CPXgetcallbacknodex(t_env, t_cbdata, t_wherefrom, values.data(), 0, (int) values.size() - 1));
    return point(values.data());
}

idol::Robust::KAdaptability::CplexBranchAndCut::NodeData*
idol::Robust::KAdaptability::CplexBranchAndCut::node_data(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom) {
    void* result = nullptr;
    Optimizers::Cplex::get_dynamic_lib().CPXgetcallbacknodeinfo(t_env, t_cbdata, t_wherefrom, 0, idol_CPX_CALLBACK_INFO_NODE_USERHANDLE, &result);
    return static_cast<NodeData*>(result);
}

double idol::Robust::KAdaptability::CplexBranchAndCut::node_objective_value(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom) const {
    double result = 0.;
    m_cplex.check_cplex_error(Optimizers::Cplex::get_dynamic_lib().CPXgetcallbacknodeinfo(t_env, t_cbdata, t_wherefrom, 0, idol_CPX_CALLBACK_INFO_NODE_OBJVAL, &result));
    return result;
}

void idol::Robust::KAdaptability::CplexBranchAndCut::create_child(CPXCENVptr t_env,
                                                                  void* t_cbdata,
                                                                  int t_wherefrom,
                                                                  const std::list<TempCtr>& t_ctrs,
                                                                  double t_estimate,
                                                                  NodeData* t_data) const {

    std::vector<double> rhs;
    std::vector<char> sense;
    std::vector<int> begin, indices;
    std::vector<double> values;

    for (const auto& ctr : t_ctrs) {
        rhs.emplace_back(ctr.rhs());
        sense.emplace_back(ctr.type() == LessOrEqual ? idol_CPX_LE : ctr.type() == GreaterOrEqual ? idol_CPX_GE : idol_CPX_EQ);
        begin.emplace_back((int) indices.size());
        for (const auto& [var, coefficient] : ctr.lhs()) {
            indices.emplace_back(m_cplex.cplex_index(var));
            values.emplace_back(coefficient);
        }
    }

    int sequence_number;
    m_cplex.check_cplex_error(Optimizers::Cplex::get_dynamic_lib().CPXbranchcallbackbranchconstraints(
            t_env, t_cbdata, t_wherefrom, (int) rhs.size(), (int) indices.size(), rhs.data(), sense.data(), begin.data(),
            indices.data(), values.data(), t_estimate, t_data, &sequence_number));

}

void idol::Robust::KAdaptability::CplexBranchAndCut::assign_to_policies(CPXCENVptr t_env,
                                                                        void* t_cbdata,
                                                                        int t_wherefrom,
                                                                        unsigned int t_scenario,
                                                                        std::vector<unsigned int> t_policies,
                                                                        const NodeData& t_parent) const {

    const double estimate = node_objective_value(t_env, t_cbdata, t_wherefrom);

    const auto& scenario = m_separation.scenario(t_scenario);

    const auto create_policy_child = [&](unsigned int t_policy) {
        auto* data = new NodeData();
        data->n_active_policies = std::max(t_parent.n_active_policies, t_policy + 1);
        data->is_scenario_child = true;
        create_child(t_env, t_cbdata, t_wherefrom, m_formulation.scenario_constraints(t_policy, scenario), estimate, data);
    };

    if (t_policies.size() <= 2) {
        for (const unsigned int policy : t_policies) {
            create_policy_child(policy);
        }
        return;
    }

    create_policy_child(t_policies.front());

    auto* pending = new NodeData(t_parent);
    pending->violated_scenario.reset();
    pending->pending_scenario = t_scenario;
    pending->pending_policies.assign(t_policies.begin() + 1, t_policies.end());
    create_child(t_env, t_cbdata, t_wherefrom, {}, estimate, pending);

}

int idol::Robust::KAdaptability::CplexBranchAndCut::on_incumbent(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom, const double* t_x, int* t_is_feasible) {

    const bool is_node_solution = t_wherefrom == idol_CPX_CALLBACK_MIP_INCUMBENT_NODESOLN;
    auto* data = is_node_solution ? node_data(t_env, t_cbdata, t_wherefrom) : nullptr;

    if (data && data->is_pending()) {
        *t_is_feasible = 0;
        return 0;
    }

    std::optional<unsigned int> scenario;
    try {
        scenario = m_separation.find_violated_scenario(point(t_x), m_cplex.get_remaining_time());
    } catch (const SeparationTimeLimit&) {
        *t_is_feasible = 0;
        m_cplex.terminate();
        return 0;
    }
    *t_is_feasible = !scenario;

    if (is_node_solution) {
        if (!data) {
            data = new NodeData();
            void* previous = nullptr;
            m_cplex.check_cplex_error(Optimizers::Cplex::get_dynamic_lib().CPXcallbacksetuserhandle(t_env, t_cbdata, t_wherefrom, data, &previous));
        }
        data->violated_scenario = scenario;
    }

    return 0;
}

std::optional<unsigned int> idol::Robust::KAdaptability::CplexBranchAndCut::scenario_to_branch_on(const PrimalPoint& t_x,
                                                                                                  const NodeData& t_data,
                                                                                                  bool t_is_root,
                                                                                                  bool t_is_variable_branching) {

    auto result = t_data.violated_scenario;

    // The solution rejected by the incumbent callback may have changed since, e.g., because of cuts.
    if (result && m_separation.violation(t_x, m_separation.scenario(*result)) <= m_separation.tolerance()) {
        result = m_separation.find_violated_scenario(t_x, m_cplex.get_remaining_time());
    }

    if (result) {
        return result;
    }

    if (t_is_root) {
        return m_separation.find_violated_scenario(t_x, m_cplex.get_remaining_time());
    }

    if (m_alternate && !t_data.is_scenario_child && t_is_variable_branching) {
        return m_separation.most_violated_in_pool(t_x, s_pool_tolerance);
    }

    return {};
}

int idol::Robust::KAdaptability::CplexBranchAndCut::on_branch(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom, int t_type, int t_n_children, int* t_user_action) {

    *t_user_action = idol_CPX_CALLBACK_DEFAULT;

    const auto* existing_data = node_data(t_env, t_cbdata, t_wherefrom);
    const NodeData data = existing_data ? *existing_data : NodeData();

    if (data.is_pending()) {
        assign_to_policies(t_env, t_cbdata, t_wherefrom, data.pending_scenario, data.pending_policies, data);
        *t_user_action = idol_CPX_CALLBACK_SET;
        return 0;
    }

    std::optional<unsigned int> scenario;
    try {
        scenario = scenario_to_branch_on(node_point(t_env, t_cbdata, t_wherefrom), data, !existing_data, t_n_children > 0 && t_type == idol_CPX_TYPE_VAR);
    } catch (const SeparationTimeLimit&) {
        // The node itself, as its only child: no part of the tree is lost while CPLEX stops.
        m_cplex.terminate();
        create_child(t_env, t_cbdata, t_wherefrom, {}, node_objective_value(t_env, t_cbdata, t_wherefrom), new NodeData(data));
        *t_user_action = idol_CPX_CALLBACK_SET;
        return 0;
    }

    if (scenario) {
        // As the original implementation, the children are created from the last candidate policy (the new one) down.
        auto policies = m_formulation.candidate_policies(data.n_active_policies);
        std::reverse(policies.begin(), policies.end());
        assign_to_policies(t_env, t_cbdata, t_wherefrom, *scenario, std::move(policies), data);
        *t_user_action = idol_CPX_CALLBACK_SET;
        return 0;
    }

    for (int i = 0 ; i < t_n_children ; ++i) {
        auto* child = new NodeData(data);
        child->is_scenario_child = false;
        child->violated_scenario.reset();
        int sequence_number;
        m_cplex.check_cplex_error(Optimizers::Cplex::get_dynamic_lib().CPXbranchcallbackbranchasCPLEX(t_env, t_cbdata, t_wherefrom, i, child, &sequence_number));
    }
    if (t_n_children > 0) {
        *t_user_action = idol_CPX_CALLBACK_SET;
    }

    return 0;
}

int idol::Robust::KAdaptability::CplexBranchAndCut::incumbent_callback(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom, void* t_handle,
                                                                       double, double* t_x, int* t_is_feasible, int* t_user_action) {
    auto& self = *static_cast<CplexBranchAndCut*>(t_handle);
    *t_user_action = idol_CPX_CALLBACK_SET;
    try {
        return self.on_incumbent(t_env, t_cbdata, t_wherefrom, t_x, t_is_feasible);
    } catch (...) {
        self.m_exception = std::current_exception();
        return 1;
    }
}

int idol::Robust::KAdaptability::CplexBranchAndCut::branch_callback(CPXCENVptr t_env, void* t_cbdata, int t_wherefrom, void* t_handle,
                                                                    int t_type, int, int t_n_children, int, const int*, const int*,
                                                                    const char*, const double*, const double*, int* t_user_action) {
    auto& self = *static_cast<CplexBranchAndCut*>(t_handle);
    try {
        return self.on_branch(t_env, t_cbdata, t_wherefrom, t_type, t_n_children, t_user_action);
    } catch (...) {
        self.m_exception = std::current_exception();
        return 1;
    }
}

void idol::Robust::KAdaptability::CplexBranchAndCut::delete_node_callback(CPXCENVptr, int, void*, int, void* t_data) {
    delete static_cast<NodeData*>(t_data);
}
