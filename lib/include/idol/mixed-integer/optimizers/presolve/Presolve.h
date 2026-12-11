//
// Created by Henri on 02/04/2026.
//

#ifndef IDOL_PRESOLVER_H
#define IDOL_PRESOLVER_H

#include "idol/mixed-integer/optimizers/presolve/AbstractPresolver.h"

#include <vector>
#include <memory>
#include <functional>

namespace idol {
    class Presolve;
    class Model;
}

class idol::Presolve {
    unsigned int m_n_max_passes = 200;
    bool m_reached_pass_limit = false;
    std::vector<std::unique_ptr<Presolvers::AbstractPresolver>> m_presolvers;
    std::vector<std::unique_ptr<Presolvers::Transformation>> m_history;
public:
    explicit Presolve(unsigned int t_max_passes = 200) : m_n_max_passes(t_max_passes) {
        if (t_max_passes == 0) throw Exception("The presolve pass limit must be positive.");
    }
    Presolvers::Status execute(Model& t_model,
                               bool t_logs = false,
                               const std::function<bool()>& t_is_interrupted = {});

    void add(const Presolvers::AbstractPresolver& t_presolver);
    [[nodiscard]] unsigned int size() const { return m_presolvers.size(); }
    [[nodiscard]] bool empty() const { return m_presolvers.empty(); }

    void recover_primal(PrimalPoint& t_point) const;
    void forward_primal(PrimalPoint& t_point) const;
    void forward_cut(TempCtr& t_cut) const;
    [[nodiscard]] bool eliminates(const Var& t_var) const;
    [[nodiscard]] double recover_reduced_cost(const Var& t_var, double t_value) const;
    [[nodiscard]] double recover_primal_ray(const Var& t_var, double t_value) const;
    [[nodiscard]] double recover_dual(const Ctr& t_ctr, double t_value) const;
    [[nodiscard]] double recover_farkas(const Ctr& t_ctr, double t_value) const;
    [[nodiscard]] unsigned int history_size() const { return m_history.size(); }
    [[nodiscard]] bool reached_pass_limit() const { return m_reached_pass_limit; }
    void clear_history() { m_history.clear(); }
};

#endif //IDOL_PRESOLVER_H
