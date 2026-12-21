//
// Created by henri on 30/03/23.
//

#ifndef IDOL_INTEGERMASTER_H
#define IDOL_INTEGERMASTER_H

#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallbackFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallback.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/Optimizers_DantzigWolfeDecomposition.h"

namespace idol::Heuristics {
    template<class NodeInfoT>  class IntegerMaster;
}

template<class NodeInfoT = idol::DefaultNodeInfo>
class idol::Heuristics::IntegerMaster : public BranchAndBoundCallbackFactory<NodeInfoT> {
    std::unique_ptr<OptimizerFactory> m_optimizer_factory;

    std::optional<bool> m_integer_columns;

    std::optional<double> m_time_limit;
    std::optional<unsigned int> m_iteration_limit;
    std::optional<unsigned int> m_max_depth;
    std::optional<unsigned int> m_frequency;
    std::optional<double> m_warmup_time;
    std::optional<double> m_node_time_budget_fraction;

    IntegerMaster(const IntegerMaster& t_src);
public:
    IntegerMaster() = default;

    [[nodiscard]] static VarType generator_type(const PrimalPoint& t_generator) {
        return t_generator.status() == Unbounded ? Integer : Binary;
    }

    IntegerMaster(IntegerMaster&&) noexcept = default;

    IntegerMaster& operator=(const IntegerMaster&) = delete;
    IntegerMaster& operator=(IntegerMaster&&) noexcept = default;

    class Strategy : public BranchAndBoundCallback<NodeInfoT> {
        std::unique_ptr<OptimizerFactory> m_optimizer_factory;
        bool m_integer_columns = true;
        double m_time_limit = std::numeric_limits<double>::max();
        unsigned int m_iteration_limit = std::numeric_limits<unsigned int>::max();
        unsigned int m_max_depth = 1000;
        unsigned int m_frequency = 20;
        unsigned int m_initial_frequency = 20;
        unsigned int m_failures = 0;
        unsigned int m_backoffs = 0;
        bool m_root_checkpoint_attempted = false;
        bool m_root_final_attempted = false;
        bool m_node_calls_disabled = false;
        double m_warmup_time = 5.;
        double m_node_time_budget_fraction = .1;
        double m_node_time_used = 0.;
    protected:
        void initialize() override;
        void operator()(CallbackEvent t_event) override;
    public:
        explicit Strategy(const OptimizerFactory& t_optimizer);

        [[nodiscard]] bool with_integer_columns() const { return m_integer_columns; }

        void set_integer_columns(bool t_value) { m_integer_columns = t_value; }

        void set_time_limit(double t_time_limit) { m_time_limit = std::max(0., t_time_limit); }

        void set_iteration_limit(unsigned int t_iteration_limit) { m_iteration_limit = t_iteration_limit; }

        void set_max_depth(unsigned int t_max_depth) { m_max_depth = t_max_depth; }

        void set_frequency(unsigned int t_frequency) {
            if (t_frequency == 0) { throw Exception("IntegerMaster frequency must be positive."); }
            m_initial_frequency = m_frequency = t_frequency;
        }

        void set_warmup_time(double t_seconds) { m_warmup_time = std::max(0., t_seconds); }

        void set_node_time_budget_fraction(double t_fraction) {
            if (!(t_fraction >= 0. && t_fraction <= 1.)) {
                throw Exception("IntegerMaster node time budget fraction must be in [0, 1].");
            }
            m_node_time_budget_fraction = t_fraction;
        }
    };

    BranchAndBoundCallback<NodeInfoT> *operator()() override;

    [[nodiscard]] BranchAndBoundCallbackFactory<NodeInfoT> *clone() const override;

    IntegerMaster& with_optimizer(const OptimizerFactory& t_optimizer);

    IntegerMaster& with_integer_columns(bool t_value);

    IntegerMaster& with_time_limit(double t_time_limit);

    IntegerMaster& with_iteration_limit(unsigned int t_iteration_limit);

    IntegerMaster& with_max_depth(unsigned int t_max_depth);

    IntegerMaster& with_frequency(unsigned int t_frequency);

    IntegerMaster& with_warmup_time(double t_seconds);

    IntegerMaster& with_node_time_budget_fraction(double t_fraction);
};

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT>::IntegerMaster(const IntegerMaster& t_src)
        : m_optimizer_factory(t_src.m_optimizer_factory ? t_src.m_optimizer_factory->clone() : nullptr),
          m_integer_columns(t_src.m_integer_columns),
          m_time_limit(t_src.m_time_limit),
          m_iteration_limit(t_src.m_iteration_limit),
          m_max_depth(t_src.m_max_depth),
          m_frequency(t_src.m_frequency),
          m_warmup_time(t_src.m_warmup_time),
          m_node_time_budget_fraction(t_src.m_node_time_budget_fraction)
{}

template<class NodeInfoT>
idol::BranchAndBoundCallback<NodeInfoT> *idol::Heuristics::IntegerMaster<NodeInfoT>::operator()() {

    if (!m_optimizer_factory) {
        throw Exception("No solver was given to solve the integer master problem, please call IntegerMaster.rst::with_osi_interface to configure.");
    }

    auto* result = new Strategy(*m_optimizer_factory);

    if (m_integer_columns.has_value()) {
        result->set_integer_columns(m_integer_columns.value());
    }

    if (m_time_limit.has_value()) {
        result->set_time_limit(m_time_limit.value());
    }

    if (m_iteration_limit.has_value()) {
        result->set_iteration_limit(m_iteration_limit.value());
    }

    if (m_max_depth.has_value()){
        result->set_max_depth(m_max_depth.value());
    }

    if (m_frequency.has_value()) {
        result->set_frequency(m_frequency.value());
    }

    if (m_warmup_time.has_value()) {
        result->set_warmup_time(m_warmup_time.value());
    }

    if (m_node_time_budget_fraction.has_value()) {
        result->set_node_time_budget_fraction(m_node_time_budget_fraction.value());
    }

    return result;
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT> &idol::Heuristics::IntegerMaster<NodeInfoT>::with_optimizer(const OptimizerFactory &t_optimizer) {

    if (m_optimizer_factory) {
        throw Exception("A solver has already been given.");
    }

    m_optimizer_factory.reset(t_optimizer.clone());

    return *this;
}

template<class NodeInfoT>
idol::BranchAndBoundCallbackFactory<NodeInfoT> *idol::Heuristics::IntegerMaster<NodeInfoT>::clone() const {
    return new IntegerMaster(*this);
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT> &idol::Heuristics::IntegerMaster<NodeInfoT>::with_integer_columns(bool t_value) {
    m_integer_columns = t_value;
    return *this;
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT> &idol::Heuristics::IntegerMaster<NodeInfoT>::with_time_limit(double t_time_limit) {
    m_time_limit = t_time_limit;
    return *this;
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT> &idol::Heuristics::IntegerMaster<NodeInfoT>::with_iteration_limit(unsigned int t_iteration_limit) {
    m_iteration_limit = t_iteration_limit;
    return *this;
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT> &idol::Heuristics::IntegerMaster<NodeInfoT>::with_max_depth(unsigned int t_max_depth) {
    m_max_depth = t_max_depth;
    return *this;
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT> &idol::Heuristics::IntegerMaster<NodeInfoT>::with_frequency(unsigned int t_frequency) {
    if (t_frequency == 0) { throw Exception("IntegerMaster frequency must be positive."); }
    m_frequency = t_frequency;
    return *this;
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT> &idol::Heuristics::IntegerMaster<NodeInfoT>::with_warmup_time(double t_seconds) {
    m_warmup_time = std::max(0., t_seconds);
    return *this;
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT> &idol::Heuristics::IntegerMaster<NodeInfoT>::with_node_time_budget_fraction(double t_fraction) {
    if (!(t_fraction >= 0. && t_fraction <= 1.)) {
        throw Exception("IntegerMaster node time budget fraction must be in [0, 1].");
    }
    m_node_time_budget_fraction = t_fraction;
    return *this;
}

template<class NodeInfoT>
idol::Heuristics::IntegerMaster<NodeInfoT>::Strategy::Strategy(const OptimizerFactory &t_optimizer)
        : m_optimizer_factory(t_optimizer.clone()) {

}

template<class NodeInfoT>
void idol::Heuristics::IntegerMaster<NodeInfoT>::Strategy::initialize() {
    m_frequency = m_initial_frequency;
    m_failures = m_backoffs = 0;
    m_root_checkpoint_attempted = m_root_final_attempted = m_node_calls_disabled = false;
    m_node_time_used = 0.;
}

template<class NodeInfoT>
void idol::Heuristics::IntegerMaster<NodeInfoT>::Strategy::operator()(CallbackEvent t_event) {

    const bool root = this->node().level() == 0;
    if (root) {
        const bool at_checkpoint = t_event == RootCheckpoint ||
                                   (t_event == InvalidSolution && this->is_temporary_point());
        if (at_checkpoint) {
            if (m_root_checkpoint_attempted) { return; }
            m_root_checkpoint_attempted = true;
        } else if (t_event == InvalidSolution) {
            if (m_root_final_attempted) { return; }
            m_root_final_attempted = true;
        } else {
            return;
        }
    } else if (t_event != InvalidSolution || m_node_calls_disabled ||
               this->time().count() < m_warmup_time ||
               this->node_count() % m_frequency != 0) {
        return;
    }

    if (m_max_depth < this->node().level()) {
        return;
    }

    const auto& outer = this->original_model().optimizer();
    const double outer_limit = outer.get_param_time_limit();
    double node_budget = std::numeric_limits<double>::max();
    if (m_node_time_budget_fraction == 0.) {
        node_budget = 0.;
    } else if (outer_limit < std::numeric_limits<double>::max()) {
        node_budget = outer_limit * m_node_time_budget_fraction - m_node_time_used;
    }
    const double call_limit = root ? m_time_limit : std::min(m_time_limit, node_budget);
    if (call_limit <= 0. || outer.get_remaining_time() <= 0.) { return; }
    const double start_time = this->time().count();
    const double incumbent_before = this->best_obj();

    const auto& relaxation = this->relaxation();
    const auto& dantzig_wolfe_optimizer = relaxation.optimizer().template as<Optimizers::DantzigWolfeDecomposition>();
    const auto& original_model = this->original_model();
    const auto& formulation = dantzig_wolfe_optimizer.formulation();
    const unsigned int n_sub_problems = formulation.n_sub_problems();

    std::unique_ptr<Model> integer_master_new(relaxation.clone());
    auto& dw = integer_master_new->optimizer().as<Optimizers::DantzigWolfeDecomposition>();

    // Here, we add all columns currently present in the relaxation
    for (unsigned int k = 0 ; k < n_sub_problems ; ++k) {
        for (const auto& [var, col] : formulation.present_generators(k)) {
            if (col.status() == Unbounded) {
                dw.formulation().generate_ray(k, col);
            } else {
                dw.formulation().generate_column(k, col);
            }
        }
    }

    // Set integers
    if (m_integer_columns) {
        for (unsigned int i = 0 ; i < n_sub_problems ; ++i) {
            for (const auto &[alpha, generator]: dw.formulation().present_generators(i)) {
                dw.formulation().master().set_var_type(alpha, IntegerMaster<NodeInfoT>::generator_type(generator));
            }
        }
    }

    // Use different master optimizer
    dw.set_master_optimizer_factory(*m_optimizer_factory);
    auto& integer_master = dw.formulation().master();
    integer_master.use(*m_optimizer_factory);
    // The Dantzig-Wolfe limit below disables pricing; this limit caps the MIP solve.
    if (m_iteration_limit != std::numeric_limits<unsigned int>::max()) {
        auto& optimizer = integer_master.optimizer();
        optimizer.set_param_iteration_limit(std::min(m_iteration_limit, optimizer.get_param_iteration_limit()));
    }

    // Set parameters
    dw.set_param_logs(false);
    dw.set_param_iteration_limit(0);
    dw.set_param_time_limit(std::min({dw.get_param_time_limit(), call_limit,
                                      outer.get_remaining_time()}));
    dw.set_param_threads(std::min(dw.get_param_thread_limit(), outer.get_param_thread_limit()));

    // Set bound limit if there is a current incumbent
    auto& branch_and_bound = this->original_model().optimizer().template as<Optimizers::BranchAndBound<NodeInfoT>>();;
    dw.set_param_best_bound_stop(branch_and_bound.get_best_obj());

    integer_master_new->optimize();

    if (!root) { m_node_time_used += std::max(0., this->time().count() - start_time); }

    const int status = integer_master_new->get_status();

    if (status == Optimal || status == Feasible) {
        auto* info = new NodeInfoT();
        info->save(original_model, *integer_master_new);
        this->submit_heuristic_solution(info);
    }

    if (root) { return; }

    if (this->best_obj() < incumbent_before) {
        m_frequency = m_initial_frequency;
        m_failures = m_backoffs = 0;
    } else {
        ++m_failures;
        if (m_failures % 2 == 0 && m_backoffs < 6) {
            m_frequency = m_frequency <= std::numeric_limits<unsigned int>::max() / 2
                          ? 2 * m_frequency : std::numeric_limits<unsigned int>::max();
            ++m_backoffs;
        }
        if (m_failures >= 8 && this->best_obj() < Inf) {
            m_node_calls_disabled = true;
        }
    }

}

#endif //IDOL_INTEGERMASTER_H
