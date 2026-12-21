cmake_minimum_required(VERSION 3.22)
project(idol VERSION 0.12.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${idol_SOURCE_DIR}/cmake")
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} "${idol_SOURCE_DIR}/cmake/coin-or")# ----------------------------

set(CMAKE_BUILD_RPATH_USE_ORIGIN TRUE)
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
set(CMAKE_INSTALL_RPATH "$ORIGIN/../lib")

include(GNUInstallDirs)

add_subdirectory(lib)
option(BUILD_CLI "Build the idol_cl command-line interface" ON)
if(BUILD_CLI)
    add_subdirectory(bin)
endif()

set(BUILD_EXAMPLES OFF CACHE BOOL "Build the example targets")
set(BUILD_TESTS OFF CACHE BOOL "Build the test targets")
set(TEST_COVERAGE OFF CACHE BOOL "Build in test coverage mode (must have BUILD_TESTS=ON)")
set(BUILD_DEV OFF CACHE BOOL "Build the development target (advanced users only)")

if (${BUILD_DEV})
    add_subdirectory(dev)
endif()

if (${BUILD_EXAMPLES})
    add_subdirectory(examples)
endif()

if (${BUILD_TESTS})
    enable_testing()
    add_subdirectory(tests)
elseif(${TEST_COVERAGE})
    message(FATAL_ERROR "Must have BUILD_TESTS=YES in order to build code coverage")
endif()

add_custom_target(doc
        COMMAND doxygen Doxyfile.in
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/docs/website
)

############ .DEB GENERATION ##################
if(UNIX AND NOT APPLE)
    include(InstallRequiredSystemLibraries)

    set(CPACK_PACKAGE_NAME "idol")
    set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "idol, a C++ framework for optimization")
    set(CPACK_PACKAGE_VENDOR "Henri Lefebvre")

    set(CPACK_PACKAGE_CONTACT "henri.lefebvre@cnrs.fr")

    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Henri Lefebvre")
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6 (>= 2.31), libstdc++6")

    set(CPACK_DEBIAN_PACKAGE_SECTION "libs")
    set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")

    set(CPACK_GENERATOR "DEB")

    include(CPack)
endif ()
