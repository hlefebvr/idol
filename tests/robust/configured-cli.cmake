set(base robust solve "${DATA}/model.mps"
    --aux "${DATA}/stages.aux" --par "${DATA}/uncertainty.par"
    --unc "${DATA}/uncertainty.mps" --solver GLPK --time-limit 10)
if(NOT HAS_CMR)
    list(APPEND base --zero-one-polytope)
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
