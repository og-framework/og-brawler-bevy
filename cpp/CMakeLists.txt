# SPDX-License-Identifier: BUSL-1.1
# docs/OgbBuild-rationale.md

cmake_minimum_required(VERSION 3.20)
project(OGBrawlerBevy CXX)

option(OGB_BUILD_TESTS "Build og-brawler-bevy's own C++ tests (Catch2)" OFF)
set(OGB_CATCH2_DIR "" CACHE PATH "Directory holding catch_amalgamated.hpp and catch_amalgamated.cpp (Catch2 v3); empty uses third_party/catch2")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options(/Zc:preprocessor /utf-8 /bigobj)
endif()
add_compile_definitions(OG_STANDALONE_BUILD)

if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    add_compile_options(/fp:precise)
elseif(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    add_compile_options(/fp:precise /clang:-ffp-contract=off)
else()
    add_compile_options(-ffp-contract=off)
endif()

foreach(flags_var IN ITEMS CMAKE_CXX_FLAGS CMAKE_CXX_FLAGS_RELEASE CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELWITHDEBINFO CMAKE_CXX_FLAGS_MINSIZEREL)
    if("${${flags_var}}" MATCHES "[/-]arch:|[/-]fp:(fast|strict|contract)|-march=|-mavx|-mfma|-ffast-math")
        message(FATAL_ERROR "og-brawler-bevy: ${flags_var} holds '${${flags_var}}'. Every target builds with /fp:precise "
            "and no /arch, as Unreal's modules do")
    endif()
endforeach()

file(REAL_PATH "${CMAKE_CURRENT_SOURCE_DIR}/.." OGB_REPO_ROOT)
include(cmake/OgbSourceMap.cmake)
ogb_resolve_sources("${OGB_REPO_ROOT}" "${CMAKE_CURRENT_SOURCE_DIR}/source_map.txt")

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")

add_subdirectory("${OGB_DIR_og_simulation}/glm" glm EXCLUDE_FROM_ALL)
add_subdirectory("${OGB_DIR_og_simulation}/OGSimulation" og_simulation EXCLUDE_FROM_ALL)
add_subdirectory("${OGB_DIR_og_simulation}/og-tickdriver" og_tickdriver EXCLUDE_FROM_ALL)
add_subdirectory("${OGB_DIR_og_simulation_jolt}" og_simulation_jolt EXCLUDE_FROM_ALL)
add_subdirectory("${OGB_DIR_og_net}" og_net EXCLUDE_FROM_ALL)
add_subdirectory("${OGB_DIR_og_sim_session}" og_sim_session_repo EXCLUDE_FROM_ALL)
add_subdirectory("${OGB_DIR_og_brawler}/OGBrawler" og_brawler EXCLUDE_FROM_ALL)

add_library(og_brawler_capi STATIC capi/OgbCapi.cpp capi/BrawlerBevyTraits.h capi/OgbWorldStream.h "${OGB_REPO_ROOT}/include/og_brawler.h")
target_include_directories(og_brawler_capi PUBLIC "${OGB_REPO_ROOT}/include")
target_link_libraries(og_brawler_capi PUBLIC
    og_brawler og_sim_host_std og_sim_host og_sim_session og_sim_net og_net og_simulation_jolt og_jolt_physics og_tickdriver
    og_simulation)
target_compile_definitions(og_brawler_capi PRIVATE OG_CHECKS_LIVE)
if(MSVC)
    target_compile_options(og_brawler_capi PRIVATE /GR- /EHs-c- /wd4577)
    target_compile_definitions(og_brawler_capi PRIVATE _HAS_EXCEPTIONS=0)
else()
    target_compile_options(og_brawler_capi PRIVATE -fno-rtti -fno-exceptions)
endif()

if(OGB_BUILD_TESTS)
    if(OGB_CATCH2_DIR STREQUAL "")
        set(OGB_CATCH2_SOURCE_DIR "${OGB_REPO_ROOT}/third_party/catch2")
    else()
        set(OGB_CATCH2_SOURCE_DIR "${OGB_CATCH2_DIR}")
    endif()
    if(NOT EXISTS "${OGB_CATCH2_SOURCE_DIR}/catch_amalgamated.hpp" OR NOT EXISTS "${OGB_CATCH2_SOURCE_DIR}/catch_amalgamated.cpp")
        message(FATAL_ERROR "og-brawler-bevy: ${OGB_CATCH2_SOURCE_DIR} holds no catch_amalgamated.hpp and catch_amalgamated.cpp")
    endif()
    enable_testing()
    add_library(ogb_catch2 STATIC "${OGB_CATCH2_SOURCE_DIR}/catch_amalgamated.cpp")
    target_include_directories(ogb_catch2 PUBLIC "${OGB_CATCH2_SOURCE_DIR}")
    enable_language(C)
    file(GLOB OGB_CAPI_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/capi/tests/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/capi/tests/*.c")
    set(OGB_DRIFT_RIG_SOURCE "${OGB_DIR_og_brawler_tests}/Source/OGBrawlerStdTests/Std/BrawlerDriftRigTest.cpp")
    if(NOT OGB_DIR_og_brawler_tests OR NOT EXISTS "${OGB_DRIFT_RIG_SOURCE}")
        message(FATAL_ERROR "og-brawler-bevy: OGB_BUILD_TESTS compiles og-brawler-tests' drift rig, Source/OGBrawlerStdTests/Std/BrawlerDriftRigTest.cpp, "
            "and og-brawler-tests is missing; clone with --recurse-submodules, or run git submodule update --init")
    endif()
    set_source_files_properties("${OGB_DRIFT_RIG_SOURCE}" PROPERTIES COMPILE_DEFINITIONS WITH_LOW_LEVEL_TESTS=1)
    add_executable(ogb_capi_tests tests/OgbCapiTest.cpp ${OGB_CAPI_TEST_SOURCES} "${OGB_DRIFT_RIG_SOURCE}")
    set_target_properties(ogb_capi_tests PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_include_directories(ogb_capi_tests PRIVATE "${OGB_DIR_og_brawler_tests}/Source/OGBrawlerTests")
    target_link_libraries(ogb_capi_tests PRIVATE og_brawler_capi ogb_catch2)
    add_test(NAME ogb_capi_tests COMMAND ogb_capi_tests "[ogb]")
    add_test(NAME ogb_drift_rig_matches_ubt COMMAND "${CMAKE_COMMAND}" -E env
        "OGB_DRIFT_REFERENCE=${CMAKE_CURRENT_SOURCE_DIR}/capi/tests/BrawlerDriftRigUbtHashes.txt"
        "$<TARGET_FILE:ogb_capi_tests>" "[brawler_drift_hashes]")
endif()
