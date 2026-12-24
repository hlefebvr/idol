#include <algorithm>
//
// Created by Henri on 21/01/2026.
//
#include "idol/robust/optimizers/column-and-constraint-generation/separation/FeasibilitySeparation.h"
#include "idol/general/optimizers/NestedOptimizer.h"
#include "idol/bilevel/optimizers/BilevelOptimizerInterface.h"
#include "idol/bilevel/optimizers/PessimisticAsOptimistic/PessimisticAsOptimistic.h"
#include "idol/bilevel/optimizers/MinMaxDualize/MinMax_Dualize.h"
#include "idol/mixed-integer/modeling/models/KKT.h"
#include "idol/robust/optimizers/column-and-constraint-generation/Optimizers_ColumnAndConstraintGeneration.h"
#include "idol/mixed-integer/modeling/expressions/operations/operators.h"

idol::Robust::CCG::FeasibilitySeparation::FeasibilitySeparation(const FeasibilitySeparation& t_src)
    : Separation(t_src),
      m_bilevel_optimizer(t_src.m_bilevel_optimizer ? t_src.m_bilevel_optimizer->clone() : nullptr),
      m_with_integer_slack_variables(t_src.m_with_integer_slack_variables),
      m_with_slack_variable_bounding(t_src.m_with_slack_variable_bounding),
      m_lazy_certification(t_src.m_lazy_certification),
      m_intrinsic_dual_bounds(t_src.m_intrinsic_dual_bounds),
      m_violation_norm(t_src.m_violation_norm),
      m_elastic_linking_rows_only(t_src.m_elastic_linking_rows_only),
      m_rigid_row_dual_bounds(t_src.m_rigid_row_dual_bounds ? t_src.m_rigid_row_dual_bounds->clone() : nullptr) {

}

namespace {

    // The duals of the rows with a unit-cost slack, and of the rows bounding the slacks by the largest one, lie in
    // [-1, 1]; those of the rigid rows come from the user.
    class ElasticDualBounds : public idol::Reformulators::KKT::BoundProvider {
        std::function<bool(const idol::Ctr&)> m_is_rigid;
        std::unique_ptr<idol::Reformulators::KKT::BoundProvider> m_rigid;
    public:
        ElasticDualBounds(std::function<bool(const idol::Ctr&)> t_is_rigid,
                          const idol::Reformulators::KKT::BoundProvider* t_rigid)
            : m_is_rigid(std::move(t_is_rigid)), m_rigid(t_rigid ? t_rigid->clone() : nullptr) {}

        idol::Reformulators::KKT::BoundProvider& rigid(const idol::Ctr& t_ctr) {
            if (!m_rigid) {
                throw idol::Exception("No dual bound for row " + t_ctr.name() + ", which has no feasibility slack.");
            }
            return *m_rigid;
        }

        double get_ctr_dual_lb(const idol::Ctr& t_ctr) override { return m_is_rigid(t_ctr) ? rigid(t_ctr).get_ctr_dual_lb(t_ctr) : -1.; }
        double get_ctr_dual_ub(const idol::Ctr& t_ctr) override { return m_is_rigid(t_ctr) ? rigid(t_ctr).get_ctr_dual_ub(t_ctr) : 1.; }
        double get_ctr_slack_lb(const idol::Ctr& t_ctr) override { return m_is_rigid(t_ctr) ? rigid(t_ctr).get_ctr_slack_lb(t_ctr) : -1.; }
        double get_ctr_slack_ub(const idol::Ctr& t_ctr) override { return m_is_rigid(t_ctr) ? rigid(t_ctr).get_ctr_slack_ub(t_ctr) : 1.; }
        double get_var_lb_dual_ub(const idol::Var&) override { return 1.; }
        double get_var_ub_dual_lb(const idol::Var&) override { return -1.; }

        [[nodiscard]] BoundProvider* clone() const override { return new ElasticDualBounds(m_is_rigid, m_rigid.get()); }
    };

}

bool idol::Robust::CCG::FeasibilitySeparation::is_rigid(const Ctr &t_ctr) const {
    if (!m_elastic_linking_rows_only.value_or(false)) {
        return false;
    }
    const auto& formulation = get_formulation();
    return formulation.original_model().has(t_ctr) && !formulation.has_first_stage_variables(t_ctr);
}

idol::Robust::CCG::FeasibilitySeparation& idol::Robust::CCG::FeasibilitySeparation::with_elastic_linking_rows_only(bool t_value) {

    if (m_elastic_linking_rows_only) {
        throw Exception("The elastic rows have already been configured.");
    }

    m_elastic_linking_rows_only = t_value;

    return *this;
}

idol::Robust::CCG::FeasibilitySeparation& idol::Robust::CCG::FeasibilitySeparation::with_rigid_row_dual_bounds(const Reformulators::KKT::BoundProvider& t_bounds) {

    if (m_rigid_row_dual_bounds) {
        throw Exception("The dual bounds of the rigid rows have already been configured.");
    }

    m_rigid_row_dual_bounds.reset(t_bounds.clone());

    return *this;
}

idol::Robust::CCG::FeasibilitySeparation& idol::Robust::CCG::FeasibilitySeparation::with_bilevel_optimizer(const OptimizerFactory& t_optimizer) {

    if (m_bilevel_optimizer) {
        throw Exception("A bilevel optimizer has already been set.");
    }

    m_bilevel_optimizer.reset(t_optimizer.clone());

    if (!dynamic_cast<idol::Bilevel::OptimizerInterface*>(m_bilevel_optimizer.get())) {
        std::cout << "WARNING: the bilevel optimizer you have provided does not implement the bilevel interface. "
                     "We are assuming you know what you are doing. If this is not intended, "
                     "you most likely are doing something wrong."
        << std::endl;
    }

    return *this;
}

idol::Robust::CCG::FeasibilitySeparation& idol::Robust::CCG::FeasibilitySeparation::with_integer_slack_variables(bool t_value) {

    if (m_with_integer_slack_variables) {
        throw Exception("Integer slack setting has already been configured.");
    }

    m_with_integer_slack_variables = t_value;

    return *this;
}

idol::Robust::CCG::FeasibilitySeparation& idol::Robust::CCG::FeasibilitySeparation::with_bounds_on_slack_variables(bool t_value) {

    if (m_with_slack_variable_bounding) {
        throw Exception("Slack variable bounding setting has already been configured.");
    }

    m_with_slack_variable_bounding = t_value;

    return *this;
}

void idol::Robust::CCG::FeasibilitySeparation::operator()() {

    auto [model, description] = build_separation_problem();

    // Set optimizer
    std::unique_ptr<OptimizerFactory> backend(m_bilevel_optimizer->clone());
    backend->as<Bilevel::OptimizerInterface>().set_bilevel_description(description);
    if (m_intrinsic_dual_bounds) {
        auto* dual = dynamic_cast<Bilevel::MinMax::Dualize*>(backend.get());
        if (!dual) { throw Exception("Intrinsic feasibility dual bounds require MinMax::Dualize."); }
        if (m_elastic_linking_rows_only.value_or(false)) {
            dual->with_bound_provider(ElasticDualBounds([this](const Ctr& t_ctr) { return is_rigid(t_ctr); },
                                                        m_rigid_row_dual_bounds.get()));
        } else {
            dual->with_bound_provider(Reformulators::KKT::BoundProviderConstant(1.));
        }
    }
    model.use(*backend);

    // Set optimizer parameters
    const auto& parent = get_parent();
    auto& optimizer = model.optimizer();
    if (m_lazy_certification.value_or(false)) {
        // The separation minimizes minus the total slack; any value below -tolerance proves infeasibility.
        optimizer.set_param_best_obj_stop(-parent.get_tol_feasibility());
    }
    // Optimize
    parent.manage_sub_solver_tolerances(optimizer);
    with_nested_resource_limits(parent, optimizer, [&] { model.optimize(); });

    const auto status = model.get_status();
    const auto reason = model.get_reason();
    set_status(status, reason);

    if (status != Feasible && status != Optimal) {
        terminate();
        return;
    }

    // The separation minimizes minus the minimal total slack, with lower bound L and incumbent value U.
    //  - U < -tol: the incumbent scenario has a positive slack, which proves robust infeasibility.
    //  - L >= -tol: no scenario has a slack above the tolerance, which certifies robust feasibility.
    //  - Otherwise, the result is inconclusive: nothing is added and feasibility is not certified.
    const double tolerance = parent.get_tol_feasibility();

    if (model.get_n_solutions() > 0 && model.get_best_obj() < -tolerance) {
        auto scenario = save_primal(get_robust_description().uncertainty_set(), model);
        add_scenario(std::move(scenario));
        return;
    }

    if (model.get_best_bound() >= -tolerance) {
        set_status(Optimal, Proved);
        return;
    }

    set_status(Feasible, reason == Proved ? NotSpecified : reason);
}

idol::Robust::CCG::FeasibilitySeparation& idol::Robust::CCG::FeasibilitySeparation::with_lazy_certification(bool t_value) {

    if (m_lazy_certification) {
        throw Exception("Lazy certification has already been configured.");
    }

    m_lazy_certification = t_value;

    return *this;
}

idol::Robust::CCG::FeasibilitySeparation& idol::Robust::CCG::FeasibilitySeparation::with_violation_norm(ViolationNorm t_norm) {

    if (m_violation_norm) {
        throw Exception("Violation norm has already been configured.");
    }

    m_violation_norm = t_norm;

    return *this;
}

std::pair<idol::Model, idol::Bilevel::Description> idol::Robust::CCG::FeasibilitySeparation::build_separation_problem() {

    auto [result_model, result_description] = Separation::build_separation_problem();

    add_feasibility_slacks(result_model, result_description,
                           m_with_integer_slack_variables.value_or(false),
                           m_with_slack_variable_bounding.value_or(true),
                           m_violation_norm.value_or(ViolationNorm::L1),
                           [this](const Ctr& t_ctr) { return is_rigid(t_ctr); });

    return { std::move(result_model), std::move(result_description) };
}

void idol::Robust::CCG::FeasibilitySeparation::add_feasibility_slacks(
        Model& result_model, Bilevel::Description& result_description,
        bool t_integer_slacks, bool t_bound_slacks, ViolationNorm t_norm,
        const std::function<bool(const Ctr&)>& t_is_rigid) {

    result_model.set_obj_expr(0);
    const double slack_cost = t_norm == ViolationNorm::L1 ? -1 : 0;
    std::vector<Var> slacks;
    LinExpr<Ctr> largest_column; // with LInf, the inequality rows share the largest slack directly
    double largest_slack_ub = 0.;

    const auto add_slack = [&](const Ctr& t_ctr, double t_coeff, bool t_shared) {

        const double rhs = result_model.get_ctr_rhs(t_ctr);
        const auto& row = result_model.get_ctr_row(t_ctr);
        double slack_ub = Inf;
        double L = 0.;
        double U = 0.;
        if (t_bound_slacks) {
            for (const auto& [var, coeff] : row) {
                const double lb = result_model.get_var_lb(var);
                const double ub = result_model.get_var_ub(var);
                if (is_pos_inf(ub) || is_neg_inf(lb)) {
                    throw Exception("Variable " + var.name() + " has infinite bounds." );
                }
                if (coeff > 0) {
                    U += coeff * ub;
                    L += coeff * lb;
                } else {
                    U += coeff * lb;
                    L += coeff * ub;
                }
            }
            slack_ub = t_coeff < 0 ? std::max(0., U - rhs) : std::max(0., rhs - L);
        }

        largest_slack_ub = std::max(largest_slack_ub, slack_ub);
        if (t_shared) {
            largest_column += t_coeff * t_ctr;
            return;
        }

        LinExpr<Ctr> column = t_coeff * t_ctr;
        auto name = "__slack_" + t_ctr.name() + (t_coeff < 0 ? "_le" : "_ge");
        const auto type = t_integer_slacks ? Integer : Continuous;
        // With LInf, slack <= t, so only t needs the bound.
        const double ub = t_norm == ViolationNorm::L1 ? slack_ub : Inf;
        const auto slack = result_model.add_var(0, ub, type, slack_cost, std::move(column), std::move(name));
        result_description.make_lower_level(slack);
        slacks.emplace_back(slack);
    };

    for (const auto& ctr : result_model.ctrs()) {

        if (result_description.is_upper(ctr) || (t_is_rigid && t_is_rigid(ctr))) {
            continue;
        }

        const auto type = result_model.get_ctr_type(ctr);

        switch (type) {
        // With LInf, an inequality row is relaxed by t itself; an equality row by two slacks below t.
        case GreaterOrEqual: add_slack(ctr, 1, t_norm == ViolationNorm::LInf); break;
        case LessOrEqual: add_slack(ctr, -1, t_norm == ViolationNorm::LInf); break;
        case Equal: { add_slack(ctr, 1, false); add_slack(ctr, -1, false); } break;
        }

    }

    if (t_norm == ViolationNorm::LInf) {
        // min t  s.t.  slack <= t: the dual of t normalizes the duals of the rows by their l1 norm.
        const auto type = t_integer_slacks ? Integer : Continuous;
        const auto largest = result_model.add_var(0, largest_slack_ub, type, -1, std::move(largest_column), "__slack_largest");
        result_description.make_lower_level(largest);
        for (const auto& slack : slacks) {
            const auto ctr = result_model.add_ctr(slack - largest <= 0, "__slack_below_largest_" + slack.name());
            result_description.make_lower_level(ctr);
        }
    }

    result_description.set_lower_level_obj(-result_model.get_obj_expr());

}
