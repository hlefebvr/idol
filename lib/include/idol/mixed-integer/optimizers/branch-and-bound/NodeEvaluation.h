#ifndef IDOL_BRANCHANDBOUND_NODEEVALUATION_H
#define IDOL_BRANCHANDBOUND_NODEEVALUATION_H

#include <optional>
#include <cmath>
#include <algorithm>
#include "idol/mixed-integer/modeling/models/Model.h"

namespace idol {

enum class NodeEvaluation {
    Eager,
    OnSelection
};

struct NodeProbeResult {
    std::optional<double> certified_lower_bound;
    std::optional<double> selection_score;
    bool conclusive = false;
};

inline NodeProbeResult node_probe_result(const Model& t_relaxation) {
    NodeProbeResult result;
    const auto status = t_relaxation.get_status();
    const auto reason = t_relaxation.get_reason();

    if (status == Infeasible && reason == Proved) {
        result.certified_lower_bound = Inf;
        result.conclusive = true;
    } else if (((status == Optimal || status == Feasible) && reason != Numerical && reason != Cycling) ||
               (status == Unknown && (reason == IterLimit || reason == TimeLimit ||
                                      reason == ObjLimit || reason == MemoryLimit ||
                                      reason == NodeLimit || reason == SolutionLimit ||
                                      reason == Interrupted))) {
        const double bound = t_relaxation.get_best_bound();
        if (!is_inf(bound) && std::isfinite(bound)) {
            result.certified_lower_bound = bound;
            result.conclusive = status == Optimal;
        }
    }

    if ((status == Optimal || status == Feasible) && t_relaxation.get_n_solutions() > 0) {
        const double objective = t_relaxation.get_best_obj();
        if (!is_inf(objective) && std::isfinite(objective)) {
            result.selection_score = objective;
        }
    }

    return result;
}

template<class NodeInfoT>
void apply_node_probe_result(NodeInfoT& t_info, const NodeProbeResult& t_result) {
    if (t_result.certified_lower_bound) {
        if constexpr (requires { t_info.inherit_best_bound(0.); t_info.best_bound(); }) {
            t_info.inherit_best_bound(std::max(t_info.best_bound(), *t_result.certified_lower_bound));
        }
    }
    if (t_result.selection_score) {
        if constexpr (requires { t_info.set_selection_score(0.); }) {
            t_info.set_selection_score(*t_result.selection_score);
        }
    }
    if (t_result.conclusive) {
        if constexpr (requires { t_info.mark_conclusive_probe(); }) {
            t_info.mark_conclusive_probe();
        }
    }
}

}

#endif // IDOL_BRANCHANDBOUND_NODEEVALUATION_H
