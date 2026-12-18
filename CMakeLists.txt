cmake_minimum_required(VERSION 3.24)
project(ParticleDB VERSION 1.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(CTest)
include(FetchContent)
find_package(Threads REQUIRED)
option(PDB_FETCH_DEPS "Download missing test dependencies" OFF)
option(PDB_BUILD_BENCHMARKS "Build measurement tools" OFF)
set(PDB_SANITIZER none CACHE STRING "none, asan or tsan")

function(pdb_dependency package target repo version hash)
  find_package(${package} QUIET)
  if(TARGET ${target})
    return()
  endif()
  set(local "${PROJECT_SOURCE_DIR}/work/deps/${repo}-${version}")
  if(EXISTS "${local}/CMakeLists.txt")
    add_subdirectory("${local}" "${CMAKE_BINARY_DIR}/${repo}" EXCLUDE_FROM_ALL)
  elseif(PDB_FETCH_DEPS)
    FetchContent_Declare(${repo}
      URL "https://codeload.github.com/google/${repo}/zip/refs/tags/v${version}"
      URL_HASH SHA256=${hash} DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(${repo})
  else()
    message(FATAL_ERROR "Install ${package} or set -DPDB_FETCH_DEPS=ON")
  endif()
endfunction()

add_library(particledb_core
  src/common/data.cpp
  src/common/database.cpp
  src/common/options.cpp
  src/execution/aggregate.cpp
  src/execution/eval.cpp
  src/execution/join.cpp
  src/execution/operators.cpp
  src/parallel/execute.cpp
  src/parallel/pool.cpp
  src/plan/logical.cpp
  src/plan/optimizer.cpp
  src/profile/profile.cpp
  src/sql/binder.cpp
  src/sql/parser.cpp
  src/storage/catalog.cpp
  src/storage/csv.cpp
)
target_include_directories(particledb_core PUBLIC include PRIVATE src)
target_link_libraries(particledb_core PUBLIC Threads::Threads)
function(pdb_flags target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic "$<$<CONFIG:Release>:-g>")
    if(PDB_SANITIZER STREQUAL asan)
      set(flag -fsanitize=address,undefined)
    elseif(PDB_SANITIZER STREQUAL tsan)
      set(flag -fsanitize=thread)
    endif()
    if(flag)
      target_compile_options(${target} PRIVATE ${flag} -fno-omit-frame-pointer)
      target_link_options(${target} PRIVATE ${flag})
    endif()
  endif()
endfunction()
pdb_flags(particledb_core)
add_executable(particledb src/cli/main.cpp)
target_link_libraries(particledb PRIVATE particledb_core)
pdb_flags(particledb)
if(BUILD_TESTING)
  set(BUILD_GMOCK OFF CACHE BOOL "")
  pdb_dependency(GTest GTest::gtest_main googletest 1.15.2 f179ec217f9b3b3f3c6e8b02d3e7eda997b49e4ce26d6b235c9053bec9c0bf9f)
  add_executable(particledb_tests
    tests/unit/acceptance.cpp
    tests/unit/aggregate.cpp
    tests/unit/binder.cpp
    tests/unit/csv.cpp
    tests/unit/execution.cpp
    tests/unit/join.cpp
    tests/unit/optimizer.cpp
    tests/unit/options.cpp
    tests/unit/parallel.cpp
    tests/unit/parser.cpp
    tests/unit/profile.cpp
    tests/unit/storage.cpp
  )
  target_include_directories(particledb_tests PRIVATE src tests)
  target_link_libraries(particledb_tests PRIVATE particledb_core GTest::gtest_main)
  pdb_flags(particledb_tests)
  include(GoogleTest)
  gtest_discover_tests(particledb_tests WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    DISCOVERY_MODE PRE_TEST PROPERTIES TIMEOUT 45)
  find_package(Python3 3.10 COMPONENTS Interpreter REQUIRED)
  add_test(NAME cli COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/cli_test.py" $<TARGET_FILE:particledb>)
  add_test(NAME restart COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/tests/integration/create.py"
    $<TARGET_FILE:particledb> WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
  add_test(NAME smoke COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/smoke.py"
    --bin $<TARGET_FILE:particledb>)
  add_test(NAME lessons COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/lessons.py"
    --bin $<TARGET_FILE:particledb>)
  set_tests_properties(smoke lessons PROPERTIES TIMEOUT 90)
endif()

if(MINGW)
  target_link_options(particledb PRIVATE -municode)
endif()

if(PDB_BUILD_BENCHMARKS)
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "")
  set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "")
  pdb_dependency(benchmark benchmark::benchmark benchmark 1.9.1 8a63c9c6adf9e7ce8d0d81f251c47de83efb5e077e147d109fa2045daac8368b)
  add_executable(pdb_bench benchmarks/layout.cpp)
  target_link_libraries(pdb_bench PRIVATE benchmark::benchmark)
  pdb_flags(pdb_bench)
  add_executable(pdb_query_bench benchmarks/query.cpp)
  target_link_libraries(pdb_query_bench PRIVATE particledb_core)
  pdb_flags(pdb_query_bench)
endif()
