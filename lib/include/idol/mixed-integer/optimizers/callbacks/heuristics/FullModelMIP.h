#ifndef IDOL_FULL_MODEL_MIP_H
#define IDOL_FULL_MODEL_MIP_H

#include <algorithm>
#include <memory>
#include <optional>

#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallbackFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallback.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/nodes/DefaultNodeInfo.h"

namespace idol::Heuristics {
    template<class NodeInfoT = DefaultNodeInfo> class FullModelMIP;
}

/**
 * Searches the full original MIP for an incumbent once at the root. This is
 * an opt-in primal heuristic; its solver's bound and proof are not used by B&B.
 */
template<class NodeInfoT>
class idol::Heuristics::FullModelMIP : public BranchAndBoundCallbackFactory<NodeInfoT> {
    std::unique_ptr<OptimizerFactory> m_optimizer;
    std::optional<double> m_time_limit;

    class Strategy : public BranchAndBoundCallback<NodeInfoT> {
        std::unique_ptr<OptimizerFactory> m_optimizer;
        double m_time_limit;
        bool m_attempted = false;

        void initialize() override { m_attempted = false; }

        void operator()(CallbackEvent t_event) override {
            if (this->node().level() != 0) return;
            if (t_event != RootCheckpoint && t_event != InvalidSolution &&
                (t_event != PrunedSolution || this->node().info().reason() != Numerical)) return;

            const auto& original = this->original_model();
            if (m_attempted || original.get_n_solutions() > 0) return;
            if (original.optimizer().get_remaining_time() <= 0.) return;
            m_attempted = true;

            std::unique_ptr<Model> candidate(original.clone());
            candidate->use(*m_optimizer);
            auto& optimizer = candidate->optimizer();
            const double remaining = original.optimizer().get_remaining_time();
            if (remaining <= 0.) return;
            optimizer.set_param_time_limit(std::min({m_time_limit, remaining, optimizer.get_param_time_limit()}));
            candidate->optimize();

            if ((candidate->get_status() != Optimal && candidate->get_status() != Feasible) ||
                candidate->get_n_solutions() == 0) return;

            auto info = std::make_unique<NodeInfoT>();
            info->set_primal_solution(save_primal(*candidate));
            this->submit_heuristic_solution(info.release());
        }

    public:
        Strategy(const OptimizerFactory& t_optimizer, double t_time_limit)
            : m_optimizer(t_optimizer.clone()), m_time_limit(t_time_limit) {}
    };

public:
    FullModelMIP() = default;

    FullModelMIP(const OptimizerFactory& t_optimizer, double t_time_limit)
        : FullModelMIP() {
        with_optimizer(t_optimizer);
        with_time_limit(t_time_limit);
    }

    FullModelMIP(const FullModelMIP& t_other)
        : m_optimizer(t_other.m_optimizer ? t_other.m_optimizer->clone() : nullptr),
          m_time_limit(t_other.m_time_limit) {}

    FullModelMIP& with_optimizer(const OptimizerFactory& t_optimizer) {
        if (m_optimizer) throw Exception("A full-model MIP optimizer has already been given.");
        m_optimizer.reset(t_optimizer.clone());
        return *this;
    }

    FullModelMIP& with_time_limit(double t_time_limit) {
        if (m_time_limit) throw Exception("A full-model MIP time limit has already been given.");
        if (t_time_limit <= 0.) throw Exception("The full-model MIP time limit must be positive.");
        m_time_limit = t_time_limit;
        return *this;
    }

    BranchAndBoundCallback<NodeInfoT>* operator()() override {
        if (!m_optimizer) throw Exception("No full-model MIP optimizer was given; call with_optimizer().");
        if (!m_time_limit) throw Exception("No full-model MIP time limit was given; call with_time_limit().");
        return new Strategy(*m_optimizer, *m_time_limit);
    }

    BranchAndBoundCallbackFactory<NodeInfoT>* clone() const override {
        return new FullModelMIP(*this);
    }
};

#endif // IDOL_FULL_MODEL_MIP_H
