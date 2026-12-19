# Adds X-Wing (PQClean ML-KEM-768 + fips202, Monocypher X25519) to the Zephyr `app` target.
set(PQBLE_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
set(PQC ${PQBLE_ROOT}/third_party/pqclean)

set(XWING_SOURCES
  ${PQBLE_ROOT}/xwing/xwing.c
  ${PQBLE_ROOT}/xwing/xwing_rng.c
  ${PQBLE_ROOT}/xwing/xwing_x25519.c
  ${PQBLE_ROOT}/xwing/xwing_mlkem.c
  ${PQC}/common/fips202.c
  ${PQC}/mlkem768/cbd.c
  ${PQC}/mlkem768/indcpa.c
  ${PQC}/mlkem768/kem.c
  ${PQC}/mlkem768/ntt.c
  ${PQC}/mlkem768/poly.c
  ${PQC}/mlkem768/polyvec.c
  ${PQC}/mlkem768/reduce.c
  ${PQC}/mlkem768/symmetric-shake.c
  ${PQC}/mlkem768/verify.c
  ${PQBLE_ROOT}/third_party/monocypher/monocypher.c
)
target_sources(app PRIVATE ${XWING_SOURCES})
target_include_directories(app PRIVATE
  ${PQBLE_ROOT}/xwing ${PQC}/common ${PQC}/mlkem768 ${PQBLE_ROOT}/third_party/monocypher)
# third-party code: keep its warnings out of the way
set_source_files_properties(${XWING_SOURCES} PROPERTIES
  COMPILE_OPTIONS "-Wno-shadow;-Wno-double-promotion;-Wno-sign-compare")

# X25519 / ML-KEM backends (xwing/Kconfig.xwing)
if(CONFIG_XWING_X25519_OBERON OR CONFIG_XWING_MLKEM_OBERON)
  target_link_libraries(app PRIVATE nrfxlib_crypto)
endif()
