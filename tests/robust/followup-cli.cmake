set(common robust solve "${DATA}/model.mps" --aux "${DATA}/stages.aux"
    --par "${DATA}/uncertainty.par" --solver GLPK --time-limit 10)

foreach(pair "D-KKT-BigM,D-MILP" "D-MILP,D-KKT-BigM")
    foreach(uncertainty uncertainty.mps uncertainty-binary.mps)
        execute_process(COMMAND "${CLI}" ${common} --unc "${DATA}/${uncertainty}"
            --algorithm CCG --separation "${pair}" --bound-provider 100 --zero-one-polytope
            RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
        if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
           NOT output MATCHES "Best Obj.: 0.6" OR NOT output MATCHES "Best Bound: 0.6")
            message(FATAL_ERROR "Per-oracle uncertainty conversion failed: ${pair}/${uncertainty}: ${status}\n${output}\n${error}")
        endif()
    endforeach()
endforeach()

execute_process(COMMAND "${CLI}" ${common} --unc "${DATA}/uncertainty-binary.mps"
    --algorithm CCG --separation D-KKT-BigM,D-MILP --bound-provider 100
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(HAS_CMR)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal")
        message(FATAL_ERROR "CMR did not certify the binary-set relaxation: ${status}\n${output}\n${error}")
    endif()
elseif(status EQUAL 0 OR NOT error MATCHES "requires continuous uncertainty or a certified continuous zero-one hull")
    message(FATAL_ERROR "An inconclusive TU check was treated as a certificate: ${status}\n${output}\n${error}")
endif()

foreach(method D-MILP KKT-BigM SD-MILP D-KKT-BigM)
    set(extra)
    if(method STREQUAL "D-KKT-BigM")
        set(extra --bound-provider 100)
    endif()
    execute_process(COMMAND "${CLI}" ${common} --unc "${DATA}/uncertainty.mps"
        --algorithm CCG --separation "${method}" --separation-type unified --zero-one-polytope ${extra}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: 0.6" OR NOT output MATCHES "Best Bound: 0.6")
        message(FATAL_ERROR "Unified ${method} failed: ${status}\n${output}\n${error}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" ${common} --unc "${DATA}/uncertainty.mps"
    --algorithm CCG --separation ALD-D --separation-type unified --zero-one-polytope
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
   NOT output MATCHES "Best Obj.: 0.6")
    message(FATAL_ERROR "Unified ALD-D failed to deduce an exact penalty: ${status}\n${output}\n${error}")
endif()

execute_process(COMMAND "${CLI}" robust solve "${ADM_DATA}/model.mps"
    --aux "${ADM_DATA}/stages.aux" --par "${ADM_DATA}/uncertainty.par"
    --unc "${ADM_DATA}/uncertainty.mps" --solver GLPK --time-limit 10
    --algorithm CCG --separation D-MILP --separation-type unified --zero-one-polytope
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
   NOT output MATCHES "Best Obj.: 1.6" OR NOT output MATCHES "0.6[^\n]*Inf")
    message(FATAL_ERROR "Unified separation certified a violated master candidate: ${status}\n${output}\n${error}")
endif()

# A positive penalized violation below the configured feasibility tolerance does not
# certify a bound on the true recourse value when the penalty is not known to be exact.
execute_process(COMMAND "${CLI}" robust solve "${ADM_DATA}/model.mps"
    --aux "${ADM_DATA}/stages.aux" --par "${ADM_DATA}/uncertainty.par"
    --unc "${ADM_DATA}/uncertainty.mps" --solver GLPK --time-limit 10
    --algorithm CCG --separation D-MILP --separation-type unified
    --zero-one-polytope --tol-feasibility 2
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Unknown" OR
   output MATCHES "Status: Optimal")
    message(FATAL_ERROR "A near-zero penalized violation was certified: ${status}\n${output}\n${error}")
endif()

foreach(method ALD/L ALD/D ALD-D ALD/S-D ALD/L-D ALD/D-D)
    set(extra)
    if(method STREQUAL "ALD-D")
        set(extra --bound-provider 100)
    else()
        set(extra --complete-recourse)
    endif()
    execute_process(COMMAND "${CLI}" ${common} --unc "${DATA}/uncertainty.mps"
        --algorithm CCG --separation "${method}" --zero-one-polytope ${extra}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: 0.6" OR NOT output MATCHES "Best Bound: 0.6")
        message(FATAL_ERROR "${method} failed: ${status}\n${output}\n${error}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" robust solve "${DATA}/model-feasibility.mps"
    --aux "${DATA}/stages.aux" --par "${DATA}/uncertainty.par"
    --unc "${DATA}/uncertainty.mps" --solver GLPK --time-limit 10
    --algorithm CCG --separation D-MILP --separation-type feasibility --zero-one-polytope
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR NOT output MATCHES "Best Bound: 0")
    message(FATAL_ERROR "Intrinsic feasibility dual bounds failed: ${status}\n${output}\n${error}")
endif()

execute_process(COMMAND "${CLI}" robust solve "${ADM_DATA}/model.mps"
    --aux "${ADM_DATA}/stages.aux" --par "${ADM_DATA}/uncertainty.par"
    --unc "${ADM_DATA}/uncertainty.mps" --solver GLPK --time-limit 10
    --algorithm CCG --separation D-MILP --bound-provider 100
    --zero-one-polytope --heuristic ADM
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
   NOT output MATCHES "Best Obj.: 1.6" OR NOT output MATCHES "Best Bound: 1.6")
    message(FATAL_ERROR "ADM with feasibility separation failed: ${status}\n${output}\n${error}")
endif()

# Feasibility cuts and separation relaxing only the capacity row; the flow row, with an uncertain demand, stays rigid.
foreach(configuration "CCG|" "SICG|" "CCG|--elastic-rows;linking;--bound-provider;1" "SICG|--elastic-rows;linking;--bound-provider;1")
    string(REPLACE "|" ";" fields "${configuration}")
    list(GET fields 0 algorithm)
    list(SUBLIST fields 1 -1 extra)
    execute_process(COMMAND "${CLI}" robust solve "${ELASTIC_DATA}/model.mps"
        --aux "${ELASTIC_DATA}/stages.aux" --par "${ELASTIC_DATA}/uncertainty.par"
        --unc "${ELASTIC_DATA}/uncertainty.mps" --solver GLPK --time-limit 10
        --algorithm ${algorithm} --separation D-MILP --separation-type feasibility --violation-norm linf
        --zero-one-polytope ${extra}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: 2" OR NOT output MATCHES "Best Bound: 2")
        message(FATAL_ERROR "Elastic rows ${configuration} failed: ${status}\n${output}\n${error}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" robust solve "${ELASTIC_DATA}/model.mps"
    --aux "${ELASTIC_DATA}/stages.aux" --par "${ELASTIC_DATA}/uncertainty.par"
    --unc "${ELASTIC_DATA}/uncertainty.mps" --solver GLPK --time-limit 10
    --algorithm CCG --separation D-MILP --separation-type feasibility --zero-one-polytope --elastic-rows linking
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(status EQUAL 0 OR NOT "${output}${error}" MATCHES "requires --bound-provider")
    message(FATAL_ERROR "D-MILP with rigid rows accepted no dual bounds: ${status}\n${output}\n${error}")
endif()

foreach(configuration "Benders|off" "SICG|on")
    string(REPLACE "|" ";" fields "${configuration}")
    list(GET fields 0 algorithm)
    list(GET fields 1 pooled)
    execute_process(COMMAND "${CLI}" ${common} --unc "${DATA}/uncertainty.mps"
        --algorithm "${algorithm}" --separation D-MILP --bound-provider 100
        --complete-recourse --zero-one-polytope --pooled-separation "${pooled}"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
       NOT output MATCHES "Best Obj.: 0.6")
        message(FATAL_ERROR "Pooled ${algorithm}/${pooled} failed: ${status}\n${output}\n${error}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" ${common} --unc "${DATA}/uncertainty.mps"
    --algorithm Benders --separation D-MILP --bound-provider 100
    --complete-recourse --zero-one-polytope --pooled-separation on
    --cut-selection on --pool-expansion on --mountain-climbing on
    --intermediate-scenarios on --intermediate-cuts on --heuristic ADM
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
   NOT output MATCHES "Best Obj.: 0.6")
    message(FATAL_ERROR "Composed Benders strategies failed: ${status}\n${output}\n${error}")
endif()

foreach(algorithm CCG SICG Benders)
    execute_process(COMMAND "${CLI}" robust solve "${DATA}/model.mps"
        --aux "${DATA}/stages.aux" --par "${DATA}/objective.par"
        --unc "${DATA}/uncertainty.mps" --solver GLPK --time-limit 10
        --algorithm "${algorithm}" --separation KKT-BigM
        --bound-provider 100 --complete-recourse
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(status EQUAL 0 OR NOT error MATCHES "do not support uncertain objective coefficients")
        message(FATAL_ERROR "${algorithm} accepted objective uncertainty: ${status}\n${output}\n${error}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" robust show "${DATA}/model.mps"
    --aux "${DATA}/stages.aux" --par "${DATA}/objective.par"
    --unc "${DATA}/uncertainty.mps"
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "objective uncertainty" OR
   NOT output MATCHES "unavailable with objective uncertainty")
    message(FATAL_ERROR "robust show omitted objective uncertainty: ${status}\n${output}\n${error}")
endif()
