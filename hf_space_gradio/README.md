---
title: ViNext Space 2 - Autonomous CPU Worker
emoji: 🧪
colorFrom: blue
colorTo: indigo
sdk: gradio
sdk_version: "5.49.1"
app_file: app.py
pinned: false
---

# ViNext Space 2 — Gradio autonomous worker

The Gradio app launches the **same ViNext daemon as Space 1** in the background
and displays read-only status. It is not necessary to press a button to start
an evolution cycle. The worker runs on CPU; the optional ZeroGPU startup marker
is not called. Space sleep still suspends work.

Deploy the **entire Gradio bundle**, not just `app.py`: the Makefile, daemon,
`packages.txt`, and source directories must reach the root of Space 2. The
platform installs native tools and the daemon binaries build on first startup.

| Space setting | Purpose |
| --- | --- |
| `WORKER_ID` variable | Default `1`; must differ from Space 1. |
| `WORKER_ROLE` variable | Default `balanced`; also `fast` or `deep`. |
| `GH_TOKEN` secret | Required **only** to push signed receipts; use a token with Contents write to the target repository. Without it receipts are retained locally. |
| `GH_REPO`, `GH_BRANCH` variables | Default `BachDaThan/ViNext`, `main`. |
| `PROOFGRID_SEED` secret | Optional stable worker signing identity; keep secret. |
| `STATE_DIR` variable | Defaults to `/tmp/vinext-space2` (not assumed durable across restarts). |

Check logs for compilation, then the dashboard for `worker.id`, `cycle`,
`receipts_emitted` and `receipts_pushed`. A push only occurs for an eligible fresh
discovery according to the shared daemon policy. Keep this Space out of the
Docker sync list `HF_SPACE_REPO`.

## Optional local model experiment (CPU only)

Start with **Qwen2.5-Coder-0.5B-Instruct GGUF Q4_K_M** and a compatible Linux
`llama-cli` built for the Space's CPU. Provision both in readable local storage
outside the GitHub source tree. Leave Space 1 unconfigured as a control. In
Space 2 set these two variables to **absolute paths**:

| Variable | Example (after provisioning the files) |
| --- | --- |
| `OMNI_BITNET_CLI` | `/data/vinext/bin/llama-cli` (executable) |
| `OMNI_BITNET_GGUF` | `/data/vinext/models/qwen2.5-coder-0.5b-instruct-q4_k_m.gguf` |

The legacy `BITNET` name does not select a model architecture. The CLI must
support the GGUF and flags in `hf_space/omni_cortex.mjs`. The app does not fetch
or run an arbitrary binary based on a public UI request. If `/data` is not
available, use another known readable directory and plan to restore the files
on rebuild. Without both variables this feature stays off.

Each cycle runs at most one proposal (2 CPU threads, 64 output tokens, 30 s
limit). The dedicated grammar and parser accept up to three distinct `domain:seed` stages, with 32-bit seeds. The prompt contains empty AEON niches as context and recent local proposals; repeated stages, invalid output or errors fall back to C11 seeds. A suite is counted only when each requested stage passes its existing oracle/signing path. Outputs are not chained as inputs across domains. `omni_cortex` in the dashboard reports
attempts, successful proposals, verified modules, fallback cycles and the last
latency. A verified module is not necessarily a new discovery. Compare runs
with equivalent workloads and measure output per hour and coverage before
raising model size. No model is bundled and live GGUF inference is unverified.

### Automatically download and persist the default GGUF

Attach a Hugging Face Storage Bucket **read/write** in Space 2 Settings, for
example mount it at `/data/vinext`, then set the Space variable
`VINEXT_MODEL_BUCKET_MOUNT=/data/vinext`. Do not enter the bucket ID or a web URL
as the variable value. The Space runtime must really mount the bucket; a
regular ephemeral directory is rejected. `HF_TOKEN` is read from Space Secrets
when downloading the model from its original HF model repository. The token is
not a replacement for attaching the private bucket and is not copied into files.

The Space downloads one official Qwen 0.5B Q4_K_M GGUF to the mounted bucket
under `models/vinext-cortex/<model-revision>/`. Restart reuses the local GGUF
when present. The CPU-only `llama-cli` is built from pinned llama.cpp `b6500`
in the Space's local `build/` directory, not executed from the bucket. First
compile can take minutes; a full container rebuild can recompile it. The model
still uses RAM while being read/inferred; only persistent storage replaces the
need to re-download on restart. If provisioning fails, the worker logs the
error type and continues without AI proposals. Providing both manual OMNI
paths takes precedence over automatic setup. Do not mount the same writable
model path to multiple concurrent provisioning instances unless already seeded.
