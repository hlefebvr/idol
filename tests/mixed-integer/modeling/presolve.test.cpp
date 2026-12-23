#include <catch2/catch_approx.hpp>
#include <catch2/catch_all.hpp>
#include <sstream>

#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/presolve/OneRowBoundTightening.h"
#include "idol/mixed-integer/optimizers/presolve/Presolve.h"
#include "idol/mixed-integer/optimizers/presolve/BoundRounding.h"
#include "idol/mixed-integer/optimizers/presolve/StandardScaling.h"
#include "idol/mixed-integer/optimizers/presolve/VariableFixing.h"
#include "idol/mixed-integer/optimizers/presolve/OptimalityBoundTightening.h"

using namespace idol;

namespace {
void run_one_row_bound_tightening(Model& t_model) {
    Presolvers::OneRowBoundTightening presolver;
    presolver.execute(t_model);
}

class CountingPresolver : public Presolvers::AbstractPresolver {
    std::shared_ptr<unsigned int> m_count;
    bool m_repeatable;
public:
    CountingPresolver(std::shared_ptr<unsigned int> t_count, bool t_repeatable)
        : m_count(std::move(t_count)), m_repeatable(t_repeatable) {}
    Presolvers::Status execute(Model&) override {
        ++*m_count;
        return *m_count == 1 ? Presolvers::Status::Modified : Presolvers::Status::Unchanged;
    }
    [[nodiscard]] bool is_repeatable() const override { return m_repeatable; }
    [[nodiscard]] AbstractPresolver* clone() const override { return new CountingPresolver(*this); }
};

class MetadataPresolver : public Presolvers::AbstractPresolver {
public:
    struct Info { int value = 0; };
    Presolvers::Status execute(Model& t_model) override {
        t_model.set_presolve_info<MetadataPresolver>(info_access(), std::make_shared<Info>(Info{ 42 }));
        return Presolvers::Status::Unchanged;
    }
    [[nodiscard]] AbstractPresolver* clone() const override { return new MetadataPresolver(*this); }
};

class AlwaysModifyingPresolver : public Presolvers::AbstractPresolver {
public:
    Presolvers::Status execute(Model&) override { return Presolvers::Status::Modified; }
    [[nodiscard]] AbstractPresolver* clone() const override { return new AlwaysModifyingPresolver(*this); }
};

class ShiftTransformation : public Presolvers::Transformation {
    Var m_var;
public:
    explicit ShiftTransformation(Var t_var) : m_var(t_var) {}
    void forward_primal(PrimalPoint& t_point) const override { t_point.set(m_var, t_point.get(m_var) + 1.); }
    void recover_primal(PrimalPoint& t_point) const override { t_point.set(m_var, t_point.get(m_var) - 1.); }
};

class ScaleTransformation : public Presolvers::Transformation {
    Var m_var;
public:
    explicit ScaleTransformation(Var t_var) : m_var(t_var) {}
    void forward_primal(PrimalPoint& t_point) const override { t_point.set(m_var, 2. * t_point.get(m_var)); }
    void recover_primal(PrimalPoint& t_point) const override { t_point.set(m_var, t_point.get(m_var) / 2.); }
};

template<class TransformationT>
class OneShotTransformationPresolver : public Presolvers::AbstractPresolver {
    Var m_var;
    std::unique_ptr<Presolvers::Transformation> m_transformation;
public:
    explicit OneShotTransformationPresolver(Var t_var) : m_var(t_var) {}
    OneShotTransformationPresolver(const OneShotTransformationPresolver& t_src) : m_var(t_src.m_var) {}
    Presolvers::Status execute(Model&) override {
        m_transformation = std::make_unique<TransformationT>(m_var);
        return Presolvers::Status::Modified;
    }
    bool is_repeatable() const override { return false; }
    std::unique_ptr<Presolvers::Transformation> take_transformation() override {
        return std::move(m_transformation);
    }
    AbstractPresolver* clone() const override { return new OneShotTransformationPresolver(*this); }
};
}

TEST_CASE("Model stores typed presolve information generically", "[basic][presolve]") {
    Env env;
    Model model(env);
    CHECK_FALSE(model.has_presolve_info<MetadataPresolver>());
    CHECK_THROWS(model.presolve_info<MetadataPresolver>());
    Presolve presolve;
    presolve.add(MetadataPresolver());
    presolve.execute(model);
    REQUIRE(model.has_presolve_info<MetadataPresolver>());
    CHECK(model.presolve_info<MetadataPresolver>().value == 42);
    auto copy = model.copy();
    CHECK(copy.presolve_info<MetadataPresolver>().value == 42);
    Model moved = std::move(copy);
    CHECK(moved.presolve_info<MetadataPresolver>().value == 42);
}

TEST_CASE("Standard scaling records factors and maps points and cuts", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 16., Continuous, 8.);
    const auto y = model.add_var(0., 10., Integer, 4.);
    const auto ctr = model.add_ctr(8. * x + 4. * y <= 32.);
    Presolve presolve;
    presolve.add(Presolvers::StandardScaling().with_column_scaling(true));
    REQUIRE(presolve.execute(model) == Presolvers::Status::Modified);
    const auto& info = model.presolve_info<Presolvers::StandardScaling>();
    CHECK(info.get_column_scale(x) != Catch::Approx(1.));
    CHECK(info.get_column_scale(y) == Catch::Approx(1.));
    CHECK(info.get_row_scale(ctr) != Catch::Approx(1.));

    PrimalPoint point;
    point.set(x, 8.);
    point.set(y, 2.);
    presolve.forward_primal(point);
    CHECK(point.get(x) == Catch::Approx(8. / info.get_column_scale(x)));
    presolve.recover_primal(point);
    CHECK(point.get(x) == Catch::Approx(8.));

    TempCtr cut = x + y <= 9.;
    presolve.forward_cut(cut);
    CHECK(cut.lhs().get(x) == Catch::Approx(info.get_column_scale(x)));
    CHECK(cut.lhs().get(y) == Catch::Approx(1.));
    CHECK(presolve.recover_reduced_cost(x, 3.) == Catch::Approx(3. / info.get_column_scale(x)));
    CHECK(presolve.recover_primal_ray(x, 3.) == Catch::Approx(3. * info.get_column_scale(x)));
    CHECK(presolve.recover_dual(ctr, 3.) == Catch::Approx(3. / info.get_row_scale(ctr)));
    CHECK(presolve.recover_farkas(ctr, 3.) == Catch::Approx(3. / info.get_row_scale(ctr)));
}

TEST_CASE("Standard scaling respects variable and row protection", "[basic][presolve]") {
    Env env;
    Annotation<bool> protected_vars(env, "protected_vars", false);
    Annotation<bool> protected_rows(env, "protected_rows", false);
    Model model(env);
    const auto x = model.add_var(0., 16., Continuous, 8.);
    const auto y = model.add_var(0., 16., Continuous, 8.);
    const auto protected_ctr = model.add_ctr(8. * y <= 16.);
    x.set(protected_vars, true);
    protected_ctr.set(protected_rows, true);
    Presolve presolve;
    presolve.add(Presolvers::StandardScaling()
                     .with_column_scaling(true)
                     .with_protected_variables(protected_vars)
                     .with_protected_constraints(protected_rows));
    presolve.execute(model);
    const auto& info = model.presolve_info<Presolvers::StandardScaling>();
    CHECK(info.get_column_scale(x) == Catch::Approx(1.));
    CHECK(info.get_column_scale(y) == Catch::Approx(1.));
    CHECK(info.get_row_scale(protected_ctr) == Catch::Approx(1.));
}

TEST_CASE("Standard scaling preserves constants sparsity and infinite bounds", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(-Inf, Inf, Continuous, 8.);
    const auto tiny_row = model.add_ctr(2e-8 * x <= 1e12);
    model.set_obj_const(7.);
    Presolve presolve;
    presolve.add(Presolvers::StandardScaling());
    presolve.execute(model);
    CHECK(model.presolve_info<Presolvers::StandardScaling>().get_column_scale(x) == Catch::Approx(1.));
    CHECK(model.get_mat_coeff(tiny_row, x) == Catch::Approx(2e-8));
    CHECK(model.get_var_lb(x) == -Inf);
    CHECK(model.get_var_ub(x) == Inf);
    CHECK(model.get_obj_expr().affine().constant() == Catch::Approx(7.));
}

TEST_CASE("Standard scaling information is cumulative and copy-on-write", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 8.);
    Presolvers::StandardScaling scaling;
    scaling.with_row_scaling(false).with_column_scaling(true);
    REQUIRE(scaling.execute(model) == Presolvers::Status::Modified);
    const double first_factor = model.presolve_info<Presolvers::StandardScaling>().get_column_scale(x);
    Model copy = model.copy();
    copy.set_var_obj(x, 8.);
    REQUIRE(scaling.execute(copy) == Presolvers::Status::Modified);
    CHECK(copy.presolve_info<Presolvers::StandardScaling>().get_column_scale(x)
          == Catch::Approx(first_factor * first_factor));
    CHECK(model.presolve_info<Presolvers::StandardScaling>().get_column_scale(x)
          == Catch::Approx(first_factor));
    const auto new_var = copy.add_var(0., 1., Continuous);
    CHECK(copy.presolve_info<Presolvers::StandardScaling>().get_column_scale(new_var) == Catch::Approx(1.));
}

TEST_CASE("Structural presolvers reject unsupported nonlinear structures explicitly", "[basic][presolve]") {
    Env env;
    SECTION("column scaling") {
        Model model(env);
        const auto x = model.add_var(0., 1., Continuous);
        model.set_obj_expr(x * x);
        Presolvers::StandardScaling scaling;
        scaling.with_column_scaling(true);
        CHECK_THROWS_WITH(scaling.execute(model),
                          "Column scaling does not support quadratic or SOS structures.");
    }
    SECTION("variable fixing") {
        Model model(env);
        const auto x = model.add_var(1., 1., Continuous);
        const auto y = model.add_var(0., 1., Continuous);
        model.add_sosctr(true, { x, y }, { 1., 2. });
        Presolvers::VariableFixing fixing;
        CHECK_THROWS_WITH(fixing.execute(model),
                          "Variable fixing does not support quadratic or SOS structures.");
    }
}

TEST_CASE("Variable fixing substitutes objective rows points and cuts", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto fixed = model.add_var(3., 3., Continuous, 5.);
    const auto x = model.add_var(0., 10., Continuous, 2.);
    const auto ctr = model.add_ctr(2. * fixed + x <= 10.);
    model.set_obj_const(7.);
    Presolve presolve;
    presolve.add(Presolvers::VariableFixing());
    REQUIRE(presolve.execute(model) == Presolvers::Status::Modified);
    CHECK_FALSE(model.has(fixed));
    CHECK(model.get_obj_expr().affine().constant() == Catch::Approx(22.));
    CHECK(model.get_ctr_rhs(ctr) == Catch::Approx(4.));

    PrimalPoint point;
    point.set(x, 1.);
    presolve.recover_primal(point);
    CHECK(point.get(fixed) == Catch::Approx(3.));
    point.set(fixed, 4.);
    CHECK_THROWS(presolve.forward_primal(point));

    TempCtr cut = fixed + x >= 5.;
    presolve.forward_cut(cut);
    CHECK_FALSE(cut.lhs().has_index(fixed));
    CHECK(cut.rhs() == Catch::Approx(2.));
    CHECK_THROWS(presolve.recover_reduced_cost(fixed, 0.));
    CHECK(presolve.recover_primal_ray(fixed, 7.) == Catch::Approx(0.));
}

TEST_CASE("Presolve distinguishes repeatable and one-shot presolvers", "[basic][presolve]") {
    Env env;
    Model model(env);

    SECTION("repeatable") {
        const auto count = std::make_shared<unsigned int>(0);
        Presolve presolve;
        presolve.add(CountingPresolver(count, true));
        CHECK(presolve.execute(model) == Presolvers::Status::Modified);
        CHECK(*count == 2);
    }

    SECTION("one-shot") {
        const auto count = std::make_shared<unsigned int>(0);
        Presolve presolve;
        presolve.add(CountingPresolver(count, false));
        CHECK(presolve.execute(model) == Presolvers::Status::Modified);
        CHECK(*count == 1);
    }
}

TEST_CASE("Presolve reports pass-limit and interruption separately from infeasibility", "[basic][presolve]") {
    Env env;
    Model model(env);
    Presolve limited(3);
    limited.add(AlwaysModifyingPresolver());
    CHECK(limited.execute(model) == Presolvers::Status::Modified);
    CHECK(limited.reached_pass_limit());

    Presolve interrupted;
    interrupted.add(AlwaysModifyingPresolver());
    CHECK(interrupted.execute(model, false, [] { return true; }) == Presolvers::Status::Interrupted);
    CHECK_FALSE(interrupted.reached_pass_limit());

    Model large_model(env);
    large_model.add_var(0., 1., Integer);
    Presolve interrupted_inside_presolver;
    interrupted_inside_presolver.add(Presolvers::BoundRounding());
    const auto calls = std::make_shared<unsigned int>(0);
    CHECK(interrupted_inside_presolver.execute(large_model, false, [calls] { return ++*calls >= 2; })
          == Presolvers::Status::Interrupted);
}

TEST_CASE("Presolve logging is opt-in", "[basic][presolve]") {
    Env env;
    Model model(env);
    Presolve presolve;
    presolve.add(Presolvers::BoundRounding());
    std::ostringstream output;
    auto* previous = std::cout.rdbuf(output.rdbuf());
    presolve.execute(model, false);
    std::cout.rdbuf(previous);
    CHECK(output.str().empty());

    output.str("");
    previous = std::cout.rdbuf(output.rdbuf());
    presolve.execute(model, true);
    std::cout.rdbuf(previous);
    CHECK(output.str().find("Presolve:") != std::string::npos);
}

TEST_CASE("Presolve replays actual transformation order in reverse for postsolve", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(-Inf, Inf, Continuous);
    Presolve presolve;
    presolve.add(OneShotTransformationPresolver<ShiftTransformation>(x));
    presolve.add(OneShotTransformationPresolver<ScaleTransformation>(x));
    presolve.execute(model);
    REQUIRE(presolve.history_size() == 2);
    PrimalPoint point;
    point.set(x, 10.);
    presolve.forward_primal(point);
    CHECK(point.get(x) == Catch::Approx(22.));
    presolve.recover_primal(point);
    CHECK(point.get(x) == Catch::Approx(10.));
}

TEST_CASE("Presolve rejects duplicate concrete presolver types", "[basic][presolve]") {
    const auto count = std::make_shared<unsigned int>(0);
    Presolve presolve;
    presolve.add(CountingPresolver(count, true));
    CHECK_THROWS_WITH(presolve.add(CountingPresolver(count, false)),
                      "A presolver of this concrete type has already been added.");
}

TEST_CASE("Bound rounding reports proven domain infeasibility", "[basic][presolve]") {
    Env env;
    Model model(env);
    model.add_var(0.2, 0.8, Integer);
    Presolve presolve;
    presolve.add(Presolvers::BoundRounding());
    CHECK(presolve.execute(model) == Presolvers::Status::Infeasible);
}

TEST_CASE("Presolve detects inconsistent bounds and empty infeasible rows", "[basic][presolve]") {
    Env env;
    SECTION("bounds") {
        Model model(env);
        model.add_var(2., 1., Continuous);
        Presolve presolve;
        presolve.add(Presolvers::BoundRounding());
        CHECK(presolve.execute(model) == Presolvers::Status::Infeasible);
    }
    SECTION("empty row") {
        Model model(env);
        model.add_ctr(LinExpr<Var>(), LessOrEqual, -1.);
        Presolve presolve;
        presolve.add(Presolvers::BoundRounding());
        CHECK(presolve.execute(model) == Presolvers::Status::Infeasible);
    }
}

TEST_CASE("Bound rounding preserves protected variables", "[basic][presolve]") {
    Env env;
    Annotation<bool> protection(env, "protection", false);
    Model model(env);
    const auto x = model.add_var(0., 2., Integer);
    model.set_var_lb(x, .2);
    model.set_var_ub(x, 1.8);
    x.set(protection, true);
    Presolvers::BoundRounding rounding;
    rounding.with_protected_variables(protection);
    CHECK(rounding.execute(model) == Presolvers::Status::Unchanged);
    CHECK(model.get_var_lb(x) == Catch::Approx(.2));
    CHECK(model.get_var_ub(x) == Catch::Approx(1.8));
}

TEST_CASE("One-row bound tightening handles a single-variable <= constraint", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous);
    model.add_ctr(x <= 5.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_ub(x) == Catch::Approx(5.));
}

TEST_CASE("One-row bound tightening negates a single-variable >= constraint", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous);
    model.add_ctr(x >= 5.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_lb(x) == Catch::Approx(5.));
}

TEST_CASE("One-row bound tightening processes both sides of an equality", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous);
    model.add_ctr(x == 5.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_lb(x) == Catch::Approx(5.));
    CHECK(model.get_var_ub(x) == Catch::Approx(5.));
}

TEST_CASE("One-row bound tightening handles a negative coefficient", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous);
    model.add_ctr(-x <= -4.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_lb(x) == Catch::Approx(4.));
}

TEST_CASE("One-row bound tightening uses other variable bounds for <=", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous);
    const auto y = model.add_var(2., 10., Continuous);
    model.add_ctr(x + 2 * y <= 8.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_ub(x) == Catch::Approx(4.));
    CHECK(model.get_var_ub(y) == Catch::Approx(4.));
}

TEST_CASE("One-row bound tightening negates a multi-variable >= row", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous);
    const auto y = model.add_var(0., 4., Continuous);
    model.add_ctr(x + 2 * y >= 12.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_lb(x) == Catch::Approx(4.));
    CHECK(model.get_var_lb(y) == Catch::Approx(1.));
}

TEST_CASE("One-row bound tightening isolates the only infinite contributor", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., Inf, Continuous);
    model.add_ctr(-x <= -4.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_lb(x) == Catch::Approx(4.));
}

TEST_CASE("One-row bound tightening does not cancel multiple infinite contributors", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., Inf, Continuous);
    const auto y = model.add_var(0., Inf, Continuous);
    model.add_ctr(-x - y <= -4.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_lb(x) == Catch::Approx(0.));
    CHECK(model.get_var_lb(y) == Catch::Approx(0.));
}

TEST_CASE("One-row bound tightening rounds integer bounds safely", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Integer);
    model.add_ctr(2. * x <= 5.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_ub(x) == Catch::Approx(2.));
}

TEST_CASE("One-row bound tightening respects its improvement tolerance", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous);
    model.add_ctr(x <= 9.999999);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_ub(x) == Catch::Approx(10.));
}

TEST_CASE("One-row bound tightening preserves an explicit feasible point", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous);
    const auto y = model.add_var(2., 10., Continuous);
    model.add_ctr(x + y <= 5.);
    run_one_row_bound_tightening(model);
    CHECK(model.get_var_ub(x) == Catch::Approx(3.));
    CHECK(model.get_var_lb(x) <= 3.);
    CHECK(model.get_var_lb(y) <= 2.);
    CHECK(model.get_var_ub(y) >= 2.);
}

namespace {
Presolvers::Status run_optimality_bound_tightening(Model& t_model, Presolvers::OptimalityBoundTightening t_presolver = {}) {
    auto status = Presolvers::Status::Unchanged;
    for (unsigned int round = 0; round < 100; ++round) {
        const auto round_status = t_presolver.execute(t_model);
        if (round_status != Presolvers::Status::Modified) { break; }
        status = round_status;
    }
    return status;
}

// The least value of the objective over the integer points of the box of the model that satisfy its rows.
double enumerate_minimum(const Model& t_model, const std::vector<Var>& t_vars, const LinExpr<Var>& t_objective) {
    double result = Inf;
    std::vector<double> point(t_vars.size());
    const auto visit = [&](const auto& t_self, unsigned int t_index) -> void {
        if (t_index == t_vars.size()) {
            for (const auto& ctr : t_model.ctrs()) {
                double activity = 0.;
                for (const auto& [var, coefficient] : t_model.get_ctr_row(ctr)) {
                    const auto it = std::find_if(t_vars.begin(), t_vars.end(), [&](const Var& t_var) { return t_var.id() == var.id(); });
                    activity += coefficient * point[it - t_vars.begin()];
                }
                const double rhs = t_model.get_ctr_rhs(ctr);
                const auto type = t_model.get_ctr_type(ctr);
                if ((type != LessOrEqual && activity < rhs - 1e-9) || (type != GreaterOrEqual && activity > rhs + 1e-9)) { return; }
            }
            double value = 0.;
            for (unsigned int i = 0; i < t_vars.size(); ++i) { value += t_objective.get(t_vars[i]) * point[i]; }
            result = std::min(result, value);
            return;
        }
        for (double value = t_model.get_var_lb(t_vars[t_index]); value <= t_model.get_var_ub(t_vars[t_index]) + 1e-9; value += 1.) {
            point[t_index] = value;
            t_self(t_self, t_index + 1);
        }
    };
    visit(visit, 0);
    return result;
}
}

TEST_CASE("Optimality bound tightening bounds a variable by the rows it relaxes", "[basic][presolve]") {
    // min x + 2 y s.t. x + y >= 5: an unmet demand y >= 0 is bounded by the demand.
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 1.);
    const auto y = model.add_var(0., Inf, Continuous, 2.);
    model.add_ctr(x + y >= 5.);
    CHECK(run_optimality_bound_tightening(model) == Presolvers::Status::Modified);
    CHECK(model.get_var_ub(y) == Catch::Approx(5.));
    CHECK(model.get_var_ub(x) == Catch::Approx(5.));
    CHECK(model.get_var_lb(x) == Catch::Approx(0.));
}

TEST_CASE("Optimality bound tightening takes the largest bound over the rows", "[basic][presolve]") {
    // y relaxes both rows, y >= 3 - x and y >= 5 + 2 z with x, z in [0, 1]: y <= max(3, 7).
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, 0.);
    const auto z = model.add_var(0., 1., Continuous, 0.);
    const auto y = model.add_var(0., Inf, Continuous, 1.);
    model.add_ctr(x + y >= 3.);
    model.add_ctr(-y + 2 * z <= -5.);
    run_optimality_bound_tightening(model, Presolvers::OptimalityBoundTightening().with_protected_variables([&](const Var& t_var) {
        return t_var.id() != y.id();
    }));
    CHECK(model.get_var_ub(y) == Catch::Approx(7.));
}

TEST_CASE("Optimality bound tightening leaves variables it cannot move", "[basic][presolve]") {
    Env env;
    SECTION("negative cost") {
        Model model(env);
        const auto y = model.add_var(0., Inf, Continuous, -1.);
        model.add_ctr(y >= 5.);
        CHECK(run_optimality_bound_tightening(model) == Presolvers::Status::Unchanged);
        CHECK(is_pos_inf(model.get_var_ub(y)));
    }
    SECTION("equation") {
        Model model(env);
        const auto x = model.add_var(0., Inf, Continuous, 0.);
        const auto y = model.add_var(0., Inf, Continuous, 1.);
        model.add_ctr(x + y == 5.);
        run_optimality_bound_tightening(model);
        CHECK(is_pos_inf(model.get_var_ub(x)));
        CHECK(is_pos_inf(model.get_var_ub(y)));
    }
    SECTION("a row tightened when the variable increases") {
        // y >= 5 - x, but also y <= 3 + x, which increasing y tightens.
        Model model(env);
        const auto x = model.add_var(0., Inf, Continuous, 0.);
        const auto y = model.add_var(0., Inf, Continuous, 1.);
        model.add_ctr(x + y >= 5.);
        model.add_ctr(y - x <= 3.);
        run_optimality_bound_tightening(model, Presolvers::OptimalityBoundTightening().with_protected_variables([&](const Var& t_var) {
            return t_var.id() != y.id();
        }));
        CHECK(is_pos_inf(model.get_var_ub(y)));
    }
    SECTION("unbounded other terms") {
        Model model(env);
        const auto x = model.add_var(-Inf, Inf, Continuous, 0.);
        const auto y = model.add_var(0., Inf, Continuous, 1.);
        model.add_ctr(x + y >= 5.);
        run_optimality_bound_tightening(model, Presolvers::OptimalityBoundTightening().with_protected_variables([&](const Var& t_var) {
            return t_var.id() != y.id();
        }));
        CHECK(is_pos_inf(model.get_var_ub(y)));
    }
    SECTION("no row nor lower bound") {
        Model model(env);
        const auto y = model.add_var(-Inf, Inf, Continuous, 0.);
        CHECK(run_optimality_bound_tightening(model) == Presolvers::Status::Unchanged);
        CHECK(is_neg_inf(model.get_var_lb(y)));
        CHECK(is_pos_inf(model.get_var_ub(y)));
    }
}

TEST_CASE("Optimality bound tightening fixes a variable without rows to its cheapest bound", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto y = model.add_var(2., 8., Continuous, 1.);
    const auto z = model.add_var(2., 8., Continuous, -1.);
    run_optimality_bound_tightening(model);
    CHECK(model.get_var_ub(y) == Catch::Approx(2.));
    CHECK(model.get_var_lb(z) == Catch::Approx(8.));
}

TEST_CASE("Optimality bound tightening deduces lower bounds symmetrically", "[basic][presolve]") {
    // min -y s.t. y + x <= 4 with x in [0, 10]: decreasing y relaxes the row, so that y >= 4 - 10 for some optimum,
    // although y has no finite lower bound.
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 0.);
    const auto y = model.add_var(-Inf, 10., Continuous, -1.);
    model.add_ctr(y + x <= 4.);
    run_optimality_bound_tightening(model, Presolvers::OptimalityBoundTightening().with_protected_variables([&](const Var& t_var) {
        return t_var.id() != y.id();
    }));
    CHECK(model.get_var_lb(y) == Catch::Approx(-6.));
    CHECK(model.get_var_ub(y) == Catch::Approx(10.));
}

TEST_CASE("Optimality bound tightening rounds the bounds of integer variables outwards", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous, 0.);
    const auto y = model.add_var(0., Inf, Integer, 1.);
    const auto z = model.add_var(-Inf, 0., Integer, -1.);
    model.add_ctr(2 * y + x >= 5.);
    model.add_ctr(2 * z + x <= -5.);
    run_optimality_bound_tightening(model, Presolvers::OptimalityBoundTightening().with_protected_variables([&](const Var& t_var) {
        return t_var.id() == x.id();
    }));
    CHECK(model.get_var_ub(y) == Catch::Approx(3.));
    CHECK(model.get_var_lb(z) == Catch::Approx(-3.));
}

TEST_CASE("Optimality bound tightening is valid for the whole cost range only", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 1.);
    const auto y = model.add_var(0., Inf, Continuous, 1.);
    model.add_ctr(x + y >= 5.);
    SECTION("a cost of y may be negative") {
        run_optimality_bound_tightening(model, Presolvers::OptimalityBoundTightening().with_cost_range(-1. * y, 1. * y + x));
        CHECK(is_pos_inf(model.get_var_ub(y)));
    }
    SECTION("all costs of y are nonnegative") {
        run_optimality_bound_tightening(model, Presolvers::OptimalityBoundTightening().with_cost_range(0. * y, 3. * y + x));
        CHECK(model.get_var_ub(y) == Catch::Approx(5.));
    }
}

TEST_CASE("Optimality bound tightening leaves protected variables unchanged", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 10., Continuous, 1.);
    const auto y = model.add_var(0., Inf, Continuous, 1.);
    model.add_ctr(x + y >= 5.);
    run_optimality_bound_tightening(model, Presolvers::OptimalityBoundTightening().with_protected_variables([&](const Var& t_var) {
        return t_var.id() == y.id();
    }));
    CHECK(is_pos_inf(model.get_var_ub(y)));
    CHECK(model.get_var_ub(x) == Catch::Approx(5.));
}

TEST_CASE("Optimality bound tightening keeps the optimal value of every objective of the range", "[basic][presolve]") {
    // Integer points of a small box, enumerated: the minimum of each objective of the range is unchanged.
    Env env;
    Model model(env);
    const auto a = model.add_var(0., 6., Integer, 0.);
    const auto b = model.add_var(0., 6., Integer, 0.);
    const auto c = model.add_var(-1., 6., Integer, 0.);
    model.add_ctr(a + b >= 3.);
    model.add_ctr(a + 2 * c >= 1.);
    model.add_ctr(b - c <= 4.);
    model.add_ctr(2 * b + c >= 2.);
    const std::vector<Var> vars { a, b, c };
    const LinExpr<Var> lower = 0. * a + 1. * b + 1. * c, upper = 2. * a + 3. * b + 2. * c;

    // a <= max(3 - 0, 1 + 2) and c <= max((1 - 0) / 2, -4 + 6, 2 - 0); b tightens b - c <= 4 when it increases.
    auto reduced = model.copy();
    run_optimality_bound_tightening(reduced, Presolvers::OptimalityBoundTightening().with_cost_range(lower, upper));
    CHECK(reduced.get_var_ub(a) == Catch::Approx(3.));
    CHECK(reduced.get_var_ub(b) == Catch::Approx(6.));
    CHECK(reduced.get_var_ub(c) == Catch::Approx(2.));

    for (const double ca : { 0., 1., 2. }) {
        for (const double cb : { 1., 2., 3. }) {
            for (const double cc : { 1., 1.5, 2. }) {
                const LinExpr<Var> objective = ca * a + cb * b + cc * c;
                CHECK(enumerate_minimum(reduced, vars, objective) == Catch::Approx(enumerate_minimum(model, vars, objective)));
            }
        }
    }
}

TEST_CASE("Optimality bound tightening rejects quadratic and SOS structures", "[basic][presolve]") {
    Env env;
    Model model(env);
    const auto x = model.add_var(0., 1., Continuous);
    model.set_obj_expr(x * x);
    Presolvers::OptimalityBoundTightening presolver;
    CHECK_THROWS_WITH(presolver.execute(model), "Optimality bound tightening does not support quadratic or SOS structures.");
}
