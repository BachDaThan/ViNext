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
