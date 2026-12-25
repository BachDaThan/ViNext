cmake_minimum_required(VERSION 3.22.1)
project(vinext_android C)
set(CMAKE_C_STANDARD 11)
set(VINEXT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../..")
if(NOT EXISTS "${VINEXT_ROOT}/targets/phantom_reality.h")
    set(VINEXT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../shared")
endif()

add_library(vinext SHARED
    vinext_jni.c
    ${VINEXT_ROOT}/targets/tts_formant.c
    ${VINEXT_ROOT}/targets/audio_codec.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_common.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_narrative.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_text.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_governor.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_codec.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_fx.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_stft.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_jni.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_minimalloc.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_deadband.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_gate.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_budget.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_stream.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_archetype.c
    ${VINEXT_ROOT}/targets/voice_sdk/vxs_hdc_two_stage.c
    ${VINEXT_ROOT}/core/genspan.c
    ${VINEXT_ROOT}/targets/emit_backends.c
    ${VINEXT_ROOT}/targets/net_url.c
    ${VINEXT_ROOT}/targets/net_tls.c
    ${VINEXT_ROOT}/ai_train/hdc.c
    ${VINEXT_ROOT}/ai_train/hdc_memory.c
    ${VINEXT_ROOT}/graphics_physics/sdf.c
    ${VINEXT_ROOT}/graphics_physics/sdf_wasm.c
    ${VINEXT_ROOT}/security/sha3.c
    ${VINEXT_ROOT}/security/pq_sig.c
    ${VINEXT_ROOT}/security/caps_mtd_mfotl_tt.c
    ${VINEXT_ROOT}/security/mfotl_media.c
    ${VINEXT_ROOT}/security/crash_telemetry.c
    ${VINEXT_ROOT}/core/mem_defrag.c
    ${VINEXT_ROOT}/core/omni_num.c
    ${VINEXT_ROOT}/core/soma_interoception.c
    ${VINEXT_ROOT}/compression/entropy.c
    ${VINEXT_ROOT}/targets/phantom_launcher.c
    ${VINEXT_ROOT}/targets/phantom_voice.c
    ${VINEXT_ROOT}/targets/phantom_media.c
    ${VINEXT_ROOT}/targets/phantom_device.c
    ${VINEXT_ROOT}/targets/phantom_language.c
    ${VINEXT_ROOT}/ai_train/kolmogorov_pager.c
    ${VINEXT_ROOT}/ai_train/seal_bitnet.c
    ${VINEXT_ROOT}/compression/bitnet.c
    ${VINEXT_ROOT}/grammar/layout_flex.c
    ${VINEXT_ROOT}/graphics_physics/ntc.c
    ${VINEXT_ROOT}/graphics_physics/pino.c
)
target_include_directories(vinext PRIVATE ${VINEXT_ROOT})
target_compile_options(vinext PRIVATE -O2 -Wall -Wextra -DVXS_JNI)
# NDK r26 and older default to 4 KB ELF LOAD alignment. Keep native libraries
# loadable on Android devices with 16 KB system pages.
target_link_options(vinext PRIVATE "-Wl,-z,max-page-size=16384")
target_link_libraries(vinext m dl)
