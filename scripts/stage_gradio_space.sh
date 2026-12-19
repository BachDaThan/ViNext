#!/usr/bin/env bash
# Stage only the sources needed by the CPU runner, into a new directory.
set -euo pipefail
source_root=$(cd -- "$(dirname -- "$0")/.." && pwd)
destination=${1:?usage: stage_gradio_space.sh NEW_DIRECTORY}
mkdir -- "$destination"
cp -- "$source_root/Makefile" "$source_root/LICENSE" "$destination/"
for dir in core ai_train compression security graphics_physics targets grammar hf_space scripts packages; do
    # Explicitly select tracked files: never package local build/cache/secrets.
    git -C "$source_root" ls-files -z -- "$dir" | tar -C "$source_root" --null -T - -cf - | tar -C "$destination" -xf -
done
cp -- "$source_root"/hf_space_gradio/{app.py,cortex_setup.py,README.md,packages.txt} "$destination/"
