set(base robust solve "${DATA}/model.mps"
    --aux "${DATA}/stages.aux" --par "${DATA}/uncertainty.par"
    --unc "${DATA}/uncertainty.mps" --solver GLPK --time-limit 10)
if(NOT HAS_CMR)
    list(APPEND base --zero-one-polytope)
endif()

set(json_file "${CMAKE_CURRENT_BINARY_DIR}/robust-cli-result.json")
execute_process(COMMAND "${CLI}" ${base} --algorithm SICG --separation D-MILP
    --bound-provider 100 --inexact on --json-output "${json_file}" --json-include solution-pool
    --tol-integrality 0.00003
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
   NOT output MATCHES "Best Obj.: 0.6" OR NOT output MATCHES "Best Bound: 0.6")
    message(FATAL_ERROR "Inexact SICG failed: ${status}\n${output}\n${error}")
endif()
file(READ "${json_file}" json_content)
string(JSON json_algorithm GET "${json_content}" configuration algorithm)
string(JSON json_inexact GET "${json_content}" configuration inexact)
string(JSON json_status GET "${json_content}" result status)
string(JSON json_master_solves GET "${json_content}" metrics master_solves)
string(JSON json_feasibility_scenarios GET "${json_content}" metrics feasibility_scenarios_added)
string(JSON json_integrality GET "${json_content}" effective_tolerances integrality)
string(JSON json_solution_count LENGTH "${json_content}" solutions)
string(JSON json_first_role GET "${json_content}" solutions 0 role)
string(JSON json_first_x GET "${json_content}" solutions 0 values x)
if(NOT json_algorithm STREQUAL "SICG" OR NOT json_inexact STREQUAL "on" OR
   NOT json_status STREQUAL "Optimal" OR json_master_solves LESS 1 OR
   json_feasibility_scenarios LESS 0 OR NOT json_integrality EQUAL 0.00003 OR
   json_solution_count LESS 2 OR NOT json_first_role STREQUAL "incumbent" OR
   NOT json_first_x MATCHES "^[0-9.-]+$")
    message(FATAL_ERROR "Inexact SICG JSON output is incorrect: ${json_content}")
endif()
string(JSON json_second_role GET "${json_content}" solutions 1 role)
string(JSON json_second_x GET "${json_content}" solutions 1 values x)
if(NOT json_second_role STREQUAL "master_candidate" OR NOT json_second_x MATCHES "^[0-9.-]+$")
    message(FATAL_ERROR "SICG solution pool is incorrect: ${json_content}")
endif()

execute_process(COMMAND "${CLI}" ${base} --algorithm BBBB --separation CVCCG
    --json-output "${json_file}"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal")
    message(FATAL_ERROR "BBBB JSON solve failed: ${status}\n${output}\n${error}")
endif()
file(READ "${json_file}" json_content)
string(JSON json_nodes GET "${json_content}" metrics nodes_solved)
if(json_nodes LESS 1)
    message(FATAL_ERROR "BBBB node metrics are missing: ${json_content}")
endif()

foreach(configuration
    "CCG|D-MILP|--bound-provider;100"
    "Benders|D-MILP|--bound-provider;100"
    "SICG|D-MILP|--bound-provider;100"
    "CCG|KKT-BigM|--bound-provider;100"
    "CCG|SD-MILP|--bound-provider;100"
    "CCG|D-MILP|--bound-provider;100"
    "CCG|D-KKT-BigM|--bound-provider;100;--complete-recourse"
    "CCG|ALD-BigM|--bound-provider;100"
    "CCG|ALD-D|--bound-provider;100"
    "CCG|CVCCG|--complete-recourse"
    "BBBB|CVCCG|")
    string(REPLACE "|" ";" fields "${configuration}")
    list(GET fields 0 algorithm)
    list(GET fields 1 separation)
    list(LENGTH fields field_count)
    set(extra)
    if(field_count GREATER 2)
        list(SUBLIST fields 2 -1 extra)
    endif()
    execute_process(COMMAND "${CLI}" ${base} --algorithm "${algorithm}"
        --separation "${separation}" ${extra}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: 0.6" OR NOT output MATCHES "Best Bound: 0.6")
        message(FATAL_ERROR "${algorithm}/${separation} failed: ${status}\n${output}\n${error}")
    endif()
endforeach()

if(HAS_MIBS)
    execute_process(COMMAND "${CLI}" robust solve "${ADM_DATA}/model.mps"
        --aux "${ADM_DATA}/stages.aux" --par "${ADM_DATA}/uncertainty.par"
        --unc "${ADM_DATA}/uncertainty.mps" --algorithm CCG
        --separation MibS --complete-recourse --zero-one-polytope
        --solver GLPK --time-limit 10
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: 1.6" OR NOT output MATCHES "Best Bound: 1.6")
        message(FATAL_ERROR "MibS separation failed: ${status}\n${output}\n${error}")
    endif()
endif()

if(DEFINED ENV{IDOL_BEERS_PATH})
    execute_process(COMMAND "${CLI}" robust solve "${ADM_DATA}/model.mps"
        --aux "${ADM_DATA}/stages.aux" --par "${ADM_DATA}/uncertainty.par"
        --unc "${ADM_DATA}/uncertainty.mps" --algorithm CCG
        --separation D-BEERS --complete-recourse --solver SCIP --time-limit 10
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: 1.6" OR NOT output MATCHES "Best Bound: 1.6")
        message(FATAL_ERROR "D-BEERS separation failed: ${status}\n${output}\n${error}")
    endif()
endif()

foreach(separation D-KKT-BigM,D-MILP SD-MILP CVCCG)
    set(extra)
    if(separation STREQUAL "D-KKT-BigM,D-MILP")
        set(extra --separation-type sequential --bound-provider 100)
    elseif(separation STREQUAL "SD-MILP")
        set(extra --bound-provider 100 --complete-recourse)
    else()
        set(extra --complete-recourse)
    endif()
    execute_process(COMMAND "${CLI}" robust solve "${ADM_DATA}/model.mps"
        --aux "${ADM_DATA}/stages.aux" --par "${ADM_DATA}/uncertainty.par"
        --unc "${ADM_DATA}/uncertainty.mps" --algorithm CCG
        --separation "${separation}" ${extra} --zero-one-polytope
        --solver GLPK --time-limit 10
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: 1.6" OR NOT output MATCHES "Best Bound: 1.6")
        message(FATAL_ERROR "${separation} failed on nontrivial scenario: ${status}\n${output}\n${error}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" ${base} --algorithm CCG
    --separation D-MILP --separation-type unified
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
   NOT output MATCHES "Best Bound: 0.6")
    message(FATAL_ERROR "Unified D-MILP failed: ${status}\n${output}\n${error}")
endif()

execute_process(COMMAND "${CLI}" ${base} --algorithm CCG
    --separation KKT-BigM,D-MILP --bound-provider 100 --inexact on
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal")
    message(FATAL_ERROR "Sequential pair and inexact master failed: ${status}\n${output}\n${error}")
endif()

execute_process(COMMAND "${CLI}" robust solve "${DATA}/model-feasibility.mps"
    --aux "${DATA}/stages.aux" --par "${DATA}/uncertainty.par" --unc "${DATA}/uncertainty.mps"
    --algorithm CCG --separation KKT-BigM --separation-type feasibility
    --bound-provider 100 --solver GLPK --time-limit 10
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
   NOT output MATCHES "Best Bound: 0")
    message(FATAL_ERROR "Feasibility-only separation failed: ${status}\n${output}\n${error}")
endif()

execute_process(COMMAND "${CLI}" ${base} --algorithm CCG --separation KKT-BigM
    --separation-type feasibility --bound-provider 100
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(status EQUAL 0 OR NOT error MATCHES "zero second-stage objective coefficients")
    message(FATAL_ERROR "Feasibility-only separation accepted recourse cost: ${status}\n${output}\n${error}")
endif()

execute_process(COMMAND "${CLI}" ${base} --algorithm CCG --separation ALD-BigM
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(status EQUAL 0 OR NOT error MATCHES "requires a numerical --bound-provider")
    message(FATAL_ERROR "Missing exact penalty was accepted: ${status}\n${output}\n${error}")
endif()

execute_process(COMMAND "${CLI}" ${base} --algorithm CCG --separation CVCCG
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(status EQUAL 0 OR NOT error MATCHES "requires --complete-recourse")
    message(FATAL_ERROR "CVCCG without complete recourse was accepted: ${status}\n${output}\n${error}")
endif()

foreach(heuristic ADM ADM,first-violated)
    execute_process(COMMAND "${CLI}" robust solve "${ADM_DATA}/model.mps"
        --aux "${ADM_DATA}/stages.aux" --par "${ADM_DATA}/uncertainty.par"
        --unc "${ADM_DATA}/uncertainty.mps" --algorithm CCG
        --separation D-MILP --bound-provider 100 --complete-recourse
        --heuristic "${heuristic}" --zero-one-polytope --solver GLPK --time-limit 10
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "-- ADM heuristic: Feasible" OR
       NOT output MATCHES "Status: Optimal" OR NOT output MATCHES "Best Obj.: 1.6" OR
       NOT output MATCHES "Best Bound: 1.6")
        message(FATAL_ERROR "ADM ${heuristic} failed: ${status}\n${output}\n${error}")
    endif()
endforeach()
