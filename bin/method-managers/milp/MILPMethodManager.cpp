#include "idol/general/optimizers/OptimizerFactoryWithUniversalCallbacks.h"
#include "idol/mixed-integer/optimizers/callbacks/CallbackFactory.h"
#include <optional>
#include <algorithm>
//
// Created by Henri on 19/05/2026.
//
#include "MILPMethodManager.h"

#include "Cplex.h"
#include "GLPK.h"
#include "Gurobi.h"
#include "HiGHS.h"
#include "JuMP.h"
#include "SCIP.h"
#include "idol/general/utils/SilentMode.h"
#include "idol/mixed-integer/optimizers/wrappers/Cplex/Optimizers_Cplex.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/Optimizers_GLPK.h"
#include "idol/mixed-integer/optimizers/wrappers/Gurobi/Optimizers_Gurobi.h"
#include "idol/mixed-integer/optimizers/wrappers/HiGHS/Optimizers_HiGHS.h"
#include "idol/mixed-integer/optimizers/wrappers/JuMP/JuMP.h"
#include "idol/mixed-integer/optimizers/wrappers/JuMP/Optimizers_JuMP.h"
#include "idol/mixed-integer/optimizers/wrappers/SCIP/Optimizers_SCIP.h"

namespace {

// Universal callbacks are passed on to the selected solver, which must support them.
class SelectedSolver final : public idol::OptimizerFactory, public idol::OptimizerFactoryWithUniversalCallbacks {
    Arguments m_args;
    bool m_relax_integrality;
    SolverClass m_class;
    std::vector<std::shared_ptr<const idol::CallbackFactory>> m_callbacks;
    std::optional<bool> m_lazy_cut;
protected:
    idol::Optimizer* create(const idol::Model& t_model) const override {
        const bool nonlinear = t_model.qctrs().size() > 0 || t_model.get_obj_expr().has_quadratic();
        SolverClass category = m_class;
        if (category == SolverClass::Auto) {
            if (nonlinear) { category = SolverClass::NLP; }
            else if (m_relax_integrality) { category = SolverClass::LP; }
            else {
                category = t_model.sosctrs().size() == 0 ? SolverClass::LP : SolverClass::MILP;
                for (const auto& var : t_model.vars()) {
                    if (t_model.get_var_type(var) != idol::Continuous) {
                        category = SolverClass::MILP;
                        break;
                    }
                }
            }
        }
        if (category == SolverClass::LP && (nonlinear || t_model.sosctrs().size() > 0)) {
            throw idol::Exception("An LP solver was requested for a nonlinear or SOS model.");
        }
        if (category == SolverClass::MILP && nonlinear) {
            throw idol::Exception("A MILP solver was requested for a nonlinear model.");
        }
        const std::string& specialized = category == SolverClass::LP ? m_args.lp_solver
                                         : category == SolverClass::MILP ? m_args.milp_solver : m_args.nlp_solver;
        const std::string& name = specialized.empty() ? m_args.solver : specialized;
        MILPMethodManager manager(m_args);
        manager.set_problem(t_model, name);
        const auto& method = manager.get_method(name);
        std::cout << "-- Using " << (category == SolverClass::LP ? "LP" : category == SolverClass::MILP ? "MILP" : "NLP")
                  << " solver " << method.name() << ".\n";
        auto factory = method.get_optimizer_factory(manager, m_relax_integrality);
        if (!m_callbacks.empty() || m_lazy_cut.has_value()) {
            auto* with_callbacks = dynamic_cast<idol::OptimizerFactoryWithUniversalCallbacks*>(factory.get());
            if (!with_callbacks) {
                throw idol::Exception("The solver " + method.name() + " does not support universal callbacks.");
            }
            for (const auto& callback : m_callbacks) { with_callbacks->add_callback(*callback); }
            if (m_lazy_cut.has_value()) { with_callbacks->with_lazy_cut(*m_lazy_cut); }
        }
        return (*factory)(t_model);
    }
public:
    SelectedSolver(const Arguments& t_args, bool t_relax_integrality, SolverClass t_class)
        : m_args(t_args), m_relax_integrality(t_relax_integrality), m_class(t_class) {}
    idol::OptimizerFactory* clone() const override { return new SelectedSolver(*this); }
    SelectedSolver& add_callback(const idol::CallbackFactory& t_callback) override {
        m_callbacks.emplace_back(t_callback.clone());
        return *this;
    }
    SelectedSolver& with_lazy_cut(bool t_value) override {
        m_lazy_cut = t_value;
        return *this;
    }
};

}

MILPMethodManager::MILPMethodManager(const Arguments& t_args)
    : AbstractMethodManager<MILPMethod>(t_args) {

    add<MILPMethods::Gurobi>();
    add<MILPMethods::GLPK>();
    add<MILPMethods::HiGHS>();
    add<MILPMethods::Cplex>();
    add<MILPMethods::JuMP>();
    add<MILPMethods::SCIP>();

}

void MILPMethodManager::set_problem(const idol::Model& t_model) {

    m_model = &t_model;
    do_problem_analysis();

    m_problem_has_been_set = true;

    do_method_analysis(other_methods(), false);
}

void MILPMethodManager::set_problem(const idol::Model& t_model, const std::string& t_method) {

    m_model = &t_model;
    do_problem_analysis();

    m_problem_has_been_set = true;

    auto candidates = other_methods();
    if (!t_method.empty()) {
        std::erase_if(candidates, [&](const MILPMethod* t_candidate) { return t_candidate->name() != t_method; });
        do_method_analysis(candidates, false);
        return;
    }

    std::sort(candidates.begin(), candidates.end(), [](const MILPMethod* t_a, const MILPMethod* t_b) { return t_a->score() > t_b->score(); });
    for (auto* candidate : candidates) {
        do_method_analysis({ candidate }, false);
        if (candidate->is_applicable()) {
            return;
        }
    }
}

void MILPMethodManager::set_problem_spec(const MILPAnalysisResult& t_result) {

    m_analysis = t_result;

    m_problem_has_been_set = true;

    do_method_analysis(other_methods(), false);

}

void MILPMethodManager::set_optimizer(idol::Model& t_model) const {
    std::cout << "-- Applicable methods are [";
    bool is_first = true;
    for (const auto& method : applicable_methods()) {
        if (is_first) {
            is_first = false;
        } else {
            std::cout << ", ";
        }
        std::cout << method->name();
    }
    std::cout << "]\n";
    t_model.use(*get_sub_milp_optimizer(m_arguments));
}

std::unique_ptr<idol::OptimizerFactory>
MILPMethodManager::get_sub_milp_optimizer(const Arguments& t_args, bool t_relax_integrality,
                                           const MILPAnalysisResult& t_analysis, SolverClass t_class) {
    (void)t_analysis;
    return std::make_unique<SelectedSolver>(t_args, t_relax_integrality, t_class);
}

void MILPMethodManager::print_methods(const std::vector<MILPMethod*>& methods) const {
    return do_method_analysis(methods, true);
}

void MILPMethodManager::do_problem_analysis() {

    if (!m_model) {
        return;
    }

    for (const auto& var : m_model->vars()) {
        do_variable_analysis(m_analysis, *m_model, var);
    }

    m_analysis.has_quadratic_constraints = m_model->qctrs().size() > 0;
    m_analysis.has_sos_constraints = m_model->sosctrs().size() > 0;
    m_analysis.has_quadratic_objective_function = m_model->get_obj_expr().has_quadratic();

}

void MILPMethodManager::do_method_analysis(const std::vector<MILPMethod*>& methods, bool t_logs) const {

    idol::SilentMode silent_mode(!t_logs);

    for (const auto& method : methods) {
        std::cout << "\033[1m" << method->name() << "\033[0m\n";
        std::cout << "Description: " << method->description() << "\n";
        std::cout << "Required Assumptions:\n";
        bool is_applicable = false;
        bool is_first = true;
        for (const auto& condition : method->conditions()) {
            if (!is_first) { std::cout << " or," << std::endl; }
            is_first = false;
            bool condition_is_met = true;
            if (condition.requires_gurobi) {
                CHECK(
                    idol::Optimizers::Gurobi::is_available(),
                    "Requires Gurobi to be installed."
                );
            }
            if (condition.requires_glpk) {
                CHECK(
                    idol::Optimizers::GLPK::is_available(),
                    "Requires GLPK to be installed."
                );
            }
            if (condition.requires_highs) {
                CHECK(
                    idol::Optimizers::HiGHS::is_available(),
                    "Requires HiGHS to be installed."
                );
            }
            if (condition.requires_scip) {
                CHECK(
                    idol::Optimizers::SCIP::is_available(),
                    "Requires SCIP 10 or later to be installed."
                );
            }
            if (condition.requires_cplex) {
                CHECK(
                    idol::Optimizers::Cplex::is_available(),
                    "Requires Cplex to be installed."
                );
            }
            if (condition.requires_jump) {
                CHECK(
                    idol::Optimizers::JuMP::is_available(),
                    "Requires JuMP to be installed."
                )
            }
            if (condition.requires_no_sos_constraint) {
                CHECK(
                    !m_analysis.has_sos_constraints,
                    "Requires no SOS-type constraints."
                );
            }
            if (condition.requires_no_quadratic_constraint) {
                CHECK(
                    !m_analysis.has_quadratic_constraints,
                    "Requires no quadratic constraints."
                )
            }
            if (condition.requires_jump_optimizer) {
                CHECK(
                    !m_arguments.jump_optimizer.empty(),
                    "Requires a JuMP Optimizer to be specified with --jump-optimizer."
                )
            }
            if (condition.requires_no_quadratic_objective_function) {
                CHECK(
                    !m_analysis.has_quadratic_objective_function,
                    "Requires a linear objective function."
                )
            }
            is_applicable |= condition_is_met;
        }
        method->set_applicable(is_applicable);
        std::cout << "\n";
    }

}

