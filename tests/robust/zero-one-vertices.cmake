set(common robust list "${DATA}/model.mps"
        --aux "${DATA}/stages.aux" --unc "${DATA}/uncertainty.mps")

foreach(parameter uncertainty technology)
    execute_process(COMMAND "${CLI}" ${common} --par "${DATA}/${parameter}.par" --zero-one-polytope
            RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Using binary uncertainty: asserted by --zero-one-polytope")
        message(FATAL_ERROR "The ${parameter} case was not accepted: ${status}\n${output}\n${error}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" robust list "${DATA}/integer-recourse.mps"
        --aux "${DATA}/stages.aux" --par "${DATA}/uncertainty.par" --unc "${DATA}/uncertainty.mps"
        --zero-one-polytope RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(status EQUAL 0 OR NOT error MATCHES "requires continuous recourse")
    message(FATAL_ERROR "Integer recourse was not rejected: ${status}\n${output}\n${error}")
endif()

foreach(parameter objective recourse-matrix)
    execute_process(COMMAND "${CLI}" ${common} --par "${DATA}/${parameter}.par" --zero-one-polytope
            RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(status EQUAL 0 OR NOT error MATCHES "requires continuous recourse")
        message(FATAL_ERROR "The ${parameter} case was not rejected: ${status}\n${output}\n${error}")
    endif()
endforeach()

execute_process(COMMAND "${CLI}" ${common} --par "${DATA}/uncertainty.par"
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Automatic detection failed to run: ${status}\n${output}\n${error}")
endif()
if(HAS_CMR)
    if(NOT output MATCHES "Using binary uncertainty: CMR certified total unimodularity")
        message(FATAL_ERROR "CMR failed to certify the interval uncertainty set: ${output}")
    endif()
    execute_process(COMMAND "${CLI}" robust list "${DATA}/model.mps"
            --aux "${DATA}/stages.aux" --par "${DATA}/uncertainty.par" --unc "${DATA}/non-tu.mps"
            RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT status EQUAL 0 OR NOT output MATCHES "Binary-vertex detection: CMR found a non-TU matrix")
        message(FATAL_ERROR "CMR did not reject the non-TU set: ${status}\n${output}\n${error}")
    endif()
elseif(NOT output MATCHES "Binary-vertex detection: CMR is not linked")
    message(FATAL_ERROR "The build without CMR did not retain the manual override: ${output}")
endif()

execute_process(COMMAND "${CLI}" robust solve "${DATA}/model.mps"
        --aux "${DATA}/stages.aux" --par "${DATA}/uncertainty.par" --unc "${DATA}/uncertainty.mps"
        --zero-one-polytope --algorithm CCG --separation D-MILP --separation-type unified
        --solver GLPK --time-limit 10
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status EQUAL 0 OR NOT output MATCHES "Status: Optimal" OR
        NOT output MATCHES "Best Obj.: 0.6" OR NOT output MATCHES "Best Bound: 0.6")
    message(FATAL_ERROR "The binary vertex formulation gave an unexpected result: ${status}\n${output}\n${error}")
endif()
