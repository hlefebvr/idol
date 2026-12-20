#include "ZeroOnePolytope.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <vector>

#ifdef IDOL_USE_CMR
#include <cmr/env.h>
#include <cmr/matrix.h>
#include <cmr/tu.h>
#endif

bool ZeroOnePolytope::has_binary_box(const idol::Model& t_uncertainty_set) {
    if (t_uncertainty_set.vars().size() == 0 || t_uncertainty_set.qctrs().size() != 0 ||
        t_uncertainty_set.sosctrs().size() != 0) {
        return false;
    }
    for (const auto& var : t_uncertainty_set.vars()) {
        const auto type = t_uncertainty_set.get_var_type(var);
        const double lb = t_uncertainty_set.get_var_lb(var), ub = t_uncertainty_set.get_var_ub(var);
        if (type != idol::Continuous && type != idol::Binary) { return false; }
        if ((lb != 0. && lb != 1.) || (ub != 0. && ub != 1.) || lb > ub) { return false; }
    }
    return true;
}

bool ZeroOnePolytope::has_safe_robust_structure(const idol::Model& t_model,
                                                const idol::Robust::Description& t_description,
                                                const idol::Bilevel::Description* t_stages) {
    if (!t_stages || !t_description.uncertain_obj().empty()) { return false; }
    bool has_second_stage = false;
    for (const auto& var : t_model.vars()) {
        if (!t_stages->is_upper(var)) {
            has_second_stage = true;
            if (t_model.get_var_type(var) != idol::Continuous) { return false; }
        }
    }
    if (!has_second_stage) { return false; }
    for (const auto& var : t_description.uncertainty_set().vars()) {
        if (t_model.has(var)) { return false; }
    }
    for (const auto& [ctr, coefficients] : t_description.uncertain_mat_coeffs()) {
        for (const auto& [var, uncertainty] : coefficients) {
            if (!t_stages->is_upper(var)) { return false; }
        }
    }
    return true;
}

ZeroOnePolytope::DetectionResult ZeroOnePolytope::detect(const idol::Model& t_uncertainty_set,
                                                          double t_time_limit) {
    if (!has_binary_box(t_uncertainty_set)) {
        return { false, "the uncertainty set needs linear constraints and explicit integral 0-1 bounds" };
    }

    idol::Map<idol::Var, std::size_t> columns;
    std::size_t n_columns = 0;
    for (const auto& var : t_uncertainty_set.vars()) { columns.emplace(var, n_columns++); }

    using Entry = std::pair<std::size_t, char>;
    std::vector<std::vector<Entry>> rows;
    std::size_t n_entries = 0;
    for (const auto& ctr : t_uncertainty_set.ctrs()) {
        const double rhs = t_uncertainty_set.get_ctr_rhs(ctr);
        if (idol::is_neg_inf(rhs) || idol::is_pos_inf(rhs) || rhs != std::round(rhs)) {
            return { false, "a constraint has a nonintegral or infinite right-hand side" };
        }
        std::vector<Entry> entries;
        for (const auto& [var, coefficient] : t_uncertainty_set.get_ctr_row(ctr)) {
            if (coefficient == 0.) { continue; }
            if (coefficient != -1. && coefficient != 1.) {
                return { false, "the constraint matrix has an entry outside {-1,0,1}" };
            }
            entries.emplace_back(columns.at(var), (char) coefficient);
        }
        std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        n_entries += entries.size();
        rows.push_back(std::move(entries));
    }

    // Appending integral variable bounds (rows of +/-I) preserves total unimodularity.
    if (rows.size() > INT_MAX || n_columns > INT_MAX || n_entries > INT_MAX) {
        return { false, "the constraint matrix exceeds CMR's size limits" };
    }

    if (rows.empty() || n_entries == 0) {
        return { true, "the constraint matrix is empty" };
    }

#ifndef IDOL_USE_CMR
    return { false, "CMR is not linked" };
#else
    struct Resources {
        CMR* env = nullptr;
        CMR_CHRMAT* matrix = nullptr;
        ~Resources() {
            if (matrix) { CMRchrmatFree(env, &matrix); }
            if (env) { CMRfreeEnvironment(&env); }
        }
    } resources;

    if (CMRcreateEnvironment(&resources.env) != CMR_OKAY) {
        return { false, "CMR could not create an environment" };
    }
    if (CMRchrmatCreate(resources.env, &resources.matrix, (int) rows.size(), (int) n_columns,
                        (int) n_entries) != CMR_OKAY) {
        return { false, "CMR could not allocate the constraint matrix" };
    }

    std::size_t index = 0;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        resources.matrix->rowSlice[r] = index;
        for (const auto& [column, value] : rows[r]) {
            resources.matrix->entryColumns[index] = column;
            resources.matrix->entryValues[index] = value;
            ++index;
        }
    }
    resources.matrix->rowSlice[rows.size()] = index;

    bool is_tu = false;
    const auto error = CMRtuTest(resources.env, resources.matrix, &is_tu, nullptr, nullptr, nullptr, nullptr,
                                t_time_limit);
    if (error == CMR_ERROR_TIMEOUT) { return { false, "CMR timed out" }; }
    if (error != CMR_OKAY) { return { false, "CMR failed with error " + std::to_string((int) error) }; }
    return { is_tu, is_tu ? "CMR certified total unimodularity" : "CMR found a non-TU matrix" };
#endif
}
