#!/usr/bin/env bash
# Build, sign, and validate the Phantom Launcher APK for all release ABIs.
# CI may use an ephemeral signer; distribution requires a pinned persistent signer.
set -euo pipefail

ANDROID_PROJECT=${1:?usage: build_android_launcher.sh ANDROID_PROJECT APK_DESTINATION}
APK_DESTINATION=${2:?usage: build_android_launcher.sh ANDROID_PROJECT APK_DESTINATION}
SIGNING_POLICY=${VINEXT_ANDROID_SIGNING_POLICY:-test}
TEMP_ROOT=${RUNNER_TEMP:-${TMPDIR:-/tmp}}
LOG_FILE="$TEMP_ROOT/vinext-android-gradle-$$.log"
SIGNING_DIR=""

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

case "$SIGNING_POLICY" in
    test|release) ;;
    *) fail_with_diagnostic 'Invalid Android signing policy' 'Expected test or release.' ;;
esac
if [[ "$SIGNING_POLICY" == release ]]; then
    if [[ -z "${ANDROID_KEYSTORE_BASE64:-}" || -z "${ANDROID_KEYSTORE_PASSWORD:-}" ||
        -z "${ANDROID_KEY_ALIAS:-}" || -z "${ANDROID_KEY_PASSWORD:-}" ]]; then
        fail_with_diagnostic 'Android release requires persistent signing' \
            'Configure all four Android keystore secrets. Ephemeral signing is for tests only.'
    fi
    if [[ ! "${ANDROID_RELEASE_CERT_SHA256:-}" =~ ^[[:xdigit:]]{64}$ ]]; then
        fail_with_diagnostic 'Android release certificate pin missing or invalid' \
            'Set ANDROID_RELEASE_CERT_SHA256 to the 64-hex SHA-256 digest of the existing trusted distribution certificate.'
    fi
fi

if [[ ! -d "$ANDROID_PROJECT" ]]; then
    fail_with_diagnostic \
        'Android launcher project missing' \
        "Expected Android project directory: $ANDROID_PROJECT"
fi

if ! mkdir -p "$TEMP_ROOT"; then
    fail_with_diagnostic 'Android signing temporary directory unavailable' "Cannot create temporary directory: $TEMP_ROOT"
fi
umask 077
SIGNING_DIR=$(mktemp -d "$TEMP_ROOT/vinext-android-signing.XXXXXX") || \
    fail_with_diagnostic 'Android signing temporary directory unavailable' "Cannot create a private temporary directory under $TEMP_ROOT"
cleanup() {
    [[ -z "${SIGNING_DIR:-}" ]] || rm -rf "$SIGNING_DIR"
    rm -f "$LOG_FILE"
}
trap cleanup EXIT

KEYSTORE_PATH="$SIGNING_DIR/release.keystore"
STORE_PASSWORD_FILE="$SIGNING_DIR/keystore.pass"
KEY_PASSWORD_FILE="$SIGNING_DIR/key.pass"
SIGNED_APK="$SIGNING_DIR/vinext-phantom-launcher-signed.apk"
KEYTOOL_LOG="$SIGNING_DIR/keytool.log"
SIGN_LOG="$SIGNING_DIR/apksigner-sign.log"
VERIFY_LOG="$SIGNING_DIR/apksigner-verify.log"

prepare_signing() {
    local configured_secrets=0
    local secret_value
    for secret_value in \
        "${ANDROID_KEYSTORE_BASE64:-}" \
        "${ANDROID_KEYSTORE_PASSWORD:-}" \
        "${ANDROID_KEY_ALIAS:-}" \
        "${ANDROID_KEY_PASSWORD:-}"; do
        if [[ -n "$secret_value" ]]; then
            configured_secrets=$((configured_secrets + 1))
        fi
    done

    if (( configured_secrets == 4 )); then
        SIGNING_MODE=persistent-secrets
        KEY_ALIAS=$ANDROID_KEY_ALIAS
        STORE_PASSWORD=$ANDROID_KEYSTORE_PASSWORD
        KEY_PASSWORD=$ANDROID_KEY_PASSWORD
        if ! printf '%s' "$ANDROID_KEYSTORE_BASE64" | base64 --decode > "$KEYSTORE_PATH"; then
            fail_with_diagnostic \
                'Android keystore secret could not be decoded' \
                'ANDROID_KEYSTORE_BASE64 must contain a valid base64-encoded JKS or PKCS12 keystore.'
        fi
        if [[ ! -s "$KEYSTORE_PATH" ]]; then
            fail_with_diagnostic \
                'Android keystore secret is empty' \
                'ANDROID_KEYSTORE_BASE64 decoded to an empty file; no APK was published.'
        fi
        chmod 600 "$KEYSTORE_PATH"
        printf '%s' "$STORE_PASSWORD" > "$STORE_PASSWORD_FILE"
        printf '%s' "$KEY_PASSWORD" > "$KEY_PASSWORD_FILE"
        printf '[android-signing] Using the persistent keystore supplied by GitHub Secrets.\n'
    elif (( configured_secrets == 0 )); then
        SIGNING_MODE=one-run-fallback
        KEY_ALIAS=vinext-release-fallback
        STORE_PASSWORD=$(od -An -N32 -tx1 /dev/urandom | tr -d '[:space:]')
        if [[ ${#STORE_PASSWORD} -ne 64 ]]; then
            fail_with_diagnostic \
                'Fallback Android keystore password generation failed' \
                'Could not obtain 256 bits of random keystore password material.'
        fi
        KEY_PASSWORD=$STORE_PASSWORD
        printf '%s\n' '::warning title=One-run Android signing fallback::No Android signing secrets were supplied. This APK is signed with a fresh keytool key that will not match later builds. Configure all four ANDROID_KEYSTORE_* secrets before distributing if in-place OTA upgrades are required.'
        if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
            {
                printf '## Android signing: one-run fallback\n\n'
                printf '%s\n\n' 'The APK will be signed and installable, but this fresh key is not reused by later runs. Configure all four `ANDROID_KEYSTORE_*` secrets before distribution to preserve the signer for in-place OTA upgrades.'
            } >> "$GITHUB_STEP_SUMMARY"
        fi
        if ! keytool -genkeypair -noprompt \
            -keystore "$KEYSTORE_PATH" \
            -storetype JKS \
            -alias "$KEY_ALIAS" \
            -keyalg RSA \
            -keysize 2048 \
            -validity 10000 \
            -dname 'CN=ViNext Phantom Launcher, OU=Release, O=ViNext, C=VN' \
            -storepass "$STORE_PASSWORD" \
            -keypass "$KEY_PASSWORD" > "$KEYTOOL_LOG" 2>&1; then
            local keytool_details
            keytool_details=$(tail -n 30 "$KEYTOOL_LOG" 2>/dev/null || true)
            fail_with_diagnostic \
                'Fallback Android keystore generation failed' \
                "keytool could not create the one-run fallback keystore.\n$keytool_details"
        fi
        cat "$KEYTOOL_LOG"
        printf '[android-signing] Generated a fresh one-run fallback keystore with keytool.\n'
        printf '%s' "$STORE_PASSWORD" > "$STORE_PASSWORD_FILE"
        printf '%s' "$KEY_PASSWORD" > "$KEY_PASSWORD_FILE"
    else
        fail_with_diagnostic \
            'Incomplete Android signing secrets' \
            'Set all four secrets (ANDROID_KEYSTORE_BASE64, ANDROID_KEYSTORE_PASSWORD, ANDROID_KEY_ALIAS, ANDROID_KEY_PASSWORD), or leave all four unset to use the one-run fallback. No unsigned APK will be published.'
    fi

    unset ANDROID_KEYSTORE_BASE64 ANDROID_KEYSTORE_PASSWORD ANDROID_KEY_ALIAS ANDROID_KEY_PASSWORD
    unset STORE_PASSWORD KEY_PASSWORD
}

SDK_ROOT=${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}
BUILD_TOOLS="$SDK_ROOT/build-tools/${ANDROID_BUILD_TOOLS_VERSION:-35.0.0}"
APKSIGNER="$BUILD_TOOLS/apksigner"
ZIPALIGN="$BUILD_TOOLS/zipalign"
if [[ -z "$SDK_ROOT" || ! -x "$APKSIGNER" || ! -x "$ZIPALIGN" ]]; then
    fail_with_diagnostic \
        'Android signing tools are unavailable' \
        'Install Android build-tools;35.0.0 and set ANDROID_SDK_ROOT or ANDROID_HOME before building the release APK.'
fi

ELF_READER=""
NDK_READELF="$SDK_ROOT/ndk/${ANDROID_NDK_VERSION:-26.3.11579264}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf"
if [[ -x "$NDK_READELF" ]]; then
    ELF_READER=$NDK_READELF
elif ELF_READER=$(command -v readelf 2>/dev/null); then
    :
else
    fail_with_diagnostic \
        'Android ELF inspection tool is unavailable' \
        'The release runner must provide llvm-readelf from the selected NDK or a host readelf binary.'
fi

prepare_signing
if [[ -n "${GITHUB_OUTPUT:-}" ]]; then
    printf 'signing_mode=%s\n' "$SIGNING_MODE" >> "$GITHUB_OUTPUT"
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

UNSIGNED_APK=$(find "$ANDROID_PROJECT" -type f -path '*/build/outputs/apk/release/*.apk' -print -quit)
if [[ -z "$UNSIGNED_APK" ]]; then
    PROJECT_FILES=$(find "$ANDROID_PROJECT" -type f -print | sort | tail -n 40)
    DETAILS=$(printf 'Gradle succeeded, but no APK matched */build/outputs/apk/release/*.apk. Project files:\n%s' "$PROJECT_FILES")
    fail_with_diagnostic \
        'Android launcher APK not found' \
        "$DETAILS"
fi

if [[ "$SIGNING_MODE" == persistent-secrets ]]; then
    printf '[android-signing] Signing release APK with the persistent GitHub keystore.\n'
else
    printf '[android-signing] Signing release APK with the fresh one-run fallback keystore.\n'
fi
if "$APKSIGNER" sign \
    --ks "$KEYSTORE_PATH" \
    --ks-key-alias "$KEY_ALIAS" \
    --ks-pass "file:$STORE_PASSWORD_FILE" \
    --key-pass "file:$KEY_PASSWORD_FILE" \
    --out "$SIGNED_APK" \
    "$UNSIGNED_APK" > "$SIGN_LOG" 2>&1; then
    cat "$SIGN_LOG"
else
    SIGN_DETAILS=$(cat "$SIGN_LOG" 2>/dev/null || true)
    fail_with_diagnostic \
        'Android launcher APK signing failed' \
        "apksigner could not sign the release APK.\n$SIGN_DETAILS"
fi

if [[ ! -s "$SIGNED_APK" ]]; then
    fail_with_diagnostic \
        'Signed Android launcher APK is missing' \
        'apksigner returned success but did not create a non-empty signed APK.'
fi

if "$APKSIGNER" verify --verbose --print-certs "$SIGNED_APK" > "$VERIFY_LOG" 2>&1; then
    cat "$VERIFY_LOG"
else
    VERIFY_DETAILS=$(cat "$VERIFY_LOG" 2>/dev/null || true)
    fail_with_diagnostic \
        'Android launcher APK signature verification failed' \
        "apksigner verify --verbose rejected the release APK.\n$VERIFY_DETAILS"
fi

# Check the certificate from the verified APK, not a declared keystore alias.
mapfile -t CERTS < <(sed -nE 's/^Signer #[0-9]+ certificate SHA-256 digest: ([[:xdigit:]]{64})$/\1/p' "$VERIFY_LOG")
if [[ ${#CERTS[@]} -ne 1 ]]; then
    fail_with_diagnostic 'Unexpected Android APK signer count' 'Expected exactly one verified APK signer certificate.'
fi
CERT_SHA256=${CERTS[0],,}
if [[ "$SIGNING_POLICY" == release && "$CERT_SHA256" != "${ANDROID_RELEASE_CERT_SHA256,,}" ]]; then
    fail_with_diagnostic 'Android release certificate pin mismatch' \
        'The APK signer does not match the trusted release certificate. Nothing was published.'
fi
if [[ -n "${GITHUB_OUTPUT:-}" ]]; then
    printf 'cert_sha256=%s\n' "$CERT_SHA256" >> "$GITHUB_OUTPUT"
fi

if unzip -tqq "$SIGNED_APK" > "$SIGNING_DIR/unzip-verify.log" 2>&1; then
    :
else
    UNZIP_DETAILS=$(cat "$SIGNING_DIR/unzip-verify.log" 2>/dev/null || true)
    fail_with_diagnostic \
        'Signed Android launcher APK ZIP integrity check failed' \
        "$UNZIP_DETAILS"
fi

if "$ZIPALIGN" -c -P 16 -v 4 "$SIGNED_APK" > "$SIGNING_DIR/zipalign-verify.log" 2>&1; then
    cat "$SIGNING_DIR/zipalign-verify.log"
else
    ALIGN_DETAILS=$(cat "$SIGNING_DIR/zipalign-verify.log" 2>/dev/null || true)
    fail_with_diagnostic \
        'Signed Android launcher APK alignment check failed' \
        "zipalign -c -P 16 -v 4 rejected the APK. Native libraries must be aligned for 16 KB Android pages.\n$ALIGN_DETAILS"
fi

if APK_ENTRIES=$(unzip -Z1 "$SIGNED_APK" 2>&1); then
    :
else
    fail_with_diagnostic \
        'Signed Android launcher APK is not a readable ZIP' \
        "APK path: $SIGNED_APK\nunzip output:\n$APK_ENTRIES"
fi

for ABI in arm64-v8a armeabi-v7a x86_64 x86; do
    if ! grep -Fqx "lib/$ABI/libvinext.so" <<< "$APK_ENTRIES"; then
        NATIVE_ENTRIES=$(grep -E '^lib/[^/]+/libvinext\.so$' <<< "$APK_ENTRIES" || true)
        DETAILS=$(printf 'Expected lib/%s/libvinext.so. Native libraries present:\n%s' "$ABI" "${NATIVE_ENTRIES:-<none>}")
        fail_with_diagnostic \
            "Signed Android launcher APK missing ABI $ABI" \
            "$DETAILS"
    fi
done

EXTRACTED_NATIVE="$SIGNING_DIR/native"
if ! mkdir -p "$EXTRACTED_NATIVE"; then
    fail_with_diagnostic \
        'Could not create Android native-library validation directory' \
        "Temporary directory: $EXTRACTED_NATIVE"
fi
for ABI in arm64-v8a armeabi-v7a x86_64 x86; do
    NATIVE_LIBRARY="$EXTRACTED_NATIVE/$ABI-libvinext.so"
    if ! unzip -p "$SIGNED_APK" "lib/$ABI/libvinext.so" > "$NATIVE_LIBRARY"; then
        fail_with_diagnostic \
            "Could not extract Android launcher native library for $ABI" \
            "Expected APK entry: lib/$ABI/libvinext.so"
    fi
    ELF_REPORT="$SIGNING_DIR/$ABI-elf-program-headers.txt"
    if ! "$ELF_READER" -lW "$NATIVE_LIBRARY" > "$ELF_REPORT" 2>&1; then
        ELF_DETAILS=$(cat "$ELF_REPORT" 2>/dev/null || true)
        fail_with_diagnostic \
            "Android launcher native library for $ABI is not a readable ELF" \
            "$ELF_DETAILS"
    fi
    LOAD_ALIGNMENTS=$(awk '$1 == "LOAD" { print $NF }' "$ELF_REPORT")
    if [[ -z "$LOAD_ALIGNMENTS" ]]; then
        fail_with_diagnostic \
            "Android launcher native library for $ABI has no PT_LOAD segments" \
            "ELF program-header report: $ELF_REPORT"
    fi
    while IFS= read -r ALIGNMENT; do
        if [[ ! "$ALIGNMENT" =~ ^0x[0-9a-fA-F]+$ ]]; then
            fail_with_diagnostic \
                "Android launcher native library for $ABI has an invalid PT_LOAD alignment" \
                "Reported alignment: $ALIGNMENT"
        fi
        ALIGNMENT_VALUE=$((16#${ALIGNMENT#0x}))
        if (( ALIGNMENT_VALUE < 16384 )); then
            fail_with_diagnostic \
                "Android launcher native library for $ABI is not 16 KB page compatible" \
                "PT_LOAD segment alignment $ALIGNMENT is below 0x4000; set the NDK linker max-page-size to 16384."
        fi
    done <<< "$LOAD_ALIGNMENTS"
    printf '[android] %s libvinext.so PT_LOAD alignment: %s (>= 16 KB)\n' \
        "$ABI" "$(tr '\n' ' ' <<< "$LOAD_ALIGNMENTS" | sed 's/[[:space:]]\+$//')"
done

if ! mkdir -p "$(dirname "$APK_DESTINATION")" || ! cp "$SIGNED_APK" "$APK_DESTINATION"; then
    DETAILS=$(printf 'Source: %s\nDestination: %s' "$SIGNED_APK" "$APK_DESTINATION")
    fail_with_diagnostic \
        'Could not copy validated Android launcher APK' \
        "$DETAILS"
fi

printf '[android] Signed and verified APK: %s (%s bytes)\n' "$APK_DESTINATION" "$(wc -c < "$APK_DESTINATION" | tr -d '[:space:]')"
printf '[android] Required ABIs present: arm64-v8a, armeabi-v7a, x86_64, x86\n'
printf '[android] Signing mode: %s\n' "$SIGNING_MODE"
