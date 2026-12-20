add_executable(idol_cl
        idol_cl.cpp
        milp.h
        bilevel.h
        robust.h
        output.h
        method-managers/MethodManager.cpp
        method-managers/MethodManager.h
        VariableAnalysis.h
        ZeroOnePolytope.h
        ZeroOnePolytope.cpp
        Arguments.h
        Arguments.cpp
        BoundProvider.h
        method-managers/robust/RobustMethodManager.cpp
        method-managers/robust/RobustMethodManager.h
        method-managers/robust/ConfiguredAlgorithm.cpp
        method-managers/robust/ConfiguredAlgorithm.h
        method-managers/AbstractMethodManager.h
        method-managers/robust/CCG_ALD.cpp
        method-managers/robust/CCG_ALD.h
        method-managers/robust/CCG_Farkas.cpp
        method-managers/robust/CCG_Farkas.h
        method-managers/robust/CCG_KKT_SOS1.cpp
        method-managers/robust/CCG_KKT_SOS1.h
        method-managers/robust/CCG_KKT_BigM.cpp
        method-managers/robust/CCG_KKT_BigM.h
        method-managers/robust/SICG_Configuration.h
        method-managers/robust/SICG_Dual.cpp
        method-managers/robust/SICG_Dual.h
        method-managers/robust/SICG_Farkas.cpp
        method-managers/robust/SICG_Farkas.h
        method-managers/robust/SICG_KKT_SOS1.cpp
        method-managers/robust/SICG_KKT_SOS1.h
        method-managers/robust/SICG_KKT_BigM.cpp
        method-managers/robust/SICG_KKT_BigM.h
        method-managers/robust/CCG_MibS.cpp
        method-managers/robust/CCG_MibS.h
        method-managers/robust/CCG_CV.cpp
        method-managers/robust/CCG_CV.h
        method-managers/robust/CG_Indicator.cpp
        method-managers/robust/CG_Indicator.h
        method-managers/milp/MILPMethodManager.cpp
        method-managers/milp/MILPMethodManager.h
        method-managers/milp/Gurobi.cpp
        method-managers/milp/Gurobi.h
        method-managers/milp/GLPK.cpp
        method-managers/milp/GLPK.h
        method-managers/milp/HiGHS.cpp
        method-managers/milp/HiGHS.h
        method-managers/milp/SCIP.cpp
        method-managers/milp/SCIP.h
        method-managers/milp/Cplex.cpp
        method-managers/milp/Cplex.h
        method-managers/milp/JuMP.cpp
        method-managers/milp/JuMP.h
        method-managers/bilevel/BilevelMethodManager.cpp
        method-managers/bilevel/BilevelMethodManager.h
        method-managers/bilevel/Beers.cpp
        method-managers/bilevel/Beers.h
        method-managers/bilevel/MibS.cpp
        method-managers/bilevel/MibS.h
        method-managers/bilevel/KKT_NLP.cpp
        method-managers/bilevel/KKT_NLP.h
        method-managers/bilevel/KKT_SOS1.cpp
        method-managers/bilevel/KKT_SOS1.h
        method-managers/bilevel/KKT_BigM.cpp
        method-managers/bilevel/KKT_BigM.h
        method-managers/bilevel/StrongDuality.cpp
        method-managers/bilevel/StrongDuality.h
        method-managers/bilevel/PADM.cpp
        method-managers/bilevel/PADM.h
        method-managers/robust/Convexification.cpp
        method-managers/robust/Convexification.h
        method-managers/robust/BBBB.cpp
        method-managers/robust/BBBB.h
)
target_link_libraries(idol_cl PRIVATE idol)

find_package(CMR QUIET CONFIG)
set(IDOL_CMR_FOUND ${CMR_FOUND} PARENT_SCOPE)
if(CMR_FOUND)
    target_link_libraries(idol_cl PRIVATE CMR::cmr)
    if(UNIX AND NOT APPLE)
        target_link_libraries(idol_cl PRIVATE m)
    endif()
    target_compile_definitions(idol_cl PRIVATE IDOL_USE_CMR)
    message(STATUS "CMR found: automatic zero-one polytope detection enabled")
else()
    message(STATUS "CMR not found: use --zero-one-polytope to assert a zero-one uncertainty set")
endif()

set(IDOL_BUNDLE_CMR_ROOT "" CACHE PATH "Installed static CMR prefix to include in idol packages")
set(IDOL_BUNDLE_CMR_SOURCE "" CACHE PATH "CMR source tree for the bundled license")
if(IDOL_BUNDLE_CMR_ROOT)
    if(NOT CMR_FOUND OR NOT IDOL_BUNDLE_CMR_SOURCE)
        message(FATAL_ERROR "Bundling CMR requires a found CMR package and IDOL_BUNDLE_CMR_SOURCE")
    endif()
    foreach(path lib/libcmr.a include/cmr lib/cmake/cmr)
        if(NOT EXISTS "${IDOL_BUNDLE_CMR_ROOT}/${path}")
            message(FATAL_ERROR "CMR bundle is missing ${path}")
        endif()
    endforeach()
    if(NOT EXISTS "${IDOL_BUNDLE_CMR_SOURCE}/LICENSE")
        message(FATAL_ERROR "CMR bundle is missing its LICENSE")
    endif()
    install(FILES "${IDOL_BUNDLE_CMR_ROOT}/lib/libcmr.a" DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(DIRECTORY "${IDOL_BUNDLE_CMR_ROOT}/include/cmr" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(DIRECTORY "${IDOL_BUNDLE_CMR_ROOT}/lib/cmake/cmr" DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake)
    install(FILES "${IDOL_BUNDLE_CMR_SOURCE}/LICENSE" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/idol
            RENAME CMR-LICENSE)
    # The Homebrew formula installs bin/, lib/ and include/ from the release tarball.
    install(FILES "${IDOL_BUNDLE_CMR_SOURCE}/LICENSE" DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmr)
endif()

include(FetchContent)

FetchContent_Declare(
        CLI11
        GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
        GIT_TAG v2.6.2
)

FetchContent_MakeAvailable(CLI11)
target_link_libraries(idol_cl PRIVATE CLI11::CLI11)

install(TARGETS idol_cl
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
