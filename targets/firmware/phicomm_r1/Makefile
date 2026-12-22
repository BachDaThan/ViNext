# Phicomm R1 (Rockchip RK3229 / Linux ARMv7, ARM64, or native x86-64)
# Usage:
#   make              # native Linux host build
#   make ARCH=armhf   # cross-compile for Phicomm R1 (32-bit ARM Linux)
#   make ARCH=arm64   # cross-compile for 64-bit ARM Linux

ifeq ($(ARCH),armhf)
  CC := arm-linux-gnueabihf-gcc
else ifeq ($(ARCH),arm64)
  CC := aarch64-linux-gnu-gcc
else
  CC ?= gcc
endif

CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror
LDFLAGS := -lm -ldl -pthread
OUT ?= vinext-r1

SRCS := r1_daemon.c r1_config.c r1_audio.c \
        ../../net_url.c ../../net_tls.c ../../json_gemini.c ../../audio_codec.c \
        ../../tts_formant.c ../../emit_backends.c \
        ../../../ai_train/hdc.c ../../../ai_train/hdc_memory.c \
        ../../../ai_train/kolmogorov_pager.c ../../../ai_train/seal_bitnet.c \
        ../../../compression/bitnet.c ../../../compression/entropy.c \
        ../../../core/mem_defrag.c ../../../core/omni_num.c \
        ../../../core/soma_interoception.c ../../../grammar/layout_flex.c \
        ../../../graphics_physics/ntc.c ../../../graphics_physics/pino.c \
        ../../../graphics_physics/sdf.c \
        ../../../security/mfotl_media.c ../../../security/sha3.c \
        ../../phantom_launcher.c ../../phantom_voice.c ../../phantom_media.c \
        ../../phantom_device.c ../../phantom_language.c

all: $(OUT)

$(OUT): $(SRCS)
	$(CC) $(CFLAGS) $(SRCS) $(LDFLAGS) -o $(OUT)

clean:
	rm -f $(OUT)
