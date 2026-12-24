foreach (OPTIMIZER ${IDOL_TEST_SOLVERS})
    set(target_name test_bap_assignment_${OPTIMIZER})
    idol_add_catch_executable(${target_name} "assignment.cpp;../../cartesian_product.h")
    target_compile_definitions(${target_name} PRIVATE OPTIMIZER=${OPTIMIZER})
    idol_solver_labels(${OPTIMIZER} solver_labels)
    foreach (INSTANCE RANGE 0 2)
        foreach (RELAXATION_SOLVER RANGE 0 2)
            set(test_name bap.${OPTIMIZER}.assignment.${INSTANCE}.${RELAXATION_SOLVER})
            idol_register_catch_test(${test_name} ${target_name} ""
                    "branch-and-price;milp;${solver_labels}"
            )
            set_tests_properties(${test_name} PROPERTIES ENVIRONMENT
                    "IDOL_BAP_INSTANCE=${INSTANCE};IDOL_BAP_SOLVER=${RELAXATION_SOLVER}"
            )
        endforeach ()
    endforeach ()
    if (NOT OPTIMIZER STREQUAL "GLPK") # GLPK keeps its memory per thread
        set(target_name test_bap_parallel_${OPTIMIZER})
        idol_add_catch_executable(${target_name} parallel.cpp)
        target_compile_definitions(${target_name} PRIVATE OPTIMIZER=${OPTIMIZER})
        idol_register_catch_test(bap.${OPTIMIZER}.parallel ${target_name} "[parallel]"
                "branch-and-price;milp;parallel;${solver_labels}"
        )
        set_tests_properties(bap.${OPTIMIZER}.parallel PROPERTIES TIMEOUT 300) # about 20 s alone
    endif ()
endforeach ()

idol_add_catch_executable(test_bap_preset preset.cpp)
idol_add_catch_executable(test_bap_duplicate_columns duplicate-columns.cpp)
idol_register_catch_test(bap.duplicate_columns test_bap_duplicate_columns "[duplicate]"
        "branch-and-price;pool;GLPK;free-solver"
)
idol_add_catch_executable(test_bap_adaptive_smoothing adaptive-smoothing.cpp)
idol_register_catch_test(bap.adaptive_smoothing test_bap_adaptive_smoothing "[stabilization]"
        "branch-and-price;stabilization;free-solver"
)
idol_add_catch_executable(test_bap_root_checkpoint root-checkpoint.cpp)
idol_register_catch_test(bap.root_checkpoint test_bap_root_checkpoint "[root-checkpoint]"
        "branch-and-price;callback;free-solver"
)
idol_add_catch_executable(test_bap_integer_master_limits integer-master-limits.cpp)
idol_register_catch_test(bap.integer_master_limits test_bap_integer_master_limits "[integer-master-limits]"
        "branch-and-price;heuristic;free-solver"
)
idol_register_catch_test(bap.preset.GLPK test_bap_preset "[preset][GLPK]"
        "branch-and-price;preset;GLPK;free-solver"
)

idol_add_catch_executable(test_bap_presolve_interoperability presolve-interoperability.cpp)
idol_register_catch_test(bap.GLPK.presolve_interoperability test_bap_presolve_interoperability ""
        "branch-and-price;presolve;lambda-optimizer;GLPK;free-solver"
)
if ("HiGHS" IN_LIST IDOL_TEST_SOLVERS)
    idol_register_catch_test(bap.preset.HiGHS test_bap_preset "[preset][HiGHS]"
            "branch-and-price;preset;HiGHS;free-solver"
    )
endif ()

if ("Gurobi" IN_LIST IDOL_TEST_SOLVERS)
    idol_add_catch_executable(test_bap_recession_rays_Gurobi recession-rays.cpp)
    idol_register_catch_test(bap.Gurobi.recession_rays test_bap_recession_rays_Gurobi ""
            "branch-and-price;ray;Gurobi;commercial-solver"
    )
endif ()

if ("Cplex" IN_LIST IDOL_TEST_SOLVERS)
    idol_add_catch_executable(test_bap_recession_mip_Cplex recession-mip-cplex.cpp)
    idol_register_catch_test(bap.Cplex.recession_mip test_bap_recession_mip_Cplex ""
            "branch-and-price;ray;Cplex;commercial-solver"
    )
endif ()
