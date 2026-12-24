//
// Created by henri on 22.12.26.
//

#ifndef IDOL_ROBUST_KADAPTABILITY_INITIALSOLUTION_H
#define IDOL_ROBUST_KADAPTABILITY_INITIALSOLUTION_H

#include "ScenarioBranching.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallbackFactory.h"
#include "idol/mixed-integer/optimizers/branch-and-bound/callbacks/BranchAndBoundCallback.h"

namespace idol::Robust::KAdaptability {
    class InitialSolution;
}

/** Submits a given solution as the first incumbent of the branch-and-bound, when the root node is loaded. */
class idol::Robust::KAdaptability::InitialSolution : public BranchAndBoundCallbackFactory<NodeInfo> {
    PrimalPoint m_solution;

    class Strategy : public BranchAndBoundCallback<NodeInfo> {
        const PrimalPoint m_solution;
        bool m_submitted = false;
    protected:
        void initialize() override { m_submitted = false; }

        void operator()(CallbackEvent t_event) override {
            if (m_submitted || t_event != NodeLoaded) {
                return;
            }
            m_submitted = true;
            auto* info = new NodeInfo();
            info->set_primal_solution(m_solution);
            info->primal_solution().set_status(Feasible);
            this->submit_heuristic_solution(info);
        }
    public:
        explicit Strategy(PrimalPoint t_solution) : m_solution(std::move(t_solution)) {}
    };
public:
    explicit InitialSolution(PrimalPoint t_solution) : m_solution(std::move(t_solution)) {}

    BranchAndBoundCallback<NodeInfo>* operator()() override { return new Strategy(m_solution); }

    [[nodiscard]] BranchAndBoundCallbackFactory<NodeInfo>* clone() const override { return new InitialSolution(*this); }
};

#endif //IDOL_ROBUST_KADAPTABILITY_INITIALSOLUTION_H
