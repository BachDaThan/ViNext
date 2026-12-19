#!/usr/bin/env bash
set -euo pipefail
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
check() {
    local pattern=$1 output
    shift
    if output=$(env -i PATH="$PATH" VINEXT_ANDROID_SIGNING_POLICY=release "$@" \
        bash scripts/build_android_launcher.sh "$root" "$root/out.apk" 2>&1); then
        echo 'unexpected signing policy success' >&2
        return 1
    fi
    grep -Fq "$pattern" <<< "$output"
    [[ ! -e "$root/out.apk" ]]
}
check 'Android release requires persistent signing'
check 'Android release requires persistent signing' ANDROID_KEY_ALIAS=test-only
check 'Android release certificate pin missing or invalid' ANDROID_KEYSTORE_BASE64=invalid \
    ANDROID_KEYSTORE_PASSWORD=test-only ANDROID_KEY_ALIAS=test-only ANDROID_KEY_PASSWORD=test-only
check 'Invalid Android signing policy' VINEXT_ANDROID_SIGNING_POLICY=invalid
# Complete syntactic configuration reaches SDK checks, not keytool fallback.
check 'Android signing tools are unavailable' ANDROID_KEYSTORE_BASE64=invalid \
    ANDROID_KEYSTORE_PASSWORD=test-only ANDROID_KEY_ALIAS=test-only ANDROID_KEY_PASSWORD=test-only \
    ANDROID_RELEASE_CERT_SHA256="$(printf 'ab%.0s' {1..32})" RUNNER_TEMP="$root"
echo '[android signing] release refuses missing/partial credentials and missing pin before SDK setup'
