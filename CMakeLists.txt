cmake_minimum_required(VERSION 3.20)
project(cudd_opt C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
enable_testing()
include(ExternalProject)

set(CUDD_PREFIX ${CMAKE_BINARY_DIR}/cudd-install)
file(MAKE_DIRECTORY ${CUDD_PREFIX}/include)

include(ProcessorCount)
ProcessorCount(NPROC)
if(NPROC EQUAL 0)
  set(NPROC 4)
endif()

# CFLAGS=-O2 is intentional: CUDD stays optimized regardless of our
# CMAKE_BUILD_TYPE. On macOS, pass the SDK sysroot explicitly: autoconf
# invokes CC directly, without CMake's implicit -isysroot.
set(CUDD_CFLAGS "-O2")
if(CMAKE_OSX_SYSROOT)
  string(APPEND CUDD_CFLAGS " -isysroot ${CMAKE_OSX_SYSROOT}")
endif()

# NOTE: ExternalProject does not track submodule source changes; after
# updating third_party/cudd, wipe build/ to force rebuild.
# No LDFLAGS/--host propagation: cross-compilation is out of scope.
ExternalProject_Add(cudd_ext
  SOURCE_DIR        ${CMAKE_SOURCE_DIR}/third_party/cudd
  INSTALL_DIR       ${CUDD_PREFIX}
  CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=<INSTALL_DIR>
                    --enable-dddmp --enable-static --disable-shared
                    CC=${CMAKE_C_COMPILER} "CFLAGS=${CUDD_CFLAGS}"
                    AR=${CMAKE_AR} RANLIB=${CMAKE_RANLIB}
  BUILD_COMMAND     make -j${NPROC}
  INSTALL_COMMAND   make install
  BUILD_BYPRODUCTS  ${CUDD_PREFIX}/lib/libcudd.a)

add_library(cudd STATIC IMPORTED GLOBAL)
set_target_properties(cudd PROPERTIES
  IMPORTED_LOCATION ${CUDD_PREFIX}/lib/libcudd.a
  INTERFACE_INCLUDE_DIRECTORIES ${CUDD_PREFIX}/include)
add_dependencies(cudd cudd_ext)

add_library(bdec STATIC
  src/bdec_result.c src/bdec_peel.c src/bdec_partition.c
  src/bdec_dsd.c src/bdec_bidec.c src/bdec_decompose.c
  src/bdec_pattern.c src/bdec_sva.c src/bdec_smt2.c)
target_include_directories(bdec PUBLIC src)
target_link_libraries(bdec PUBLIC cudd m)

add_executable(bdec_cli src/cli/bdec_main.c)
set_target_properties(bdec_cli PROPERTIES OUTPUT_NAME bdec)
target_link_libraries(bdec_cli PRIVATE bdec)

function(bdec_test name)
  add_executable(${name} tests/${name}.c)
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/tests)
  target_link_libraries(${name} PRIVATE bdec)
  add_test(NAME ${name} COMMAND ${name})
endfunction()
add_test(NAME t_cli COMMAND sh ${CMAKE_SOURCE_DIR}/tests/t_cli.sh $<TARGET_FILE:bdec_cli>)
add_test(NAME t_cli_emit COMMAND sh ${CMAKE_SOURCE_DIR}/tests/t_cli_emit.sh $<TARGET_FILE:bdec_cli>)
add_test(NAME t_escalate COMMAND sh ${CMAKE_SOURCE_DIR}/tests/t_escalate.sh $<TARGET_FILE:bdec_cli> ${CMAKE_SOURCE_DIR}/bridge)
add_test(NAME t_golden COMMAND sh ${CMAKE_SOURCE_DIR}/tests/t_golden.sh $<TARGET_FILE:bdec_cli> ${CMAKE_SOURCE_DIR}/tests/golden/expected.sva)

# abc_cutenum BLIF-parsing unit tests run without abc; need only python3
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME t_abc_cutenum_unit
    COMMAND ${Python3_EXECUTABLE} -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/bridge -p "test_*.py")
endif()

bdec_test(t_smoke)
bdec_test(t_result)
bdec_test(t_peel_const)
bdec_test(t_peel_eq)
bdec_test(t_peel_skolem)
bdec_test(t_graph)
bdec_test(t_dsd)
bdec_test(t_bidec)
bdec_test(t_decompose)
bdec_test(t_pattern)
bdec_test(t_sva)
bdec_test(t_smt2)
bdec_test(t_fuzz)
