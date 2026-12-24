#ifndef IDOL_CL_CONFIGURED_ROBUST_ALGORITHM_H
#define IDOL_CL_CONFIGURED_ROBUST_ALGORITHM_H

#include "RobustMethodManager.h"
#include <span>
#include <string_view>

namespace RobustMethods {
    enum class UncertaintyKind { Any, Binary, Continuous, Integer };
    enum class SeparationType {
        KKT_NLP, KKT_SOS1, KKT_BigM, SD_NLP, SD_MILP, D_NLP, D_MILP,
        D_KKT_NLP, D_KKT_SOS1, D_KKT_BigM, D_SD_NLP, D_BEERS, BEERS,
        MibS, ALD, ALD_L, ALD_D, ALD_BigM, ALD_Direct, ALD_S_D,
        ALD_L_D, ALD_D_D, CVCCG
    };
    struct SeparationSpec {
        std::string_view name;
        SeparationType type;
        UncertaintyKind uncertainty;
        bool continuous_recourse = true;
        bool sos = false;
        bool nonlinear_constraints = false;
        bool nonlinear_objective = false;
    };

    std::span<const SeparationSpec> separations();
    const SeparationSpec& separation(std::string_view t_name);
    bool separation_requires(std::string_view t_names, UncertaintyKind t_kind);
    void print_separations(const RobustMethodManager& t_manager);

    class ComposedAlgorithm final : public RobustMethod {
        std::string m_name;
    public:
        explicit ComposedAlgorithm(std::string t_name) : m_name(std::move(t_name)) {}
        [[nodiscard]] unsigned score() const override { return 100; }
        [[nodiscard]] std::string name() const override { return m_name; }
        [[nodiscard]] std::string description() const override;
        std::vector<Conditions> conditions() override;
        void set_optimizer(idol::Model& t_model, const RobustMethodManager& t_manager) const override;
    };
    void configure_algorithm(idol::Model& t_model, const RobustMethodManager& t_manager);
}

#endif
