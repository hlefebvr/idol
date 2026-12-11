#ifndef IDOL_ORIGINAL_MIP_H
#define IDOL_ORIGINAL_MIP_H

#include <algorithm>
#include <memory>
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallbackFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallback.h"

namespace idol::Heuristics {
    template<class NodeInfoT> class OriginalMIP;
}

/**
 * Searches the original model for a primal solution once at the root, after
 * a checkpoint, a fractional root solution, or a numerical root failure.
 * The supplied optimizer must support the original mixed-integer model;
 * its proof and bound are not used by B&B.
 */
template<class NodeInfoT>
class idol::Heuristics::OriginalMIP : public BranchAndBoundCallbackFactory<NodeInfoT> {
    std::unique_ptr<OptimizerFactory> m_optimizer;
    double m_time_limit;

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
            const double remaining = original.optimizer().get_remaining_time();
            if (remaining <= 0.) return;
            candidate->optimizer().set_param_time_limit(std::min(m_time_limit, remaining));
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
    OriginalMIP(const OptimizerFactory& t_optimizer, double t_time_limit)
        : m_optimizer(t_optimizer.clone()), m_time_limit(t_time_limit) {}

    OriginalMIP(const OriginalMIP& t_other)
        : m_optimizer(t_other.m_optimizer->clone()), m_time_limit(t_other.m_time_limit) {}

    BranchAndBoundCallback<NodeInfoT>* operator()() override {
        return new Strategy(*m_optimizer, m_time_limit);
    }

    BranchAndBoundCallbackFactory<NodeInfoT>* clone() const override {
        return new OriginalMIP(*this);
    }
};

#endif // IDOL_ORIGINAL_MIP_H
