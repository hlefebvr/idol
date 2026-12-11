#include <catch2/catch_all.hpp>
#include <memory>

#include "idol/modeling.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/AdaptiveSmoothing.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/Neame.h"
#include "idol/mixed-integer/optimizers/dantzig-wolfe/stabilization/NoStabilization.h"

using namespace idol;

TEST_CASE("Adaptive Wentges updates the smoothing factor from the pricing subgradient", "[stabilization]") {
    Env env;
    Ctr row(env, LessOrEqual, 0.);

    DantzigWolfe::AdaptiveSmoothing factory;
    std::unique_ptr<DantzigWolfe::DualPriceSmoothingStabilization::Strategy> strategy(factory());
    strategy->initialize();

    DualPoint center;
    center.set(row, 0.);
    DualPoint master;
    master.set(row, 10.);

    CHECK(strategy->compute_smoothed_dual_solution(master).get(row) == Catch::Approx(10.));
    CHECK(strategy->last_result_equals_master_dual());

    strategy->update_stability_center(center);
    CHECK(strategy->compute_smoothed_dual_solution(master).get(row) == Catch::Approx(5.));
    CHECK_FALSE(strategy->last_result_equals_master_dual());

    DualPoint subgradient;
    subgradient.set(row, 1.);
    strategy->observe_pricing_subgradient(subgradient);
    CHECK(strategy->compute_smoothed_dual_solution(master).get(row) == Catch::Approx(4.5));

    subgradient.set(row, -1.);
    strategy->observe_pricing_subgradient(subgradient);
    CHECK(strategy->compute_smoothed_dual_solution(master).get(row) == Catch::Approx(5.5));

    for (unsigned int i = 0; i < 5; ++i) {
        strategy->observe_pricing_subgradient(subgradient);
        strategy->compute_smoothed_dual_solution(master);
    }
    CHECK(strategy->last_result_equals_master_dual());

    subgradient.set(row, 1.);
    strategy->observe_pricing_subgradient(subgradient);
    CHECK(strategy->compute_smoothed_dual_solution(master).get(row) == Catch::Approx(9.));

    strategy->initialize();
    strategy->compute_smoothed_dual_solution(master);
    strategy->update_stability_center(center);
    strategy->compute_smoothed_dual_solution(master);
    strategy->observe_pricing_subgradient(subgradient);
    strategy->compute_smoothed_dual_solution(master);
    REQUIRE(strategy->advance_after_mispricing());
    CHECK(strategy->compute_smoothed_dual_solution(master).get(row) == Catch::Approx(9.));
    REQUIRE(strategy->advance_after_mispricing());
    CHECK(strategy->compute_smoothed_dual_solution(master).get(row) == Catch::Approx(10.));
    CHECK(strategy->last_result_equals_master_dual());

    strategy->initialize();
    CHECK(strategy->compute_smoothed_dual_solution(master).get(row) == Catch::Approx(10.));
    CHECK(strategy->last_result_equals_master_dual());
}

TEST_CASE("Adaptive Neame smooths from the previous pricing dual", "[stabilization]") {
    Env env;
    Ctr row(env, LessOrEqual, 0.);

    DantzigWolfe::AdaptiveSmoothing factory(DantzigWolfe::Neame(.5));
    std::unique_ptr<DantzigWolfe::DualPriceSmoothingStabilization::Strategy> strategy(factory());
    strategy->initialize();

    DualPoint first;
    first.set(row, 10.);
    DualPoint second;
    second.set(row, 20.);
    DualPoint unused_center;
    unused_center.set(row, 0.);

    CHECK(strategy->compute_smoothed_dual_solution(first).get(row) == Catch::Approx(10.));
    strategy->update_stability_center(unused_center);
    CHECK(strategy->compute_smoothed_dual_solution(second).get(row) == Catch::Approx(15.));

    DualPoint subgradient;
    subgradient.set(row, 1.);
    strategy->observe_pricing_subgradient(subgradient);
    CHECK(strategy->compute_smoothed_dual_solution(second).get(row) == Catch::Approx(17.25));

    REQUIRE(strategy->advance_after_mispricing());
    CHECK(strategy->compute_smoothed_dual_solution(second).get(row) == Catch::Approx(19.725));
    REQUIRE(strategy->advance_after_mispricing());
    CHECK(strategy->compute_smoothed_dual_solution(second).get(row) == Catch::Approx(20.));
    CHECK(strategy->last_result_equals_master_dual());

    DantzigWolfe::AdaptiveSmoothing quarter(DantzigWolfe::Neame(.25));
    std::unique_ptr<DantzigWolfe::DualPriceSmoothingStabilization::Strategy> quarter_strategy(quarter());
    quarter_strategy->initialize();
    quarter_strategy->compute_smoothed_dual_solution(first);
    CHECK(quarter_strategy->compute_smoothed_dual_solution(second).get(row) == Catch::Approx(17.5));

    CHECK_THROWS(DantzigWolfe::AdaptiveSmoothing{DantzigWolfe::NoStabilization{}});
}
