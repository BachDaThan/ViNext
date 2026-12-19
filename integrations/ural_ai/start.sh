#!/usr/bin/env bash
# Usage: bash vinext_worker/start.sh <original Ural-AI command and args>
set -euo pipefail
if [[ $# -eq 0 ]]; then exit 2; fi
if [[ ${URAL_VINEXT_ENABLE:-0} != 1 ]]; then exec env -u VINEXT_WORKER_GH_TOKEN -u VINEXT_WORKER_HF_TOKEN -u VINEXT_WORKER_SEED -u VINEXT_URAL_GEMINI_KEY "$@"; fi
bundle=$(cd -- "$(dirname -- "$0")" && pwd)
python -u "$bundle/worker.py" &
sidecar=$!
# Do not expose dedicated worker credentials to the Ural application.
env -u VINEXT_WORKER_GH_TOKEN -u VINEXT_WORKER_HF_TOKEN -u VINEXT_WORKER_SEED -u VINEXT_URAL_GEMINI_KEY "$@" &
app=$!
stop() {
    kill -TERM "$app" "$sidecar" 2>/dev/null || true
}
trap stop TERM INT
result=0
wait "$app" || result=$?
stop
wait "$sidecar" 2>/dev/null || true
wait "$app" 2>/dev/null || true
exit "$result"
