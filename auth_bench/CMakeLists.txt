cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(auth_bench)

set(PQC ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/pqclean)
target_sources(app PRIVATE src/main.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../common/pqble_hs.c
  ${PQC}/common/fips202.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/monocypher/monocypher.c)
target_include_directories(app PRIVATE ${PQC}/common ${CMAKE_CURRENT_SOURCE_DIR}/../common
  ${CMAKE_CURRENT_SOURCE_DIR}/../third_party/monocypher)
target_link_libraries(app PRIVATE nrfxlib_crypto)
