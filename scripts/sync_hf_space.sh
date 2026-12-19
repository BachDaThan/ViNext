#!/usr/bin/env bash
set -euo pipefail
repo=$1
auth=$2
if [[ ! "$repo" =~ ^[A-Za-z0-9][A-Za-z0-9_.-]*/[A-Za-z0-9][A-Za-z0-9_.-]*$ ]]; then
  exit 2
fi
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
git_hf() { GIT_TERMINAL_PROMPT=0 git -c "http.extraHeader=AUTHORIZATION: basic $auth" "$@"; }
git_hf clone --depth 1 --branch main --quiet "https://huggingface.co/spaces/$repo" "$stage"
# Do not replace a Gradio Space with the legacy Docker sync layout.
if [[ -f "$stage/README.md" ]] && awk '
    NR == 1 && $0 != "---" { exit }
    NR > 1 && /^---[[:space:]]*$/ { exit }
    NR > 1 && /^sdk:[[:space:]]*["\047]?gradio["\047]?[[:space:]]*$/ { found=1 }
    END { exit !found }
' "$stage/README.md"; then
  echo "Refusing Docker sync to Gradio Space $repo; deploy the Gradio bundle separately." >&2
  exit 2
fi
find "$stage" -mindepth 1 -maxdepth 1 ! -name '.git' ! -name '.gitattributes' -exec rm -rf {} +
cp Makefile LICENSE "$stage/"
if [[ -f .dockerignore ]]; then cp .dockerignore "$stage/"; fi
cp -r core compression graphics_physics ai_train security targets grammar scripts hf_space packages "$stage/"
cp hf_space/{Dockerfile,README.md} "$stage/"
git -C "$stage" add -A
if ! git -C "$stage" diff --staged --quiet; then
  git -C "$stage" -c user.name=Genesis-Evolution-Bot -c user.email=bot@infinite-genesis.local \
    commit -qm "sync: ViNext main ${GITHUB_SHA:0:8}"
  git_hf -C "$stage" push --quiet origin HEAD:main
fi
api="https://huggingface.co/api/spaces/$repo"
runtime=$(curl -fsS --max-time 30 -H "Authorization: Bearer $HF_TOKEN" "$api/runtime")
state=$(node -e 'const r = JSON.parse(process.argv[1]); if (typeof r.stage !== "string") process.exit(1); console.log(r.stage)' "$runtime")
echo "HF Space $repo runtime: $state"
if [[ "$state" == SLEEPING ]]; then
  curl -fsS --max-time 30 -X POST -H "Authorization: Bearer $HF_TOKEN" "$api/restart" >/dev/null
fi
printf '### HF Space Sync: `%s` (%s)\n' "$repo" "$state" >> "$GITHUB_STEP_SUMMARY"
