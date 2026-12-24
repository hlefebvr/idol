#ifndef IDOL_ROUNDING_H
#define IDOL_ROUNDING_H

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "idol/mixed-integer/optimizers/callbacks/CallbackFactory.h"
#include "idol/mixed-integer/optimizers/callbacks/Callback.h"
#include "idol/mixed-integer/modeling/models/Model.h"

namespace idol::Heuristics {

/** Rounds integer variables, choosing each step by its effect on row violations. */
class Rounding : public CallbackFactory {
public:
    class Strategy : public Callback {
        static double violation(const Model& t_model, const Ctr& t_ctr, double t_activity,
                                double t_tolerance) {
            const double rhs = t_model.get_ctr_rhs(t_ctr);
            switch (t_model.get_ctr_type(t_ctr)) {
                case LessOrEqual: return std::max(0., t_activity - rhs - t_tolerance);
                case GreaterOrEqual: return std::max(0., rhs - t_activity - t_tolerance);
                case Equal: return std::max(0., std::abs(t_activity - rhs) - t_tolerance);
            }
            return 0.;
        }

        void operator()(CallbackEvent t_event) override {
            if (t_event != InvalidSolution) { return; }

            const auto& model = original_model();
            const auto point = primal_solution();
            const double tolerance = model.optimizer().get_tol_integer();

            // These inexpensive candidates help when all rows prefer one direction.
            for (unsigned int direction = 0; direction < 3; ++direction) {
                auto candidate = point;
                bool changed = false;
                for (const auto& var : model.vars()) {
                    if (model.get_var_type(var) == Continuous) { continue; }
                    const double value = point.get(var);
                    if (!std::isfinite(value) || is_integer(value, tolerance)) { continue; }
                    const double lower = std::ceil(model.get_var_lb(var));
                    const double upper = std::floor(model.get_var_ub(var));
                    if (lower > upper) { return; }

                    double rounded = direction == 0 ? std::round(value)
                                      : direction == 1 ? std::floor(value) : std::ceil(value);
                    rounded = std::clamp(rounded, lower, upper);
                    candidate.set(var, rounded);
                    changed = true;
                }
                if (changed) { submit_heuristic_solution(candidate); }
            }

            auto candidate = point;
            std::vector<Var> fractional;
            for (const auto& var : model.vars()) {
                if (model.get_var_type(var) != Continuous &&
                    !is_integer(point.get(var), tolerance)) { fractional.push_back(var); }
            }
            if (fractional.empty()) { return; }

            std::vector<double> activity(model.ctrs().size());
            double total_violation = 0.;
            const double feasibility_tolerance = model.optimizer().get_tol_feasibility();
            for (const auto& ctr : model.ctrs()) {
                const auto index = ctr.index(model);
                activity[index] = evaluate(model.get_ctr_row(ctr), candidate);
                total_violation += violation(model, ctr, activity[index], feasibility_tolerance);
            }

            while (!fractional.empty()) {
                std::optional<unsigned int> chosen_index;
                double chosen_value = 0.;
                double best_violation = Inf;
                double best_objective_change = Inf;

                for (unsigned int i = 0; i < fractional.size(); ++i) {
                    const auto& var = fractional[i];
                    const double current = candidate.get(var);
                    for (const double rounded : {std::floor(current), std::ceil(current)}) {
                        if (rounded < model.get_var_lb(var) || rounded > model.get_var_ub(var)) { continue; }
                        const double change = rounded - current;
                        double new_violation = total_violation;
                        for (const auto& [ctr, coefficient] : model.get_var_column(var)) {
                            const auto index = ctr.index(model);
                            new_violation -= violation(model, ctr, activity[index], feasibility_tolerance);
                            new_violation += violation(model, ctr, activity[index] + coefficient * change,
                                                       feasibility_tolerance);
                        }

                        const double objective_change = model.get_var_obj(var) * change;
                        if (new_violation < best_violation ||
                            (new_violation == best_violation &&
                             objective_change < best_objective_change)) {
                            chosen_index = i;
                            chosen_value = rounded;
                            best_violation = new_violation;
                            best_objective_change = objective_change;
                        }
                    }
                }

                if (!chosen_index) { return; }
                const auto var = fractional[*chosen_index];
                const double change = chosen_value - candidate.get(var);
                for (const auto& [ctr, coefficient] : model.get_var_column(var)) {
                    activity[ctr.index(model)] += coefficient * change;
                }
                candidate.set(var, chosen_value);
                fractional.erase(fractional.begin() + *chosen_index);
                total_violation = best_violation;
            }
            submit_heuristic_solution(candidate);
        }
    };

    Callback* operator()() override { return new Strategy(); }

    [[nodiscard]] CallbackFactory* clone() const override { return new Rounding(*this); }
};

}

#endif // IDOL_ROUNDING_H
