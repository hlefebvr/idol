set(WRAPPER_TEST_SOLVERS GLPK HiGHS SCIP)
if (DEFINED ENV{GUROBI_HOME} AND NOT "$ENV{GUROBI_HOME}" STREQUAL "")
    list(APPEND WRAPPER_TEST_SOLVERS Gurobi)
endif ()
list(APPEND WRAPPER_TEST_SOLVERS Cplex)
if ("OsiClp" IN_LIST IDOL_TEST_SOLVERS)
    list(APPEND WRAPPER_TEST_SOLVERS OsiClp)
endif ()
foreach (OPTIMIZER ${WRAPPER_TEST_SOLVERS})
    set(target_name test_wrapper_${OPTIMIZER})
    idol_add_catch_executable(${target_name} "solve_lp.test.cpp;solve_milp.test.cpp")
    target_compile_definitions(${target_name} PRIVATE OPTIMIZER=${OPTIMIZER} OPTIMIZER_IS_${OPTIMIZER})
    if (OPTIMIZER STREQUAL "Gurobi" OR OPTIMIZER STREQUAL "Cplex")
        target_compile_definitions(${target_name} PRIVATE WRAPPER_HAS_RAY WRAPPER_HAS_MILP_UNBOUNDED WRAPPER_HAS_QUADRATIC WRAPPER_HAS_SOS)
    endif ()
    if (OPTIMIZER STREQUAL "SCIP")
        target_compile_definitions(${target_name} PRIVATE WRAPPER_HAS_RAY WRAPPER_HAS_MILP_UNBOUNDED WRAPPER_HAS_QUADRATIC WRAPPER_HAS_QUADRATIC_CONSTRAINT WRAPPER_HAS_SOS)
    endif ()
    if (OPTIMIZER STREQUAL "Cplex")
        target_compile_definitions(${target_name} PRIVATE WRAPPER_HAS_QUADRATIC_CONSTRAINT)
    endif ()
    if (OPTIMIZER STREQUAL "GLPK" OR OPTIMIZER STREQUAL "HiGHS" OR OPTIMIZER STREQUAL "Gurobi" OR OPTIMIZER STREQUAL "Cplex" OR OPTIMIZER STREQUAL "OsiClp" OR OPTIMIZER STREQUAL "SCIP")
        target_compile_definitions(${target_name} PRIVATE WRAPPER_HAS_FARKAS)
    endif ()
    if (OPTIMIZER STREQUAL "HiGHS" OR OPTIMIZER STREQUAL "Gurobi" OR OPTIMIZER STREQUAL "SCIP")
        target_compile_definitions(${target_name} PRIVATE WRAPPER_HAS_ZERO_TIME_LIMIT_STATUS)
    endif ()
    if (OPTIMIZER STREQUAL "Gurobi")
        target_compile_definitions(${target_name} PRIVATE WRAPPER_HAS_EXTERNAL_PRESOLVE)
    endif ()
    idol_solver_labels(${OPTIMIZER} solver_labels)
    idol_register_catch_test(wrapper.${OPTIMIZER}.lp ${target_name} "[LP]" "wrapper;lp;${solver_labels}")
    if (OPTIMIZER STREQUAL "HiGHS")
        # HiGHS fixes its global scheduler thread count on the first solve in a process.
        idol_register_catch_test(wrapper.${OPTIMIZER}.milp ${target_name} "[MILP]~[thread-limit]" "wrapper;milp;${solver_labels}")
        idol_register_catch_test(wrapper.${OPTIMIZER}.thread_limit ${target_name} "[thread-limit]" "wrapper;milp;${solver_labels}")
    else ()
        idol_register_catch_test(wrapper.${OPTIMIZER}.milp ${target_name} "[MILP]" "wrapper;milp;${solver_labels}")
    endif ()
endforeach ()

foreach (OPTIMIZER GLPK Gurobi Cplex SCIP)
    if (OPTIMIZER IN_LIST WRAPPER_TEST_SOLVERS)
        set(target_name test_wrapper_callbacks_${OPTIMIZER})
        idol_add_catch_executable(${target_name} universal-callbacks.test.cpp)
        target_compile_definitions(${target_name} PRIVATE OPTIMIZER=${OPTIMIZER})
        if (OPTIMIZER STREQUAL "GLPK")
            target_compile_definitions(${target_name} PRIVATE OPTIMIZER_IS_GLPK)
        endif ()
        idol_solver_labels(${OPTIMIZER} solver_labels)
        idol_register_catch_test(wrapper.${OPTIMIZER}.callbacks ${target_name} "[Callbacks]"
                "wrapper;callbacks;${solver_labels}")
    endif ()
endforeach ()

foreach (OPTIMIZER ${IDOL_TEST_SOLVERS})
    set(target_name test_wrapper_basic_${OPTIMIZER})
    idol_add_catch_executable(${target_name} basic.test.cpp)
    target_compile_definitions(${target_name} PRIVATE OPTIMIZER=${OPTIMIZER})
    idol_solver_labels(${OPTIMIZER} solver_labels)
    idol_register_catch_test(wrapper.${OPTIMIZER}.basic ${target_name}
            "[basic][solver]~[branch-and-bound]" "wrapper;lp;milp;${solver_labels}"
    )
endforeach ()

idol_add_catch_executable(test_wrapper_file_import_GLPK file-import.test.cpp)
target_compile_definitions(test_wrapper_file_import_GLPK PRIVATE
        TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
idol_register_catch_test(wrapper.GLPK.file_import test_wrapper_file_import_GLPK ""
        "wrapper;file-import;GLPK;free-solver"
)

if (DEFINED ENV{GUROBI_HOME} AND NOT "$ENV{GUROBI_HOME}" STREQUAL "")
    idol_add_catch_executable(test_wrapper_file_import_Gurobi file-import.test.cpp)
    target_compile_definitions(test_wrapper_file_import_Gurobi PRIVATE
            TEST_GUROBI_IMPORT
            TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    )
    idol_register_catch_test(wrapper.Gurobi.file_import test_wrapper_file_import_Gurobi ""
            "wrapper;file-import;Gurobi;commercial-solver"
    )
endif ()

idol_add_catch_executable(test_wrapper_file_import_Cplex file-import.test.cpp)
target_compile_definitions(test_wrapper_file_import_Cplex PRIVATE TEST_CPLEX_IMPORT TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
idol_register_catch_test(wrapper.Cplex.file_import test_wrapper_file_import_Cplex "" "wrapper;file-import;Cplex;commercial-solver")

if (USE_OSI OR USE_MIBS OR USE_CGL OR USE_OSI_CLP OR USE_OSI_SYMPHONY)
    idol_add_catch_executable(test_wrapper_osi_objective_sense osi-objective-sense.test.cpp)
    idol_register_catch_test(wrapper.Osi.objective_sense test_wrapper_osi_objective_sense "" "wrapper;GLPK;free-solver")
endif ()
