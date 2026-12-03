#ifndef IDOL_ADAPTIVESMOOTHING_H
#define IDOL_ADAPTIVESMOOTHING_H

#include <algorithm>
#include <cmath>
#include <memory>
#include "DualPriceSmoothingStabilization.h"
#include "Wentges.h"

namespace idol::DantzigWolfe {
    class AdaptiveSmoothing;
}

/**
 * Adapts the factor of an existing smoothing strategy using the schedule of
 * Pessoa, Sadykov, Uchoa, and Vanderbeck, INFORMS Journal on Computing
 * 30(2):339-360 (2018). The wrapped strategy supplies the Neame or Wentges
 * stability-center rule.
 */
class idol::DantzigWolfe::AdaptiveSmoothing : public DualPriceSmoothingStabilization {
    std::unique_ptr<DualPriceSmoothingStabilization> m_smoothing;
    double m_initial_factor;

public:
    AdaptiveSmoothing() : AdaptiveSmoothing(Wentges(.5)) {}

    explicit AdaptiveSmoothing(const DualPriceSmoothingStabilization& t_smoothing)
        : m_smoothing(t_smoothing.clone()),
          m_initial_factor(t_smoothing.initial_smoothing_factor().value_or(-1.)) {
        if (!std::isfinite(m_initial_factor) || is_inf(m_initial_factor) ||
            m_initial_factor < 0. || m_initial_factor >= 1.) {
            throw Exception("Adaptive smoothing requires a Neame or Wentges factor in [0, 1).");
        }
    }

    AdaptiveSmoothing(const AdaptiveSmoothing& t_other)
        : m_smoothing(t_other.m_smoothing->clone()), m_initial_factor(t_other.m_initial_factor) {}

    class Strategy : public DualPriceSmoothingStabilization::Strategy {
        std::unique_ptr<DualPriceSmoothingStabilization::Strategy> m_smoothing;
        double m_initial_factor;
        double m_factor;
        double m_last_factor = 0.;
        double m_mispricing_initial_factor = 0.;
        unsigned int m_mispricing_step = 0;
        std::optional<DualPoint> m_last_center;
        std::optional<DualPoint> m_last_master_dual;

    public:
        Strategy(DualPriceSmoothingStabilization::Strategy* t_smoothing, double t_initial_factor)
            : m_smoothing(t_smoothing), m_initial_factor(t_initial_factor), m_factor(t_initial_factor) {}

        void initialize() override {
            m_smoothing->initialize();
            m_factor = m_initial_factor;
            m_last_factor = 0.;
            m_mispricing_initial_factor = 0.;
            m_mispricing_step = 0;
            m_last_center.reset();
            m_last_master_dual.reset();
        }

        void update_stability_center(const DualPoint& t_master_dual) override {
            m_smoothing->update_stability_center(t_master_dual);
            m_mispricing_step = 0;
        }

        DualPoint compute_smoothed_dual_solution(const DualPoint& t_master_dual) override {
            m_last_factor = m_mispricing_step == 0
                            ? m_factor
                            : std::max(0., 1. - m_mispricing_step * (1. - m_mispricing_initial_factor));
            m_smoothing->set_smoothing_factor(m_last_factor);
            auto result = m_smoothing->compute_smoothed_dual_solution(t_master_dual);
            m_last_center = m_smoothing->last_smoothing_center();
            m_last_master_dual = t_master_dual;
            return result;
        }

        void observe_pricing_subgradient(const DualPoint& t_subgradient) override {
            if (!m_last_center || !m_last_master_dual) { return; }

            double ascent = 0.;
            for (const auto& [ctr, value] : t_subgradient) {
                ascent += value * (m_last_master_dual->get(ctr) - m_last_center->get(ctr));
            }
            if (!std::isfinite(ascent) || is_inf(ascent)) { return; }

            m_factor = ascent > 0. ? std::min(std::nextafter(1., 0.), m_factor + .1 * (1. - m_factor))
                                   : std::max(0., m_factor - .1);
            m_mispricing_step = 0;
        }

        [[nodiscard]] bool uses_pricing_subgradient() const override { return true; }

        bool advance_after_mispricing() override {
            if (!m_last_center || m_smoothing->last_result_equals_master_dual()) { return false; }
            if (m_mispricing_step == 0) {
                m_mispricing_initial_factor = m_last_factor;
                m_mispricing_step = 2;
            } else {
                ++m_mispricing_step;
            }
            return true;
        }

        void reset_mispricing() override { m_mispricing_step = 0; }

        [[nodiscard]] bool last_result_equals_master_dual() const override {
            return m_smoothing->last_result_equals_master_dual();
        }
    };

    Strategy* operator()() const override { return new Strategy((*m_smoothing)(), m_initial_factor); }

    DualPriceSmoothingStabilization* clone() const override { return new AdaptiveSmoothing(*this); }
};

#endif // IDOL_ADAPTIVESMOOTHING_H
