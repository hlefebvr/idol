idol_add_catch_executable(test_bab_default_node_info_interface default-node-info-interface.cpp)
idol_register_catch_test(bab.default_node_info.interface test_bab_default_node_info_interface ""
        "branch-and-bound"
)

idol_add_catch_executable(test_bab_default_node_info_integrality default-node-info.test.cpp)
idol_register_catch_test(bab.default_node_info.integrality test_bab_default_node_info_integrality ""
        "branch-and-bound"
)

idol_add_catch_executable(test_bab_node_evaluation node-evaluation.test.cpp)
idol_register_catch_test(bab.node_evaluation test_bab_node_evaluation ""
        "branch-and-bound;GLPK;free-solver"
)

idol_add_catch_executable(test_bab_primal_heuristics primal-heuristics.cpp)
idol_register_catch_test(bab.primal_heuristics test_bab_primal_heuristics "[primal-heuristics]"
        "branch-and-bound;heuristic;free-solver"
)

idol_add_catch_executable(test_bab_stop_parameters stop-parameters.cpp)
idol_register_catch_test(bab.stop_parameters test_bab_stop_parameters ""
        "branch-and-bound;lambda-optimizer;free-solver"
)

idol_add_catch_executable(test_bab_root_time_bound root-time-bound.cpp)
idol_register_catch_test(bab.root_time_bound test_bab_root_time_bound ""
        "branch-and-bound;lambda-optimizer;free-solver"
)

foreach (OPTIMIZER ${IDOL_TEST_SOLVERS})
    idol_solver_labels(${OPTIMIZER} solver_labels)

    set(basic_target test_bab_basic_${OPTIMIZER})
    idol_add_catch_executable(${basic_target} ../wrappers/basic.test.cpp)
    target_compile_definitions(${basic_target} PRIVATE OPTIMIZER=${OPTIMIZER})
    if (OPTIMIZER STREQUAL "GLPK" OR OPTIMIZER STREQUAL "HiGHS")
        target_compile_definitions(${basic_target} PRIVATE NODE_OPTIMIZER_REJECTS_QUADRATIC)
    endif ()
    if (OPTIMIZER STREQUAL "Gurobi" OR OPTIMIZER STREQUAL "Cplex")
        target_compile_definitions(${basic_target} PRIVATE WRAPPER_HAS_RAY)
    endif ()
    if (OPTIMIZER STREQUAL "GLPK" OR OPTIMIZER STREQUAL "HiGHS" OR OPTIMIZER STREQUAL "Gurobi" OR OPTIMIZER STREQUAL "Cplex")
        target_compile_definitions(${basic_target} PRIVATE WRAPPER_HAS_FARKAS)
    endif ()
    idol_register_catch_test(bab.${OPTIMIZER}.node_info ${basic_target} "[node-info]"
            "branch-and-bound;${solver_labels}"
    )
    idol_register_catch_test(bab.${OPTIMIZER}.best_estimate ${basic_target} "[best-estimate]"
            "branch-and-bound;milp;${solver_labels}"
    )
    idol_register_catch_test(bab.${OPTIMIZER}.strong_branching ${basic_target} "[strong-branching]"
            "branch-and-bound;milp;${solver_labels}"
    )
    idol_register_catch_test(bab.${OPTIMIZER}.presolve ${basic_target} "[presolve]"
            "branch-and-bound;presolve;${solver_labels}"
    )
    idol_register_catch_test(bab.${OPTIMIZER}.lifecycle ${basic_target} "[lifecycle]"
            "branch-and-bound;lifecycle;${solver_labels}"
    )
    idol_register_catch_test(bab.${OPTIMIZER}.presolve_callback ${basic_target} "[presolve-callback]"
            "branch-and-bound;presolve;callbacks;${solver_labels}"
    )
    idol_register_catch_test(bab.${OPTIMIZER}.presolve_dual ${basic_target} "[presolve-dual]"
            "branch-and-bound;presolve;duals;${solver_labels}"
    )
    if (OPTIMIZER STREQUAL "Gurobi" OR OPTIMIZER STREQUAL "Cplex")
        idol_register_catch_test(bab.${OPTIMIZER}.presolve_ray ${basic_target} "[presolve-ray]"
                "branch-and-bound;presolve;ray;${solver_labels}"
        )
    endif ()
    if (OPTIMIZER STREQUAL "GLPK" OR OPTIMIZER STREQUAL "HiGHS" OR OPTIMIZER STREQUAL "Gurobi" OR OPTIMIZER STREQUAL "Cplex")
        idol_register_catch_test(bab.${OPTIMIZER}.presolve_farkas ${basic_target} "[presolve-farkas]"
                "branch-and-bound;presolve;farkas;${solver_labels}"
        )
    endif ()

    set(knapsack_target test_bab_knapsack_${OPTIMIZER})
    idol_add_catch_executable(${knapsack_target} "knapsack.cpp;../../cartesian_product.h")
    target_compile_definitions(${knapsack_target} PRIVATE OPTIMIZER=${OPTIMIZER})
    idol_register_catch_test(bab.${OPTIMIZER}.knapsack ${knapsack_target} ""
            "branch-and-bound;milp;${solver_labels}"
    )

    if (NOT OPTIMIZER STREQUAL "GLPK") # GLPK keeps its memory per thread
        set(parallel_target test_bab_parallel_${OPTIMIZER})
        idol_add_catch_executable(${parallel_target} parallel.test.cpp)
        target_compile_definitions(${parallel_target} PRIVATE OPTIMIZER=${OPTIMIZER})
        idol_register_catch_test(bab.${OPTIMIZER}.parallel ${parallel_target} "[parallel]"
                "branch-and-bound;milp;parallel;${solver_labels}"
        )
    endif ()

    set(location_target test_bab_location_${OPTIMIZER})
    idol_add_catch_executable(${location_target} "location.cpp;../../cartesian_product.h")
    target_compile_definitions(${location_target} PRIVATE OPTIMIZER=${OPTIMIZER})
    idol_register_catch_test(bab.${OPTIMIZER}.location ${location_target} ""
            "branch-and-bound;milp;${solver_labels}"
    )
endforeach ()
