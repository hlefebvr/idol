//
// Created by henri on 20.06.24.
//

#include <filesystem>
#include "idol/bilevel/optimizers/wrappers/MibS/impl_MibSFromFile.h"
#include "idol/bilevel/modeling/write_to_file.h"
#include "idol/general/utils/Finally.h"
#include "idol/general/utils/SilentMode.h"
#include "idol/general/utils/uuid.h"

#ifdef IDOL_USE_MIBS
#include <AlpsKnowledgeBrokerSerial.h>
#include <MibSSolution.hpp>
#endif

idol::impl::MibSFromFile::MibSFromFile(const idol::Model &t_model,
                                       const idol::Bilevel::Description &t_description,
                                       std::string t_native_feasibility_checker,
                                       bool t_logs)
                                       : m_model(t_model),
                                         m_description(t_description),
                                         m_native_feasibility_checker(std::move(t_native_feasibility_checker)),
                                         m_logs(t_logs),
#ifdef IDOL_USE_MIBS
                                         m_mibs(new MibSModel())
#else
                                         m_mibs(nullptr)
#endif
{

}

idol::impl::MibSFromFile::~MibSFromFile() {
#ifdef IDOL_USE_MIBS
    auto* mibs = static_cast<MibSModel*>(m_mibs);
    delete mibs;
    m_mibs = nullptr;

    auto* broker = static_cast<AlpsKnowledgeBroker*>(m_broker);
    delete broker;
    m_broker = nullptr;

    auto* osi_solver = static_cast<OsiSolverInterface*>(m_osi_solver);
    delete osi_solver;
    m_osi_solver = nullptr;
#endif
}

void idol::impl::MibSFromFile::solve() {
#ifdef IDOL_USE_MIBS
    if (!m_variable_index_in_mps.empty()) {
        throw Exception("solve() has already been called.");
    }

    make_variable_index_in_mps();

    const std::string filename = idol::generate_uuid_v4() + "-bilevel";
    const std::string mps_filename = filename + ".mps";
    const std::string aux_filename = filename + ".aux";

    idol::Finally finally([&mps_filename, &aux_filename] {
        std::filesystem::remove(mps_filename.c_str());
        std::filesystem::remove(aux_filename.c_str());
    });

    Bilevel::write_to_file(m_model, m_description, filename);

    // Null-before-delete so that if the subsequent `new` throws, the
    // destructor does not try to delete a freed pointer.
    auto* old_osi_solver = static_cast<OsiSolverInterface*>(m_osi_solver);
    m_osi_solver = nullptr;
    delete old_osi_solver;
    m_osi_solver = new OsiClpSolverInterface();

    auto* osi_solver = static_cast<OsiSolverInterface*>(m_osi_solver);
    osi_solver->messageHandler()->setLogLevel(0);

    auto* mibs = static_cast<MibSModel*>(m_mibs);

    mibs->setSolver(osi_solver);

    const auto time_limit = std::to_string(m_model.optimizer().get_remaining_time());

    const int argc = 9;
    const char* argv[] = {"./mibs",
                     "-Alps_instance",
                     mps_filename.c_str(),
                     "-MibS_auxiliaryInfoFile",
                     aux_filename.c_str(),
                     "-Alps_timeLimit",
                     time_limit.data(),
                     "-feasCheckSolver",
                     m_native_feasibility_checker.c_str()
    };

    idol::SilentMode silent_mode(!m_logs);

    try {
        auto* broker = new AlpsKnowledgeBrokerSerial(argc, (char**) argv, *mibs, false);
        m_broker = broker;

        if (mibs->shouldInvokeSolver()) {
            broker->search(mibs);
        }

    } catch (const CoinError& t_error) {
        std::cerr << t_error.fileName() << ":" << t_error.lineNumber() << " " << t_error.className() << "::" << t_error.methodName() << " " << t_error.message() << std::endl;
        throw Exception("MibS thrown an exception: " + t_error.message() + ".");
    }
#endif
}


double idol::impl::MibSFromFile::get_var_primal(const idol::Var &t_var) const {
#ifdef IDOL_USE_MIBS
    const unsigned int index = m_variable_index_in_mps[m_model.get_var_index(t_var)];
    const auto* broker = static_cast<AlpsKnowledgeBroker*>(m_broker);
    const auto& solution = dynamic_cast<MibSSolution&>(*broker->getBestKnowledge(AlpsKnowledgeTypeSolution).first);
    return solution.getValues()[index];
#else
    throw Exception("idol was not linked with MibS");
#endif
}

double idol::impl::MibSFromFile::get_best_obj() const {
#ifdef IDOL_USE_MIBS
    const auto* broker = static_cast<AlpsKnowledgeBroker*>(m_broker);
    return m_model.get_obj_expr().affine().constant() + broker->getBestQuality();
#else
    throw Exception("idol was not linked with MibS");
#endif
}

idol::SolutionStatus idol::impl::MibSFromFile::get_status() const {
#ifdef IDOL_USE_MIBS
    const auto* broker = static_cast<AlpsKnowledgeBroker*>(m_broker);
    switch (broker->getSolStatus()) {
        case AlpsExitStatusUnknown: return Unknown;
        case AlpsExitStatusOptimal: return Optimal;
        case AlpsExitStatusFeasible: return Feasible;
        case AlpsExitStatusInfeasible: return Infeasible;
        case AlpsExitStatusFailed: return Unknown;
        case AlpsExitStatusUnbounded: return Unbounded;
        case AlpsExitStatusNodeLimit: [[fallthrough]];
        case AlpsExitStatusTimeLimit: [[fallthrough]];
        case AlpsExitStatusNoMemory: [[fallthrough]];
        case AlpsExitStatusSolLimit:
            return broker->getNumKnowledges(AlpsKnowledgeTypeSolution) > 0 ? Feasible : Unknown;
    }

    throw Exception("enum out of bounds.");
#else
    throw Exception("idol was not linked with MibS");
#endif
}

idol::SolutionReason idol::impl::MibSFromFile::get_reason() const {
#ifdef IDOL_USE_MIBS
    const auto* broker = static_cast<AlpsKnowledgeBroker*>(m_broker);
    switch (broker->getSolStatus()) {
        case AlpsExitStatusOptimal:
        case AlpsExitStatusUnbounded: [[fallthrough]];
        case AlpsExitStatusInfeasible: return Proved;
        case AlpsExitStatusFeasible: return NotSpecified;
        case AlpsExitStatusUnknown: [[fallthrough]];
        case AlpsExitStatusFailed: return NotSpecified;
        case AlpsExitStatusNodeLimit: return NodeLimit;
        case AlpsExitStatusTimeLimit: return TimeLimit;
        case AlpsExitStatusNoMemory: return MemoryLimit;
        case AlpsExitStatusSolLimit: return SolutionLimit;
    }

    throw Exception("enum out of bounds.");
#else
    throw Exception("idol was not linked with MibS");
#endif
}

double idol::impl::MibSFromFile::get_best_bound() const {
#ifdef IDOL_USE_MIBS
    if (get_status() == Optimal) {
        return get_best_obj();
    }
    const auto* broker = static_cast<AlpsKnowledgeBroker*>(m_broker);
    const auto *node = broker->getBestNode();
    if (node) {
        return node->getQuality();
    }
    return -Inf;
#else
    throw Exception("idol was not linked with MibS");
#endif
}

void idol::impl::MibSFromFile::make_variable_index_in_mps() {

    std::list<Var> integer_variables;

    m_variable_index_in_mps.resize(m_model.vars().size());

    unsigned int index = 0;
    for (const auto& var : m_model.vars()) {

        if (m_model.get_var_type(var) == Continuous) {
            m_variable_index_in_mps[m_model.get_var_index(var)] = index;
            ++index;
        } else {
            integer_variables.push_back(var);
        }

    }

    for (const auto& var : integer_variables) {
        m_variable_index_in_mps[m_model.get_var_index(var)] = index;
        ++index;
    }

}
