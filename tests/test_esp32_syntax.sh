#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
echo "[esp32] Running strict C11 syntax/type check against ESP-IDF v5 API signatures..."
for f in \
    targets/firmware/esp32/main/config_nvs.c \
    targets/firmware/esp32/main/wifi_portal.c \
    targets/firmware/esp32/main/app_main.c \
    targets/json_gemini.c \
    targets/audio_codec.c \
    targets/tts_formant.c \
    ai_train/hdc_memory.c; do
    gcc -fsyntax-only -std=c11 -Wall -Wextra -Werror -Wno-format-truncation \
        -DESP_PLATFORM=1 \
        -I"$ROOT/tests/esp_idf_syntax_stubs" \
        -I"$ROOT/targets/firmware/esp32/main" \
        -I"$ROOT/targets/firmware" \
        -I"$ROOT/targets" \
        -I"$ROOT/ai_train" \
        "$ROOT/$f"
done
echo "[esp32] ALL 7 ESP32 FIRMWARE TRANSLATION UNITS PASSED (0 errors, 0 warnings)"
