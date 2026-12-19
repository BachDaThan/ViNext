# Add a separate ViNext worker to the Ural-AI Docker Space

This is an opt-in process, **not a replacement for Ural-AI**. The chatbot,
FastAPI routes, Gradio UI, and existing model configuration stay in Ural's
original process. The worker runs CPU-only using the ViNext daemon. It does not
read chat history, invoke Ural's models, change Ural's startup port, or create
a public administration endpoint. A more capable local Cortex is a separate
configuration and should be benchmarked before sharing a host with chat.

1. From ViNext, run `mkdir -p build && bash scripts/stage_ural_sidecar.sh build/vinext_worker`.
   Upload the resulting `vinext_worker/` directory **as a subdirectory** of the
   Ural-AI repo. Do not upload it over the root or replace Ural's `README.md`,
   `app.py`, `requirements.txt` or `Dockerfile` with bundle files.
2. In Ural's existing Dockerfile, add `gcc g++ make cmake nodejs` to its
   existing apt install. Keep system dependencies already used by Ural. Ensure
   the runtime Node version is 22 (same as the ViNext Docker deployment); if
   the base distro has an older Node, install the pinned Node 22 runtime or
   copy it from a `node:22-bookworm-slim` build stage.
3. Keep Ural's original application command and arguments, prefix it with the
   wrapper. For the command observed in Ural-AI at revision `441be9a`:

   ```dockerfile
   CMD ["bash", "vinext_worker/start.sh", "uvicorn", "app:app", "--host", "0.0.0.0", "--port", "7860", "--workers", "1", "--timeout-keep-alive", "75"]
   ```

4. Deploy with `URAL_VINEXT_ENABLE=0` or unset first and check existing chat and
   features. Then enable with `URAL_VINEXT_ENABLE=1`. Keep `WORKER_ID=1` distinct
   from Space 1; disable the old standalone worker 1 before enabling this one.
   Start with `WORKER_ROLE=fast`. The worker runs at lower process priority and
   sleeps five minutes between cycles by default. Measure chat latency before
   trying `deep`; the chatbot and worker still share CPU and RAM.
5. Optional Ural Space secrets for the worker only: `VINEXT_WORKER_GH_TOKEN`
   for GitHub receipts, `VINEXT_WORKER_HF_TOKEN` for authenticated HF access,
   and `VINEXT_WORKER_SEED` for signing identity. The worker does not reuse
   the chatbot's `GH_TOKEN`, `HF_TOKEN`, or `PROOFGRID_SEED`. The wrapper removes
   these three dedicated variables from the chatbot process environment.
   Default receipt target remains `BachDaThan/ViNext` / `main`.
6. The sidecar's daemon binds only `127.0.0.1:17860`. Read Space logs, or use
   `curl http://127.0.0.1:17860/api/status` inside the container. Confirm both
   that Ural serves chat on `7860` and that worker 1 finishes a cycle. If shared
   resource use is too high, set `URAL_VINEXT_ENABLE=0` and restart; the wrapper
   then executes the original command. Do not add Ural-AI to `HF_SPACE_REPO`,
   which is for ViNext-only Docker deployments.

Optional local inference is documented in ViNext's `hf_space_gradio/README.md`.
Any bucket-backed Cortex provisioning requires a runtime bucket mount and
`huggingface_hub` in the Ural Python environment. Keep model storage separate
from chatbot state. This integration has not been deployed to the actual Ural
Space and does not establish that its current model makes ViNext more creative.

## Use Ural's existing model path instead of a ViNext local model

Set the **Space secret** `VINEXT_URAL_GEMINI_KEY` for the worker. The bridge
imports Ural's existing `ural_gemini_brain.call_gemini` from the Space root,
without importing `app.py`. It uses the same model integration as Ural but a
separate worker credential and no chat history. Prefer a dedicated provider
key/quota. The backend still needs its normal Python dependencies (including
`openai` and `requests`) from the Ural image. The wrapper removes the worker
key from the chatbot's environment. Without a worker key, use C11 proposals;
this deployment does not build llama.cpp, download GGUF, or require a model
bucket.

The provider receives only task-domain descriptions and bounded numeric
archive/repeat summaries, not chat history, tokens, or file contents. A call
is bounded to 30 seconds by the daemon and a short token budget by the Ural
adapter. Output is parsed independently on both sides; only allowlisted
`domain:seed` plans enter the existing ViNext oracles. No general Ural tool
execution, source changes, or PR generation is exposed to the model. Current
repo guidance is a curated oracle catalog and convergence counters, not a
full search of the repository by Ural's tools.

### Reuse Ural's configured provider pool (optional)

Instead of creating a dedicated key, leave `VINEXT_URAL_GEMINI_KEY` unset and set
`VINEXT_URAL_SHARED_AI=1`. The worker calls Ural's existing
`call_free_brain_cascade` with no chat history. Only the existing generation
key families `GEMINI_API_KEY`, `GROQ_KEY`, `MISTRAL_KEY`, and `CEREBRAS_KEY` (base
or numeric suffixes) are forwarded to that isolated adapter. A dedicated
`VINEXT_URAL_GEMINI_KEY`, if set, takes precedence. No additional key rotation
policy is added by ViNext. The worker starts at most one Ural proposal call
per five minutes per daemon process, with a 30-second deadline; Ural's own
cascade can make more than one provider request within that deadline. Quotas
are still shared with chat and the two processes do not share in-memory quota
tracking. Unset the opt-in if chat is affected.

Search credentials and general sandbox tools are not forwarded. Model output
remains a finite `domain:seed` plan; shell commands, source code and URLs are
rejected. This is not unrestricted access to all Ural tools.

### Read-only repository context and verification feedback

The Ural prompt includes the versioned `grammar/omni_oracles.json` catalog
shipped with ViNext and per-domain verified/failed totals from the last 24
model-selected tasks in this worker process. The sidecar opens only that fixed
catalog, with a bounded schema and byte count; the model cannot choose paths,
URLs, or arbitrary search queries. The summary resets on restart and does not
imply novelty. Proposed stages still go through the existing fixed-input
ViNext oracles and module verification. No general web-search credentials or
Ural command sandbox are needed for this integration.

### Structured research proposals (opt-in)

Set `VINEXT_URAL_RESEARCH=1` alongside the existing Ural bridge settings. The
bridge asks for a versioned, bounded JSON object with a hypothesis, evidence,
a refutation criterion, and the existing validated stages. The descriptions
are untrusted, never executed, and are not published in receipts or API status.
`omni_cortex.structured_proposals` counts accepted envelopes before duplicate
filtering; it is not a novelty counter. Only stages reach the existing oracles.
Malformed answers fall back to C11; leave the flag off for the legacy format.
This is an envelope for experimentation, not support for new task families,
web search, custom oracles, or automatic patches.
