cmake_minimum_required(VERSION 3.22.1)
project(vinext_android C)
set(CMAKE_C_STANDARD 11)
set(VINEXT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../..")

add_library(vinext SHARED
    vinext_jni.c
    ${VINEXT_ROOT}/targets/tts_formant.c
    ${VINEXT_ROOT}/targets/audio_codec.c
    ${VINEXT_ROOT}/targets/emit_backends.c
    ${VINEXT_ROOT}/targets/net_tls.c
    ${VINEXT_ROOT}/ai_train/hdc.c
    ${VINEXT_ROOT}/ai_train/hdc_memory.c
    ${VINEXT_ROOT}/graphics_physics/sdf.c
    ${VINEXT_ROOT}/graphics_physics/sdf_wasm.c
    ${VINEXT_ROOT}/security/sha3.c
    ${VINEXT_ROOT}/security/caps_mtd_mfotl_tt.c
    ${VINEXT_ROOT}/security/crash_telemetry.c
    ${VINEXT_ROOT}/core/mem_defrag.c
    ${VINEXT_ROOT}/compression/entropy.c
    ${VINEXT_ROOT}/targets/phantom_launcher.c
)
target_include_directories(vinext PRIVATE ${VINEXT_ROOT})
target_compile_options(vinext PRIVATE -O2 -Wall -Wextra)
target_link_libraries(vinext m)
