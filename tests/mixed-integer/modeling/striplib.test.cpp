#include <catch2/catch_all.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "idol/modeling.h"
#include "idol/general/utils/Finally.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/DantzigWolfeDecomposition.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/SubProblem.h"
#include "idol/mixed-integer/optimizers/wrappers/GLPK/GLPK.h"

using namespace idol;

namespace {

Var variable_named(const Model& t_model, const std::string& t_name) {
    for (const auto& var : t_model.vars()) {
        if (var.name() == t_name) {
            return var;
        }
    }
    throw std::runtime_error("Variable not found.");
}

Ctr constraint_named(const Model& t_model, const std::string& t_name) {
    for (const auto& ctr : t_model.ctrs()) {
        if (ctr.name() == t_name) {
            return ctr;
        }
    }
    throw std::runtime_error("Constraint not found.");
}

}

TEST_CASE("Read a Striplib model and decomposition", "[striplib]") {
    Env env;
    auto [model, decomposition] = DantzigWolfe::read_from_striplib(
            env, "../../data/striplib/tiny.lp", "../../data/striplib/tiny.dec");

    REQUIRE(model.vars().size() == 4);
    REQUIRE(model.ctrs().size() == 3);
    CHECK(model.get_var_type(variable_named(model, "x_1")) == Binary);
    CHECK(model.get_var_lb(variable_named(model, "x_1")) == 0.);
    CHECK(model.get_var_ub(variable_named(model, "x_1")) == 1.);
    CHECK(model.get_var_obj(variable_named(model, "x_2")) == 2.);
    CHECK(model.get_ctr_type(constraint_named(model, "block_1")) == GreaterOrEqual);
    CHECK(model.get_ctr_rhs(constraint_named(model, "block_1")) == 1.);
    CHECK(model.get_mat_coeff(constraint_named(model, "block_1"), variable_named(model, "x_1")) == 1.);

    CHECK(constraint_named(model, "block_1").get(decomposition) == 0);
    CHECK(constraint_named(model, "block_2").get(decomposition) == 1);
    CHECK(constraint_named(model, "linking").get(decomposition) == MasterId);
    CHECK(variable_named(model, "x_1").get(decomposition) == 0);
    CHECK(variable_named(model, "x_2").get(decomposition) == 0);
    CHECK(variable_named(model, "x_3").get(decomposition) == 1);
    CHECK(variable_named(model, "x_4").get(decomposition) == 1);
}

TEST_CASE("Export a Striplib decomposition with inferred and explicit block counts", "[striplib]") {
    Env env;
    auto [model, decomposition] = DantzigWolfe::read_from_striplib(
            env, "../../data/striplib/tiny.lp", "../../data/striplib/tiny.dec");
    const auto path = std::filesystem::temp_directory_path() / "idol-striplib-export.dec";
    Finally cleanup([&] { std::filesystem::remove(path); });

    DantzigWolfe::write_decomposition(model, decomposition, path.string());
    auto round_trip = DantzigWolfe::read_decomposition(model, path.string());
    for (const auto& var : model.vars()) {
        CHECK(var.get(round_trip) == var.get(decomposition));
    }
    for (const auto& ctr : model.ctrs()) {
        CHECK(ctr.get(round_trip) == ctr.get(decomposition));
    }

    DantzigWolfe::write_decomposition(model, decomposition, path.string(), 3);
    std::ifstream file(path);
    std::ostringstream contents;
    contents << file.rdbuf();
    CHECK(contents.str().find("NBLOCKS\n3\n") != std::string::npos);
    CHECK_NOTHROW(DantzigWolfe::read_decomposition(model, path.string()));
    CHECK_THROWS(DantzigWolfe::write_decomposition(model, decomposition, path.string(), 1));

    Annotation<unsigned int> rows_only(env, "rows_only", MasterId);
    constraint_named(model, "block_1").set(rows_only, 0);
    constraint_named(model, "block_2").set(rows_only, 1);
    DantzigWolfe::write_decomposition(model, rows_only, path.string());
    auto inferred = DantzigWolfe::read_decomposition(model, path.string());
    CHECK(variable_named(model, "x_1").get(inferred) == 0);
    CHECK(variable_named(model, "x_3").get(inferred) == 1);
}

TEST_CASE("Export the original model and its Striplib decomposition", "[striplib]") {
    Env env;
    auto [model, decomposition] = DantzigWolfe::read_from_striplib(
            env, "../../data/striplib/tiny.lp", "../../data/striplib/tiny.dec");
    const auto directory = std::filesystem::temp_directory_path();
    const auto model_path = directory / "idol-striplib-export.lp";
    const auto dec_path = directory / "idol-striplib-export-pair.dec";
    Finally cleanup([&] {
        std::filesystem::remove(model_path);
        std::filesystem::remove(dec_path);
    });

    model.set_obj_const(5.);
    try {
        DantzigWolfe::write_to_striplib(model, decomposition, GLPK(), model_path.string(), dec_path.string());
        auto written = Model::read_from_file(env, model_path.string());
        CHECK(written.get_obj_expr().affine().constant() == 5.);
    } catch (const Exception& exception) {
        CHECK(std::string(exception.what()).find("did not preserve the original linear model") != std::string::npos);
    }
    model.set_obj_const(0.);
    model.use(DantzigWolfeDecomposition(decomposition)
                      .with_master_optimizer(GLPK::ContinuousRelaxation())
                      .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK())));
    model.optimize();

    DantzigWolfe::write_to_striplib(model, decomposition, GLPK(), model_path.string(), dec_path.string());
    CHECK(model.get_status() == Optimal);
    auto [imported, imported_decomposition] = DantzigWolfe::read_from_striplib(
            env, model_path.string(), dec_path.string());

    REQUIRE(imported.vars().size() == model.vars().size());
    REQUIRE(imported.ctrs().size() == model.ctrs().size());
    for (const auto& var : model.vars()) {
        const auto counterpart = variable_named(imported, var.name());
        CHECK(imported.get_var_lb(counterpart) == model.get_var_lb(var));
        CHECK(imported.get_var_ub(counterpart) == model.get_var_ub(var));
        CHECK(counterpart.get(imported_decomposition) == var.get(decomposition));
    }
    for (const auto& ctr : model.ctrs()) {
        const auto counterpart = constraint_named(imported, ctr.name());
        CHECK(counterpart.get(imported_decomposition) == ctr.get(decomposition));
    }
    CHECK(imported.get_obj_expr().affine().constant() == model.get_obj_expr().affine().constant());
}

TEST_CASE("Export rejects incompatible Striplib annotations", "[striplib]") {
    Env env;
    auto [model, decomposition] = DantzigWolfe::read_from_striplib(
            env, "../../data/striplib/tiny.lp", "../../data/striplib/tiny.dec");
    const auto path = (std::filesystem::temp_directory_path() / "idol-striplib-invalid.dec").string();
    Finally cleanup([&] { std::filesystem::remove(path); });

    variable_named(model, "x_1").set(decomposition, 1);
    CHECK_THROWS(DantzigWolfe::write_decomposition(model, decomposition, path));

    Env other_env;
    Annotation<unsigned int> other_decomposition(other_env, "other", MasterId);
    CHECK_THROWS(DantzigWolfe::write_decomposition(model, other_decomposition, path));
}

TEST_CASE("Solve a small imported Striplib decomposition", "[striplib]") {
    Env env;
    auto [direct, decomposition] = DantzigWolfe::read_from_striplib(
            env, "../../data/striplib/tiny.lp", "../../data/striplib/tiny.dec");
    auto decomposed = direct.copy();

    direct.use(GLPK());
    direct.optimize();

    decomposed.use(DantzigWolfeDecomposition(decomposition)
                           .with_master_optimizer(GLPK::ContinuousRelaxation())
                           .with_default_sub_problem_spec(DantzigWolfe::SubProblem().add_optimizer(GLPK())));
    decomposed.optimize();

    REQUIRE(direct.get_status() == Optimal);
    REQUIRE(decomposed.get_status() == Optimal);
    CHECK(direct.get_best_obj() == Catch::Approx(2.));
    CHECK(decomposed.get_best_obj() == Catch::Approx(direct.get_best_obj()));
}

TEST_CASE("Empty trailing block is accepted with a warning", "[striplib]") {
    // HF3 regression: a DEC file declaring NBLOCKS=3 but only populating
    // blocks 1 and 2 must not throw. The third block has no variables or
    // constraints; its PricingSetupVar provides the convexity row.
    Env env;
    auto model = Model::read_from_file(env, "../../data/striplib/tiny.lp");
    CHECK_NOTHROW(DantzigWolfe::read_decomposition(model, "../../data/striplib/empty-trailing-block.dec"));
}

TEST_CASE("DEC constraint name with trailing ;...; resolves to LP-truncated name", "[striplib]") {
    // HF1c regression: CPLEX's LP reader truncates row names at ';'. DEC names
    // like "block_1;1;" must still resolve to the stored "block_1".
    Env env;
    auto model = Model::read_from_file(env, "../../data/striplib/tiny.lp");
    auto decomposition = DantzigWolfe::read_decomposition(
            model, "../../data/striplib/semicolon-truncated-name.dec");
    CHECK(constraint_named(model, "block_1").get(decomposition) == 0);
    CHECK(constraint_named(model, "block_2").get(decomposition) == 1);
    CHECK(constraint_named(model, "linking").get(decomposition) == MasterId);
}

TEST_CASE("DEC constraint name with semicolon indices resolves to LP normalized name", "[striplib]") {
    Env env;
    auto model = Model::read_from_file(env, "../../data/striplib/tiny.lp");
    auto decomposition = DantzigWolfe::read_decomposition(
            model, "../../data/striplib/semicolon-normalized-name.dec");
    CHECK(constraint_named(model, "block_1").get(decomposition) == 0);
    CHECK(constraint_named(model, "block_2").get(decomposition) == 1);
    CHECK(constraint_named(model, "linking").get(decomposition) == MasterId);
}

TEST_CASE("Reject unsupported or invalid Striplib decompositions", "[striplib]") {
    Env env;
    auto model = Model::read_from_file(env, "../../data/striplib/tiny.lp");

    SECTION("presolved decomposition") {
        CHECK_THROWS_WITH(DantzigWolfe::read_decomposition(model, "../../data/striplib/presolved.dec"),
                          Catch::Matchers::ContainsSubstring("PRESOLVED decompositions are not supported"));
    }
    SECTION("explicit linking variable") {
        CHECK_THROWS_WITH(DantzigWolfe::read_decomposition(model, "../../data/striplib/linking-variable.dec"),
                          Catch::Matchers::ContainsSubstring("Linking variable \"x_1\""));
    }
    SECTION("inferred linking variable") {
        CHECK_THROWS_WITH(DantzigWolfe::read_decomposition(model, "../../data/striplib/inferred-linking-variable.dec"),
                          Catch::Matchers::ContainsSubstring("occurs in multiple blocks"));
    }
    SECTION("unassigned constraint") {
        CHECK_THROWS_WITH(DantzigWolfe::read_decomposition(model, "../../data/striplib/unassigned.dec"),
                          Catch::Matchers::ContainsSubstring("is unassigned and CONSDEFAULTMASTER is 0"));
    }
    SECTION("unknown constraint is tolerated with a warning") {
        // HF1d / HF1f: unknown DEC constraint names (naming-convention mismatch
        // between GCG and the LP reader, or synthetic names like boundsL(i))
        // must not hard-fail — they are now logged and skipped.
        CHECK_NOTHROW(DantzigWolfe::read_decomposition(model, "../../data/striplib/unknown-name.dec"));
    }
}
