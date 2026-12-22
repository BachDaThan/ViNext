#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SOURCES=(
    targets/firmware/esp32/main/config_nvs.c
    targets/firmware/esp32/main/wifi_portal.c
    targets/firmware/esp32/main/app_main.c
    targets/json_gemini.c
    targets/net_url.c
    targets/audio_codec.c
    targets/tts_formant.c
    targets/emit_backends.c
    ai_train/hdc.c
    ai_train/hdc_memory.c
    ai_train/kolmogorov_pager.c
    ai_train/seal_bitnet.c
    compression/bitnet.c
    compression/entropy.c
    core/mem_defrag.c
    core/omni_num.c
    core/soma_interoception.c
    grammar/layout_flex.c
    graphics_physics/ntc.c
    graphics_physics/pino.c
    security/mfotl_media.c
    security/sha3.c
    targets/phantom_launcher.c
    targets/phantom_voice.c
    targets/phantom_media.c
    targets/phantom_device.c
    targets/phantom_language.c
)
echo "[esp32] Running strict C11 syntax/type check against ESP-IDF v5 API signatures..."
for f in "${SOURCES[@]}"; do
    gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -Wno-format-truncation \
        -DESP_PLATFORM=1 \
        -I"$ROOT/tests/esp_idf_syntax_stubs" \
        -I"$ROOT/targets/firmware/esp32/main" \
        -I"$ROOT/targets/firmware" \
        -I"$ROOT/targets" \
        -I"$ROOT/ai_train" \
        -I"$ROOT" \
        "$ROOT/$f"
done
echo "[esp32] ALL ${#SOURCES[@]} ESP32+Phantom FIRMWARE TRANSLATION UNITS PASSED (0 errors, 0 warnings)"
