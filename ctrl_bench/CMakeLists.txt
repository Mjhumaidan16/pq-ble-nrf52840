cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ctrl_bench)

include(${CMAKE_CURRENT_SOURCE_DIR}/../xwing/xwing.cmake)
target_sources(app PRIVATE src/main.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../common/pqble_ctrl.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../common/pqble_hs.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../common/pqble_auth.c)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../common)
target_link_libraries(app PRIVATE nrfxlib_crypto)
