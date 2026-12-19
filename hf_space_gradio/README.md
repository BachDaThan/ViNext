---
title: ViNext Space 2 - AEON CPU Lab
emoji: 🧪
colorFrom: blue
colorTo: indigo
sdk: gradio
sdk_version: "5.49.1"
app_file: app.py
pinned: false
---

# ViNext Space 2 — Gradio

Runs the real C ViNext AEON curriculum on demand, using **CPU only**. This is a
Gradio deployment. CPU Basic is supported; on ZeroGPU the app registers an
unused `@spaces.GPU` startup marker. The Submit callback is not decorated, never
calls the marker, and runs the native CPU workload with GPU visibility disabled.
Unlike Space 1, it does not run a daemon, push receipts, or need secrets.

Deploy with the **Gradio bundle** from this repo, not just `app.py`: the C source
and Makefile must be at the Space root too. See the root ViNext README for the
bundle command. In an existing Space, replace root README and remove obsolete
Docker entry files. On the App tab, press **Submit** with seed `42`; success
returns JSON with `worker_id: 1`, `compute: CPU`, and `report.archive`.
