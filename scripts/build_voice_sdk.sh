#!/usr/bin/env bash
# Build the real C11 voice SDK.  Android builds fail closed when an NDK is not
# supplied; they never substitute a host binary or report a skipped build as a pass.
set -euo pipefail
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
mkdir -p build
CC=${CC:-cc}
API=${ANDROID_API:-24}
SDK_SOURCES=(
  targets/voice_sdk/vxs_common.c
  targets/voice_sdk/vxs_narrative.c
  targets/voice_sdk/vxs_text.c
  targets/voice_sdk/vxs_governor.c
  targets/voice_sdk/vxs_codec.c
  targets/voice_sdk/vxs_fx.c
  targets/voice_sdk/vxs_stft.c
  targets/voice_sdk/vxs_minimalloc.c
  targets/voice_sdk/vxs_deadband.c
  targets/voice_sdk/vxs_gate.c
  targets/voice_sdk/vxs_budget.c
  targets/voice_sdk/vxs_stream.c
  targets/voice_sdk/vxs_archetype.c
  targets/voice_sdk/vxs_hdc_two_stage.c
)
DEPS=(core/genspan.c ai_train/hdc.c security/sha3.c security/pq_sig.c)
COMMON=(-std=c11 -O2 -Wall -Wextra -Werror -fPIC -I.)

if [[ ${1:-} != --android ]]; then
  "$CC" "${COMMON[@]}" -shared -Wl,--no-undefined \
    "${SDK_SOURCES[@]}" "${DEPS[@]}" -lm -o build/libvinext_voice_sdk.so
  if [[ ${VXS_JNI:-0} == 1 ]]; then
    "$CC" "${COMMON[@]}" -DVXS_JNI -Itests/mobile_stubs -c \
      targets/voice_sdk/vxs_jni.c -o build/voice_sdk_jni.o
  fi
  printf 'native: build/libvinext_voice_sdk.so\n'
  exit 0
fi

NDK=${ANDROID_NDK_ROOT:-${ANDROID_NDK:-}}
if [[ -z $NDK || ! -d $NDK/toolchains/llvm/prebuilt ]]; then
  printf 'Android NDK is required for --android (set ANDROID_NDK_ROOT).\n' >&2
  exit 2
fi
HOST_TAG=linux-x86_64
[[ $(uname -s) == Darwin ]] && HOST_TAG=darwin-x86_64
TOOLCHAIN=$NDK/toolchains/llvm/prebuilt/$HOST_TAG/bin
for ABI in arm64-v8a armeabi-v7a; do
  case $ABI in
    arm64-v8a) TARGET=aarch64-linux-android ;;
    armeabi-v7a) TARGET=armv7a-linux-androideabi ;;
  esac
  COMPILER=$TOOLCHAIN/${TARGET}${API}-clang
  if [[ ! -x $COMPILER ]]; then
    printf 'missing Android compiler: %s\n' "$COMPILER" >&2
    exit 2
  fi
  mkdir -p "build/android/$ABI"
  SOURCES=("${SDK_SOURCES[@]}" "${DEPS[@]}" targets/voice_sdk/vxs_jni.c)
  "$COMPILER" "${COMMON[@]}" -DVXS_JNI -D__ANDROID__ -shared \
    -Wl,--no-undefined -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 \
    "${SOURCES[@]}" -lm -o "build/android/$ABI/libvinext_voice_sdk.so"
  printf 'android: build/android/%s/libvinext_voice_sdk.so (16-KiB PT_LOAD alignment flags)\n' "$ABI"
done
