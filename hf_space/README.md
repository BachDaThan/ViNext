---
title: ViNext v4.0 Autonomous Evolution
emoji: 🧬
colorFrom: indigo
colorTo: blue
sdk: docker
app_port: 7860
pinned: false
short_description: CPU-ready Zero-API evolution brain (ExpEvolve & CASCADE)
---

# ViNext v4.0 — Autonomous Cloud Evolution Brain

This Docker Space runs the headless background evolution daemon for
[BachDaThan/ViNext](https://github.com/BachDaThan/ViNext) tuned for free-tier
CPU hardware (2 vCPU, 16 GB RAM):

- **3-Way Differential Fuzzing** (C11 Oracle vs Stage 0 vs Self-Hosted Stage 2)
- **Larger Versioned E-Graph** equality saturation
- **Open-Ended Novelty Search** (3-scale path divergence) + **STOKE / MAP-Elites**
- **Recursive Anti-Bloat Distillation** with lossless round-trip verification
- **FIPS 205 `SLH-DSA-SHAKE-128f`** stateless receipts pushed to
  `/receipts_inbox` when `GH_TOKEN` is configured (gracefully skipped otherwise)
- Read-only telemetry status page on port **7860** (no interaction required)

## Hardware setup (including Space 2)

Choose **CPU Basic** in the Space's **Settings → Space hardware**. The application
uses the Docker SDK (`sdk: docker`, `app_port: 7860`); it does not require a GPU.
**ZeroGPU is not compatible with this Docker Space**: the hardware selection is
set in Hugging Face, not by adding a GPU key to this README. Do not copy the
Gradio `app_file: app.py` template over this Docker configuration.

For two deployments, set the Space variables `WORKER_ID=0` on Space 1 and
`WORKER_ID=1` on Space 2. Use `WORKER_ROLE=fast` for a lighter initial run. After
switching hardware, check the build logs and `/api/status`; free CPU Spaces can
sleep, so this deployment does not promise continuous uptime.

## Space Secrets (Settings → Variables and secrets)

| Name | Required | Description |
| --- | --- | --- |
| `GH_TOKEN` | Optional | Fine-grained GitHub PAT with `Contents: Read and write` on `BachDaThan/ViNext` (pushes signed receipts to `/receipts_inbox`). |
| `HF_TOKEN` | Optional | Hugging Face Access Token; when set, `daemon.mjs` automatically attaches `Authorization: Bearer <HF_TOKEN>` to outbound HTTPS requests targeting `huggingface.co` or `hf.co` (including subdomains) to avoid anonymous rate limits, and skips gracefully when unset. |
| `PROOFGRID_SEED` | Optional | Secret seed string so this Space keeps a stable `SLH-DSA-SHAKE-128f` public key across restarts. |
| `GH_REPO` | Optional | Target repo `owner/name` (default: `BachDaThan/ViNext`). |
| `GH_BRANCH` | Optional | Target branch (default: `main`). |
