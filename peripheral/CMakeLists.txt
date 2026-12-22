cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(pqble_peripheral)

include(${CMAKE_CURRENT_SOURCE_DIR}/../xwing/xwing.cmake)
target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../common)
target_sources(app PRIVATE src/main.c ${CMAKE_CURRENT_SOURCE_DIR}/../common/pqble_hs.c
  ${CMAKE_CURRENT_SOURCE_DIR}/../common/pqble_auth.c)
if(CONFIG_PQBLE_AUTH_SIG_P OR CONFIG_PQBLE_AUTH_SIG_MUTUAL)
  target_link_libraries(app PRIVATE nrfxlib_crypto)
endif()
if(CONFIG_PQBLE_CTRL)
  target_sources(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../common/pqble_ctrl.c)
endif()

if(CONFIG_PQBLE_RF_STATS)
  target_sources(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../common/pqble_rf.c)
endif()
