#include "idol/mixed-integer/modeling/write_to_striplib.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "idol/general/optimizers/OptimizerFactory.h"
#include "idol/general/utils/exceptions/Exception.h"
#include "idol/general/numericals.h"
#include "idol/mixed-integer/modeling/objects/Env.h"
#include "idol/mixed-integer/modeling/objects/Versions.h"

namespace {

void check_name(const std::string& t_name, std::unordered_set<std::string>& t_seen) {
    if (t_name.empty() || t_name.find('\\') != std::string::npos ||
        std::any_of(t_name.begin(), t_name.end(), [](unsigned char t_char) { return std::isspace(t_char); })) {
        throw idol::Exception("A decomposition object name is empty or contains whitespace or a backslash.");
    }

    std::string keyword = t_name;
    std::transform(keyword.begin(), keyword.end(), keyword.begin(),
                   [](unsigned char t_char) { return static_cast<char>(std::toupper(t_char)); });
    static const std::unordered_set<std::string> reserved = {
        "PRESOLVED", "NBLOCKS", "CONSDEFAULTMASTER", "BLOCK", "BLOCKCONS", "BLOCKCONSS",
        "BLOCKVAR", "BLOCKVARS", "MASTERCONS", "MASTERCONSS", "MASTERVAR", "MASTERVARS",
        "STATICVAR", "STATICVARS", "LINKINGVAR", "LINKINGVARS"
    };
    if (reserved.contains(keyword) || !t_seen.insert(t_name).second) {
        throw idol::Exception("A decomposition object name is reserved or duplicated: \"" + t_name + "\".");
    }
}

std::string serialize_decomposition(const idol::Model& t_model,
                                    const idol::Annotation<unsigned int>& t_decomposition,
                                    std::optional<unsigned int> t_n_blocks) {
    if (&t_model.env() != &t_decomposition.env()) {
        throw idol::Exception("The decomposition annotation belongs to a different environment.");
    }
    if (t_model.get_obj_expr().has_quadratic() || t_model.qctrs().size() != 0 || t_model.sosctrs().size() != 0) {
        throw idol::Exception("Striplib decompositions are supported only for linear models.");
    }

    std::unordered_set<std::string> variable_names;
    std::unordered_set<std::string> constraint_names;
    std::optional<unsigned int> largest_block;
    const auto observe_block = [&](unsigned int t_block) {
        if (t_block != idol::MasterId) {
            largest_block = std::max(largest_block.value_or(0), t_block);
        }
    };

    for (const auto& var : t_model.vars()) {
        check_name(var.name(), variable_names);
        observe_block(var.get(t_decomposition));
    }
    for (const auto& ctr : t_model.ctrs()) {
        check_name(ctr.name(), constraint_names);
        observe_block(ctr.get(t_decomposition));
    }

    if (!largest_block && !t_n_blocks) {
        throw idol::Exception("Cannot infer the number of blocks from a master-only decomposition.");
    }
    const unsigned int n_blocks = t_n_blocks ? *t_n_blocks : *largest_block + 1;
    if (n_blocks == 0 || (largest_block && *largest_block >= n_blocks)) {
        throw idol::Exception("The declared number of blocks does not cover the decomposition.");
    }

    std::vector<unsigned int> variable_blocks;
    variable_blocks.reserve(t_model.vars().size());
    for (const auto& var : t_model.vars()) {
        variable_blocks.push_back(var.get(t_decomposition));
    }
    for (const auto& ctr : t_model.ctrs()) {
        const unsigned int block = ctr.get(t_decomposition);
        if (block == idol::MasterId) { continue; }
        for (const auto& [var, coefficient] : t_model.get_ctr_row(ctr)) {
            (void) coefficient;
            auto& assigned = variable_blocks.at(t_model.get_var_index(var));
            if (assigned != idol::MasterId && assigned != block) {
                throw idol::Exception("A variable belongs to incompatible decomposition blocks: \"" + var.name() + "\".");
            }
            assigned = block;
        }
    }

    std::vector<std::vector<std::string>> block_variables(n_blocks);
    std::vector<std::vector<std::string>> block_constraints(n_blocks);
    std::vector<std::string> master_variables;
    std::vector<std::string> master_constraints;
    for (const auto& var : t_model.vars()) {
        const unsigned int block = variable_blocks[t_model.get_var_index(var)];
        if (block == idol::MasterId) { master_variables.push_back(var.name()); }
        else { block_variables[block].push_back(var.name()); }
    }
    for (const auto& ctr : t_model.ctrs()) {
        const unsigned int block = ctr.get(t_decomposition);
        if (block == idol::MasterId) { master_constraints.push_back(ctr.name()); }
        else { block_constraints[block].push_back(ctr.name()); }
    }

    std::ostringstream result;
    result << "PRESOLVED\n0\nNBLOCKS\n" << n_blocks << "\nCONSDEFAULTMASTER\n0\n";
    for (unsigned int block = 0; block < n_blocks; ++block) {
        result << "BLOCKCONSS " << block + 1 << '\n';
        for (const auto& name : block_constraints[block]) { result << name << '\n'; }
        result << "BLOCKVARS " << block + 1 << '\n';
        for (const auto& name : block_variables[block]) { result << name << '\n'; }
    }
    result << "MASTERCONSS\n";
    for (const auto& name : master_constraints) { result << name << '\n'; }
    result << "MASTERVARS\n";
    for (const auto& name : master_variables) { result << name << '\n'; }
    return result.str();
}

void write_file(const std::string& t_path, const std::string& t_contents) {
    std::ofstream file(t_path);
    if (!file) {
        throw idol::Exception("Could not open decomposition file \"" + t_path + "\".");
    }
    file << t_contents;
    file.close();
    if (!file) {
        throw idol::Exception("Could not write decomposition file \"" + t_path + "\".");
    }
}

bool same_number(double t_left, double t_right, double t_tolerance) {
    if (idol::is_pos_inf(t_left) || idol::is_pos_inf(t_right)) {
        return idol::is_pos_inf(t_left) && idol::is_pos_inf(t_right);
    }
    if (idol::is_neg_inf(t_left) || idol::is_neg_inf(t_right)) {
        return idol::is_neg_inf(t_left) && idol::is_neg_inf(t_right);
    }
    return idol::equals(t_left, t_right, t_tolerance);
}

void verify_written_model(const idol::Model& t_original, const std::string& t_model_file) {
    auto written = idol::Model::read_from_file(t_original.env(), t_model_file);
    const double tolerance = t_original.env().get_tol_feasibility();
    const auto fail = [] {
        throw idol::Exception("The model writer did not preserve the original linear model.");
    };

    if (written.get_obj_expr().has_quadratic() || written.qctrs().size() != 0 || written.sosctrs().size() != 0 ||
        written.vars().size() != t_original.vars().size() ||
        written.ctrs().size() != t_original.ctrs().size() ||
        !same_number(written.get_obj_expr().affine().constant(),
                     t_original.get_obj_expr().affine().constant(), tolerance)) {
        fail();
    }

    std::unordered_map<std::string, idol::Var> variables;
    for (const auto& var : written.vars()) { variables.emplace(var.name(), var); }
    std::unordered_map<std::string, idol::Var> original_variables;
    for (const auto& var : t_original.vars()) {
        original_variables.emplace(var.name(), var);
        const auto it = variables.find(var.name());
        if (it == variables.end() || written.get_var_type(it->second) != t_original.get_var_type(var) ||
            !same_number(written.get_var_lb(it->second), t_original.get_var_lb(var), tolerance) ||
            !same_number(written.get_var_ub(it->second), t_original.get_var_ub(var), tolerance) ||
            !same_number(written.get_var_obj(it->second), t_original.get_var_obj(var), tolerance)) {
            fail();
        }
    }

    std::unordered_map<std::string, idol::Ctr> constraints;
    for (const auto& ctr : written.ctrs()) { constraints.emplace(ctr.name(), ctr); }
    for (const auto& ctr : t_original.ctrs()) {
        const auto it = constraints.find(ctr.name());
        if (it == constraints.end() || written.get_ctr_type(it->second) != t_original.get_ctr_type(ctr) ||
            !same_number(written.get_ctr_rhs(it->second), t_original.get_ctr_rhs(ctr), tolerance)) {
            fail();
        }
        for (const auto& [var, coefficient] : t_original.get_ctr_row(ctr)) {
            if (!same_number(written.get_mat_coeff(it->second, variables.at(var.name())),
                             coefficient, tolerance)) {
                fail();
            }
        }
        for (const auto& [var, coefficient] : written.get_ctr_row(it->second)) {
            if (!same_number(coefficient,
                             t_original.get_mat_coeff(ctr, original_variables.at(var.name())), tolerance)) {
                fail();
            }
        }
    }
}

}

void idol::DantzigWolfe::write_decomposition(const Model& t_model,
                                             const Annotation<unsigned int>& t_decomposition,
                                             const std::string& t_decomposition_file,
                                             std::optional<unsigned int> t_n_blocks) {
    write_file(t_decomposition_file, serialize_decomposition(t_model, t_decomposition, t_n_blocks));
}

void idol::DantzigWolfe::write_to_striplib(const Model& t_model,
                                           const Annotation<unsigned int>& t_decomposition,
                                           const OptimizerFactory& t_model_writer,
                                           const std::string& t_model_file,
                                           const std::string& t_decomposition_file,
                                           std::optional<unsigned int> t_n_blocks) {
    if (t_model_file == t_decomposition_file) {
        throw Exception("The model and decomposition files must have different paths.");
    }
    const auto decomposition = serialize_decomposition(t_model, t_decomposition, t_n_blocks);
    auto model = t_model.copy();
    model.unuse();
    model.use(t_model_writer);
    model.write(t_model_file);
    verify_written_model(t_model, t_model_file);
    write_file(t_decomposition_file, decomposition);
}
