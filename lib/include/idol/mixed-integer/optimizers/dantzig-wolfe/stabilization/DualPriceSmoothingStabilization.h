//
// Created by henri on 31.10.23.
//

#ifndef IDOL_DUALPRICESMOOTHINGSTABILIZATION_H
#define IDOL_DUALPRICESMOOTHINGSTABILIZATION_H

#include "idol/general/utils/Point.h"
#include <optional>

namespace idol::DantzigWolfe {
    class DualPriceSmoothingStabilization;
}

class idol::DantzigWolfe::DualPriceSmoothingStabilization {
public:
    virtual ~DualPriceSmoothingStabilization() = default;

    class Strategy {
    public:
        virtual ~Strategy() = default;

        virtual void initialize() = 0;

        virtual void update_stability_center(const DualPoint& t_master_dual) = 0;

        virtual void set_smoothing_factor(double t_factor) {
            throw Exception("This smoothing strategy does not support an adaptive factor.");
        }

        [[nodiscard]] virtual std::optional<DualPoint> last_smoothing_center() const {
            return std::nullopt;
        }

        virtual void observe_pricing_subgradient(const DualPoint& t_subgradient) {}

        [[nodiscard]] virtual bool uses_pricing_subgradient() const { return false; }

        virtual bool advance_after_mispricing() { return false; }

        virtual void reset_mispricing() {}

        virtual DualPoint compute_smoothed_dual_solution(const DualPoint& t_master_dual) = 0;

        // Returns true iff the last call to compute_smoothed_dual_solution returned
        // the master dual unchanged. In that case, pricing with the smoothed dual
        // produces a valid Lagrangian bound (as if raw-dual pricing was performed).
        // Conservative default: assume the stabilisation does modify the dual.
        [[nodiscard]] virtual bool last_result_equals_master_dual() const { return false; }
    };

    virtual Strategy* operator()() const = 0;

    [[nodiscard]] virtual std::optional<double> initial_smoothing_factor() const {
        return std::nullopt;
    }

    [[nodiscard]] virtual DualPriceSmoothingStabilization* clone() const = 0;
};

#endif //IDOL_DUALPRICESMOOTHINGSTABILIZATION_H
