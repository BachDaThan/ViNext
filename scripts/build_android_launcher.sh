#!/usr/bin/env bash
# Build and validate the unsigned Phantom Launcher APK for all release ABIs.
# Failures are duplicated into a Checks annotation and the step summary so the
# diagnostic survives environments where Actions log archives are unavailable.
set -euo pipefail

ANDROID_PROJECT=${1:?usage: build_android_launcher.sh ANDROID_PROJECT APK_DESTINATION}
APK_DESTINATION=${2:?usage: build_android_launcher.sh ANDROID_PROJECT APK_DESTINATION}
LOG_FILE="${RUNNER_TEMP:-${TMPDIR:-/tmp}}/vinext-android-gradle-$$.log"

workflow_escape_data() {
    local value=$1
    value=${value//%/%25}
    value=${value//$'\r'/%0D}
    value=${value//$'\n'/%0A}
    printf '%s' "$value"
}

workflow_escape_property() {
    local value=$1
    value=$(workflow_escape_data "$value")
    value=${value//:/%3A}
    value=${value//,/%2C}
    printf '%s' "$value"
}

fail_with_diagnostic() {
    local title=$1
    local details=$2
    local exit_code=${3:-1}
    local safe_title safe_details
    safe_title=$(workflow_escape_property "$title")
    safe_details=$(workflow_escape_data "$details")
    printf '::error title=%s::%s\n' "$safe_title" "$safe_details"
    if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
        {
            printf '## %s\n\n' "$title"
            printf '```text\n%s\n```\n' "$details"
        } >> "$GITHUB_STEP_SUMMARY"
    fi
    exit "$exit_code"
}

if [[ ! -d "$ANDROID_PROJECT" ]]; then
    fail_with_diagnostic \
        'Android launcher project missing' \
        "Expected Android project directory: $ANDROID_PROJECT"
fi

set +e
(
    cd "$ANDROID_PROJECT"
    gradle --no-daemon clean assembleRelease --stacktrace --console=plain
) 2>&1 | tee "$LOG_FILE"
GRADLE_STATUS=${PIPESTATUS[0]}
set -e

if (( GRADLE_STATUS != 0 )); then
    FAILURE_SUMMARY=$(awk '/^FAILURE:/{capture=1} capture && /^\* Exception is:/{exit} capture{print}' "$LOG_FILE" | head -n 35)
    ERROR_LINES=$(grep -E '(^|[[:space:]])(error:|fatal error:|CMake Error|ninja: error|ld\.lld: error|FAILED:|Could not resolve|Could not find|No such file or directory|Caused by:|UnknownHostException|ConnectException)' "$LOG_FILE" | tail -n 12 || true)
    if [[ -n "$ERROR_LINES" ]]; then
        DETAILS=$(printf 'Gradle failure summary:\n%s\n\nCompiler/dependency error lines:\n%s' "${FAILURE_SUMMARY:-<not present>}" "$ERROR_LINES")
    else
        DETAILS=$(printf 'Gradle failure summary:\n%s' "${FAILURE_SUMMARY:-$(tail -n 30 "$LOG_FILE")}")
    fi
    if ((${#DETAILS} > 3500)); then
        DETAILS=${DETAILS:0:3500}
    fi
    fail_with_diagnostic \
        "Gradle Android launcher build failed (exit $GRADLE_STATUS)" \
        "$DETAILS" \
        "$GRADLE_STATUS"
fi

APK=$(find "$ANDROID_PROJECT" -type f -path '*/build/outputs/apk/release/*.apk' -print -quit)
if [[ -z "$APK" ]]; then
    PROJECT_FILES=$(find "$ANDROID_PROJECT" -type f -print | sort | tail -n 40)
    DETAILS=$(printf 'Gradle succeeded, but no APK matched */build/outputs/apk/release/*.apk. Project files:\n%s' "$PROJECT_FILES")
    fail_with_diagnostic \
        'Android launcher APK not found' \
        "$DETAILS"
fi

if APK_ENTRIES=$(unzip -Z1 "$APK" 2>&1); then
    :
else
    DETAILS=$(printf 'APK path: %s\nunzip output:\n%s' "$APK" "$APK_ENTRIES")
    fail_with_diagnostic \
        'Android launcher APK is not a readable ZIP' \
        "$DETAILS"
fi

for ABI in arm64-v8a armeabi-v7a x86_64 x86; do
    if ! grep -Fqx "lib/$ABI/libvinext.so" <<< "$APK_ENTRIES"; then
        NATIVE_ENTRIES=$(grep -E '^lib/[^/]+/libvinext\.so$' <<< "$APK_ENTRIES" || true)
        DETAILS=$(printf 'Expected lib/%s/libvinext.so. Native libraries present:\n%s' "$ABI" "${NATIVE_ENTRIES:-<none>}")
        fail_with_diagnostic \
            "Android launcher APK missing ABI $ABI" \
            "$DETAILS"
    fi
done

if ! mkdir -p "$(dirname "$APK_DESTINATION")" || ! cp "$APK" "$APK_DESTINATION"; then
    DETAILS=$(printf 'Source: %s\nDestination: %s' "$APK" "$APK_DESTINATION")
    fail_with_diagnostic \
        'Could not copy validated Android launcher APK' \
        "$DETAILS"
fi

printf '[android] Validated APK: %s (%s bytes)\n' "$APK" "$(wc -c < "$APK" | tr -d '[:space:]')"
printf '[android] Required ABIs present: arm64-v8a, armeabi-v7a, x86_64, x86\n'
printf '[android] Copied release APK to: %s\n' "$APK_DESTINATION"
