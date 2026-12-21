set(binary "${DATA}/model.mps")
set(continuous "${DATA}/model-continuous.mps")
set(aux "${DATA}/follower.aux")
set(json_file "${CMAKE_CURRENT_BINARY_DIR}/bilevel-cli-result.json")

foreach(problem milp bilevel)
    set(extra)
    if(problem STREQUAL "bilevel")
        set(extra --aux "${aux}" --algorithm KKT-BigM --bound-provider 10)
    endif()
    execute_process(COMMAND "${CLI}" ${problem} solve "${binary}" ${extra}
        --solver GLPK --time-limit 5 --json-output "${json_file}"
        --tol-feasibility 0.00001 --tol-optimality 0.00002
        --tol-integrality 0.00003 --tol-mip-relative-gap 0.00004
        --tol-mip-absolute-gap 0.00005
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${problem} JSON solve failed: ${status}\n${output}\n${error}")
    endif()
    file(READ "${json_file}" json_content)
    string(JSON json_problem GET "${json_content}" problem_type)
    string(JSON json_status GET "${json_content}" result status)
    string(JSON json_objective GET "${json_content}" result best_objective)
    string(JSON json_solutions GET "${json_content}" metrics solutions)
    string(JSON json_solution_count LENGTH "${json_content}" solutions)
    string(JSON json_x GET "${json_content}" solutions 0 values x)
    string(JSON json_y GET "${json_content}" solutions 0 values y)
    string(JSON json_tolerance GET "${json_content}" effective_tolerances integrality)
    if(NOT json_problem STREQUAL problem OR NOT json_status STREQUAL "Optimal" OR json_solutions LESS 1 OR
       json_solution_count LESS 1 OR NOT json_x MATCHES "^[0-9.-]+$" OR NOT json_y MATCHES "^[0-9.-]+$")
        message(FATAL_ERROR "${problem} JSON output is incorrect: ${json_content}")
    endif()
    if(NOT json_tolerance EQUAL 0.00003)
        message(FATAL_ERROR "${problem} integrality tolerance was not applied: ${json_content}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" --version
    RESULT_VARIABLE version_status OUTPUT_VARIABLE version_output ERROR_VARIABLE version_error)
if(NOT version_status EQUAL 0 OR NOT version_output MATCHES "Cplex: (available|not found)")
    message(FATAL_ERROR "CPLEX availability is not reported: ${version_status}\n${version_output}\n${version_error}")
endif()
if(version_output MATCHES "Cplex: available")
    foreach(configuration
        "${binary}|--solver"
        "${binary}|--milp-solver"
        "${continuous}|--lp-solver")
        string(REPLACE "|" ";" fields "${configuration}")
        list(GET fields 0 instance)
        list(GET fields 1 option)
        execute_process(COMMAND "${CLI}" milp solve "${instance}" ${option} Cplex --time-limit 5
            RESULT_VARIABLE cplex_status OUTPUT_VARIABLE cplex_output ERROR_VARIABLE cplex_error)
        if(NOT cplex_status EQUAL 0 OR NOT cplex_output MATCHES "Status: Optimal" OR
           NOT cplex_output MATCHES "Best Obj.: -2")
            message(FATAL_ERROR "CPLEX via ${option} failed: ${cplex_status}\n${cplex_output}\n${cplex_error}")
        endif()
    endforeach()
endif()

execute_process(COMMAND "${CLI}" milp solve "${binary}" --csv-report
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
if(status EQUAL 0)
    message(FATAL_ERROR "Removed --csv-report option was accepted")
endif()

execute_process(COMMAND "${CLI}" milp solve "${binary}" --tol-integrality -1
    RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
if(status EQUAL 0)
    message(FATAL_ERROR "Negative tolerance was accepted")
endif()

foreach(problem milp bilevel robust)
    execute_process(COMMAND "${CLI}" ${problem} show
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${problem} show without a model failed: ${status}\n${output}\n${error}")
    endif()
    execute_process(COMMAND "${CLI}" ${problem} list
        RESULT_VARIABLE status OUTPUT_QUIET ERROR_QUIET)
    if(status EQUAL 0)
        message(FATAL_ERROR "${problem} still accepts the removed list subcommand")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" bilevel show "${binary}" --aux "${aux}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Leader: mixed-integer; follower: continuous" OR
   NOT output MATCHES "SD-MILP" OR NOT output MATCHES "Applicable algorithms:")
    message(FATAL_ERROR "Bilevel show failed: ${status}\n${output}\n${error}")
endif()

foreach(configuration
    "KKT-SOS1|--solver,GLPK,--milp-solver,SCIP|MILP solver SCIP"
    "KKT-BigM|--bound-provider,10,--milp-solver,GLPK|MILP solver GLPK"
    "KKT-NLP|--solver,GLPK,--nlp-solver,SCIP|NLP solver SCIP"
    "SD-NLP|--nlp-solver,SCIP|NLP solver SCIP"
    "SD-MILP|--bound-provider,10,--milp-solver,GLPK|MILP solver GLPK")
    string(REPLACE "|" ";" fields "${configuration}")
    list(GET fields 0 algorithm)
    list(GET fields 1 flags)
    string(REPLACE "," ";" flags "${flags}")
    list(GET fields 2 solver_log)
    execute_process(COMMAND "${CLI}" bilevel solve "${binary}" --aux "${aux}"
        --algorithm "${algorithm}" ${flags} --time-limit 5
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "${solver_log}" OR
       NOT output MATCHES "Status: Optimal" OR NOT output MATCHES "Best Obj.: -1" OR
       NOT output MATCHES "Best Bound: -1")
        message(FATAL_ERROR "${algorithm} failed: ${status}\n${output}\n${error}")
    endif()
endforeach()

if(HAS_MIBS)
    execute_process(COMMAND "${CLI}" bilevel solve "${binary}" --aux "${aux}"
        --algorithm MibS --solver SCIP --milp-solver GLPK --time-limit 5
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "MILP solver GLPK" OR
       NOT output MATCHES "Status: Optimal" OR NOT output MATCHES "Best Obj.: -1")
        message(FATAL_ERROR "MibS feasibility checker selection failed: ${status}\n${output}\n${error}")
    endif()
endif()

if(DEFINED ENV{IDOL_BEERS_PATH})
    execute_process(COMMAND "${CLI}" bilevel solve "${continuous}" --aux "${aux}"
        --algorithm BEERS --time-limit 5
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: -1")
        message(FATAL_ERROR "BEERS failed: ${status}\n${output}\n${error}")
    endif()
endif()

foreach(configuration
    "${binary}|--solver,GLPK,--milp-solver,SCIP|MILP solver SCIP"
    "${continuous}|--lp-solver,HiGHS|LP solver HiGHS")
    string(REPLACE "|" ";" fields "${configuration}")
    list(GET fields 0 file)
    list(GET fields 1 flags)
    string(REPLACE "," ";" flags "${flags}")
    list(GET fields 2 solver_log)
    execute_process(COMMAND "${CLI}" milp solve "${file}" ${flags} --time-limit 5
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "${solver_log}" OR
       NOT output MATCHES "Status: Optimal" OR NOT output MATCHES "Best Obj.: -2")
        message(FATAL_ERROR "MILP solver selection failed: ${status}\n${output}\n${error}")
    endif()
endforeach()

foreach(removed_option --method --default-method)
    execute_process(COMMAND "${CLI}" milp solve "${binary}" "${removed_option}" GLPK
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(status EQUAL 0)
        message(FATAL_ERROR "Removed option ${removed_option} was accepted.")
    endif()
endforeach()

foreach(legacy_name KKT_NLP KKT_SOS1 KKT_BigM StrongDuality Beers)
    execute_process(COMMAND "${CLI}" bilevel solve "${binary}" --aux "${aux}"
        --algorithm "${legacy_name}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(status EQUAL 0)
        message(FATAL_ERROR "Legacy algorithm name ${legacy_name} was accepted.")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" bilevel solve "${binary}" --aux "${aux}"
    --algorithm KKT-SOS1 --milp-solver GLPK
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(status EQUAL 0)
    message(FATAL_ERROR "KKT-SOS1 accepted a solver without SOS1 support.")
endif()
