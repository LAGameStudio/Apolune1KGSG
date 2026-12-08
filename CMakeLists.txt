cmake_minimum_required(VERSION 3.16)
project(apolune1k_gsg C)

set(AGSGE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../AGSGE" CACHE PATH "AGSGE repository root")
if(NOT EXISTS "${AGSGE_DIR}/cmake/AGSGECart.cmake")
  message(FATAL_ERROR "Set AGSGE_DIR to an AGSGE checkout (looked in ${AGSGE_DIR})")
endif()
include(${AGSGE_DIR}/cmake/AGSGECart.cmake)

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
gsg_add_cart(apolune1k_gsg src/apolune1k_gsg.c)

set(GSGSIM "" CACHE FILEPATH "gsgsim executable, for tests")
if(GSGSIM)
  enable_testing()
  set(_t ${CMAKE_BINARY_DIR}/test-out)
  add_test(NAME cart_apolune1k_gsg COMMAND ${GSGSIM} --headless 600 --data ${_t}/data --input 3:start --input 20:start
           --input 60:a+up --input 90:a+right --input 120:b --screenshot ${_t}/apolune.bmp $<TARGET_FILE:apolune1k_gsg>)
  add_test(NAME apolune_replay_determinism COMMAND ${CMAKE_COMMAND}
           -DSIM=${GSGSIM} -DCART=$<TARGET_FILE:apolune1k_gsg> -DOUT=${_t}/replay
           -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/replay_check.cmake)
endif()
