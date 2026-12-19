#!/usr/bin/env bash
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
destination=${1:?usage: stage_ural_sidecar.sh NEW_DIRECTORY}
bash "$root/scripts/stage_gradio_space.sh" "$destination"
cp -- "$root"/integrations/ural_ai/{worker.py,start.sh,propose.py} "$destination/"
