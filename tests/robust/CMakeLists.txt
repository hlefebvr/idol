add_executable(test_robust_ccg ccg.cpp)
target_link_libraries(test_robust_ccg PRIVATE idol Catch2::Catch2WithMain)
add_test(NAME robust.ccg COMMAND test_robust_ccg)
set_tests_properties(robust.ccg PROPERTIES LABELS "robust;CCG;GLPK;free-solver" TIMEOUT 60)

add_executable(test_robust_ccg_inexact_master ccg-inexact-master.cpp)
target_link_libraries(test_robust_ccg_inexact_master PRIVATE idol Catch2::Catch2WithMain)
add_test(NAME robust.ccg.inexact-master COMMAND test_robust_ccg_inexact_master)
set_tests_properties(robust.ccg.inexact-master PROPERTIES LABELS "robust;CCG;GLPK;free-solver" TIMEOUT 120)

# Objective uncertainty with a binary recourse: branch-and-price on the convexified recourse (GLPK).
add_executable(test_robust_convexification convexification.cpp)
target_link_libraries(test_robust_convexification PRIVATE idol Catch2::Catch2WithMain)
add_test(NAME robust.convexification COMMAND test_robust_convexification)
set_tests_properties(robust.convexification PROPERTIES LABELS "robust;GLPK;free-solver" TIMEOUT 120)

# Decision-dependent uncertainty: critical-value column-and-constraint generation (GLPK).
add_executable(test_robust_critical_value_ccg critical-value-ccg.cpp)
target_link_libraries(test_robust_critical_value_ccg PRIVATE idol Catch2::Catch2WithMain)
add_test(NAME robust.critical_value_ccg COMMAND test_robust_critical_value_ccg)
set_tests_properties(robust.critical_value_ccg PROPERTIES LABELS "robust;CCG;GLPK;free-solver" TIMEOUT 120)

# The max-min relaxation in a branch-and-bound over the first-stage decisions (GLPK).
add_executable(test_robust_max_min_relaxation max-min-relaxation.cpp)
target_link_libraries(test_robust_max_min_relaxation PRIVATE idol Catch2::Catch2WithMain)
add_test(NAME robust.max_min_relaxation COMMAND test_robust_max_min_relaxation "~[iis-gurobi]")
set_tests_properties(robust.max_min_relaxation PROPERTIES LABELS "robust;GLPK;free-solver" TIMEOUT 120)
add_test(NAME robust.max_min_relaxation.Gurobi COMMAND test_robust_max_min_relaxation "[iis-gurobi]")
set_tests_properties(robust.max_min_relaxation.Gurobi PROPERTIES LABELS "robust;Gurobi;commercial-solver" TIMEOUT 120)
# The same branch-and-bound with several threads (GLPK keeps its memory per thread).
add_executable(test_robust_max_min_relaxation_parallel max-min-relaxation.cpp)
target_link_libraries(test_robust_max_min_relaxation_parallel PRIVATE idol Catch2::Catch2WithMain)
target_compile_definitions(test_robust_max_min_relaxation_parallel PRIVATE IDOL_TEST_WITH_CPLEX)
add_test(NAME robust.max_min_relaxation.parallel.Cplex COMMAND test_robust_max_min_relaxation_parallel "[parallel]")
set_tests_properties(robust.max_min_relaxation.parallel.Cplex PROPERTIES LABELS "robust;parallel;Cplex;commercial-solver" TIMEOUT 120)

# K-adaptability with the branch-and-bound of idol (GLPK) and with the branch-and-cut of CPLEX.
add_executable(test_robust_k_adaptability k-adaptability.cpp)
target_link_libraries(test_robust_k_adaptability PRIVATE idol Catch2::Catch2WithMain)
add_test(NAME robust.k_adaptability COMMAND test_robust_k_adaptability "[free-solver]")
set_tests_properties(robust.k_adaptability PROPERTIES LABELS "robust;GLPK;free-solver" TIMEOUT 300)
add_test(NAME robust.k_adaptability.Cplex COMMAND test_robust_k_adaptability "[cplex]")
set_tests_properties(robust.k_adaptability.Cplex PROPERTIES LABELS "robust;Cplex;commercial-solver" TIMEOUT 300)

# The Lagrangian cut generation as node optimizer (a master solver with universal callbacks: GLPK, and CPLEX).
foreach (OPTIMIZER GLPK Cplex)
    set(target_name test_robust_lagrangian_cut_generation_${OPTIMIZER})
    add_executable(${target_name} lagrangian-cut-generation.cpp)
    target_link_libraries(${target_name} PRIVATE idol Catch2::Catch2WithMain)
    target_compile_definitions(${target_name} PRIVATE OPTIMIZER=${OPTIMIZER})
    if (OPTIMIZER STREQUAL "GLPK")
        target_compile_definitions(${target_name} PRIVATE OPTIMIZER_IS_GLPK)
        set(solver_labels "GLPK;free-solver")
    else ()
        set(solver_labels "${OPTIMIZER};commercial-solver")
    endif ()
    add_test(NAME robust.lagrangian_cut_generation.${OPTIMIZER} COMMAND ${target_name})
    set_tests_properties(robust.lagrangian_cut_generation.${OPTIMIZER} PROPERTIES
            LABELS "robust;BBBB;${solver_labels}" TIMEOUT 300)
endforeach ()

# The CLI may use integral vertices for continuous recourse with RHS or technology uncertainty.
if(BUILD_CLI)
add_test(NAME robust.cli.zero-one-vertices
        COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:idol_cl>
                -DDATA=${CMAKE_SOURCE_DIR}/tests/data/robust/zero-one-vertices
                -DHAS_CMR=${IDOL_CMR_FOUND}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/zero-one-vertices.cmake)
set_tests_properties(robust.cli.zero-one-vertices PROPERTIES LABELS "robust;CLI;GLPK;free-solver" TIMEOUT 20)

add_test(NAME robust.cli.configured-algorithms
        COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:idol_cl>
                -DDATA=${CMAKE_SOURCE_DIR}/tests/data/robust/zero-one-vertices
                -DADM_DATA=${CMAKE_SOURCE_DIR}/tests/data/robust/heuristic-adm
                -DHAS_MIBS=${USE_MIBS}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/configured-cli.cmake)
set_tests_properties(robust.cli.configured-algorithms PROPERTIES
        LABELS "robust;CLI;GLPK;free-solver" TIMEOUT 30)

add_test(NAME robust.cli.followup
        COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:idol_cl>
                -DDATA=${CMAKE_SOURCE_DIR}/tests/data/robust/zero-one-vertices
                -DADM_DATA=${CMAKE_SOURCE_DIR}/tests/data/robust/heuristic-adm
                -DELASTIC_DATA=${CMAKE_SOURCE_DIR}/tests/data/robust/elastic-rows
                -DHAS_CMR=${IDOL_CMR_FOUND}
                -P ${CMAKE_CURRENT_SOURCE_DIR}/followup-cli.cmake)
set_tests_properties(robust.cli.followup PROPERTIES LABELS "robust;CLI;GLPK;free-solver" TIMEOUT 30)

# The critical-value node optimizer may add a cut after its last master solve. The consensus callback must still be
# able to read its last solved uncertainty point. This small MKP fixture reproduces the stale-master crash.
set(bbbb_cv_data "${CMAKE_SOURCE_DIR}/tests/data/robust/bbbb-critical-value")
add_test(NAME robust.bbbb.critical-value.stale-master
        COMMAND $<TARGET_FILE:idol_cl> robust solve "${bbbb_cv_data}/model.mps"
                --aux "${bbbb_cv_data}/stages.aux"
                --par "${bbbb_cv_data}/uncertainty.par"
                --unc "${bbbb_cv_data}/budgeted-2.mps"
                --algorithm BBBB --separation CVCCG --solver GLPK --time-limit 5)
set_tests_properties(robust.bbbb.critical-value.stale-master PROPERTIES
        LABELS "robust;BBBB;GLPK;free-solver" TIMEOUT 15 PASS_REGULAR_EXPRESSION "Status: Optimal")

foreach(branching meb mdb)
    add_test(NAME robust.bbbb.${branching}.binary-first-stage
            COMMAND $<TARGET_FILE:idol_cl> robust solve "${bbbb_cv_data}/model.mps"
                    --aux "${bbbb_cv_data}/stages.aux"
                    --par "${bbbb_cv_data}/uncertainty.par"
                    --unc "${bbbb_cv_data}/budgeted-2.mps"
                    --algorithm BBBB --separation CVCCG --solver GLPK
                    --bbbb-branching ${branching} --time-limit 5)
    set_tests_properties(robust.bbbb.${branching}.binary-first-stage PROPERTIES
            LABELS "robust;BBBB;GLPK;free-solver" TIMEOUT 15 PASS_REGULAR_EXPRESSION "Status: Optimal")
endforeach()
endif()

# Tests that need a MILP solver with SOS1 constraints: the solver is chosen at run time (tests/test-solver.h), and the
# tests run with Gurobi and with SCIP.
add_executable(test_robust_ccg_separation ccg-separation.cpp)
target_link_libraries(test_robust_ccg_separation PRIVATE idol Catch2::Catch2WithMain)

add_executable(test_robust_ccg_augmented_lagrangian ccg-augmented-lagrangian.cpp)
target_link_libraries(test_robust_ccg_augmented_lagrangian PRIVATE idol Catch2::Catch2WithMain)

foreach (SOLVER Gurobi SCIP)
    if (SOLVER STREQUAL "Gurobi")
        set(solver_labels "Gurobi;commercial-solver")
    else ()
        set(solver_labels "${SOLVER};free-solver")
    endif ()

    add_test(NAME robust.ccg.separation.${SOLVER} COMMAND test_robust_ccg_separation)
    set_tests_properties(robust.ccg.separation.${SOLVER} PROPERTIES LABELS "robust;CCG;${solver_labels}" TIMEOUT 60
            ENVIRONMENT "IDOL_TEST_SOLVER=${SOLVER}")

    add_test(NAME robust.ccg.augmented_lagrangian.${SOLVER} COMMAND test_robust_ccg_augmented_lagrangian)
    set_tests_properties(robust.ccg.augmented_lagrangian.${SOLVER} PROPERTIES LABELS "robust;CCG;bilevel;${solver_labels}"
            TIMEOUT 300 ENVIRONMENT "IDOL_TEST_SOLVER=${SOLVER}")
endforeach ()

# CCG with an integer recourse: MibS solves the separation problem (compiled in, with GLPK as the feasibility checker
# of the follower), SCIP solves the master problem.
if ("MibS" IN_LIST AVAILABLE_BILEVEL_SOLVERS)
    add_executable(test_robust_ccg_mibs ccg-mibs.cpp)
    target_link_libraries(test_robust_ccg_mibs PRIVATE idol Catch2::Catch2WithMain)
    add_test(NAME robust.ccg.MibS COMMAND test_robust_ccg_mibs)
    set_tests_properties(robust.ccg.MibS PROPERTIES LABELS "robust;CCG;bilevel;MibS;GLPK;SCIP;free-solver" TIMEOUT 120)
endif ()

if (DEFINED ENV{GUROBI_HOME} AND NOT "$ENV{GUROBI_HOME}" STREQUAL "")
    add_executable(test_robust_ccg_benders ccg-benders.cpp)
    target_link_libraries(test_robust_ccg_benders PRIVATE idol Catch2::Catch2WithMain)
    add_test(NAME robust.ccg.benders COMMAND test_robust_ccg_benders)
    set_tests_properties(robust.ccg.benders PROPERTIES LABELS "robust;CCG;Gurobi;commercial-solver" TIMEOUT 300)
endif()

# Second-stage bounds deduced from optimality, without solver.
add_executable(test_robust_deduce_second_stage_bounds deduce-second-stage-bounds.cpp)
target_link_libraries(test_robust_deduce_second_stage_bounds PRIVATE idol Catch2::Catch2WithMain)
add_test(NAME robust.deduce_second_stage_bounds COMMAND test_robust_deduce_second_stage_bounds)
set_tests_properties(robust.deduce_second_stage_bounds PROPERTIES LABELS "robust;presolve" TIMEOUT 60)
