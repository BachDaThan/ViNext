# ViNext v6.0 Omega — Lightweight Multi-Stage Dockerfile for Hugging Face Space
# Tuned for free-tier CPU hardware (2 vCPU, 16 GB RAM), port 7860, non-root UID 1000.

FROM debian:bookworm-slim AS builder
ARG VINEXT_REPO=https://github.com/BachDaThan/ViNext.git
ARG VINEXT_REF=main
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev make ca-certificates git \
    && rm -rf /var/lib/apt/lists/*
# Supports both full-repo context (CI / auto-sync) and standalone hf_space/ upload
# (where only Dockerfile, README.md, daemon.mjs, index.html are present in the Space).
COPY . /ctx/
RUN if [ -f /ctx/Makefile ] && [ -d /ctx/core ]; then \
      mkdir -p /src && \
      cp -r /ctx/Makefile /ctx/core /ctx/compression /ctx/graphics_physics \
            /ctx/ai_train /ctx/security /ctx/targets /ctx/grammar /ctx/hf_space \
            /ctx/mcp /ctx/scripts /ctx/packages /src/; \
    else \
      echo "[docker] Standalone HF Space context detected — cloning ${VINEXT_REPO} (${VINEXT_REF})..."; \
      rm -rf /src && \
      git clone --depth 1 --branch "${VINEXT_REF}" "${VINEXT_REPO}" /src && \
      ([ ! -f /ctx/daemon.mjs ] || cp /ctx/daemon.mjs /src/hf_space/daemon.mjs) && \
      ([ ! -f /ctx/index.html ] || cp /ctx/index.html /src/hf_space/index.html); \
    fi && \
    rm -rf /ctx /src/build /src/.git
WORKDIR /src
RUN set -e; \
    TARGETS="build/genesis_stage0 build/genesis_compiler build/evolve_engine build/proofgrid_node build/genesis_cli build/world_sim build/soph_host"; \
    if [ -f core/vinext_v4_tool.c ]; then TARGETS="$TARGETS build/vinext_v4_tool"; fi; \
    if [ -f core/vinext_omega_tool.c ]; then TARGETS="$TARGETS build/vinext_omega"; fi; \
    if [ -f core/vinext_v14_tool.c ]; then TARGETS="$TARGETS build/vinext_v14_tool"; fi; \
    make -j2 $TARGETS; \
    mkdir -p /out_bins && cp $TARGETS /out_bins/

FROM node:22-bookworm-slim AS runtime
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates git \
    && rm -rf /var/lib/apt/lists/* \
    && id -u node >/dev/null 2>&1 || useradd -m -u 1000 node

WORKDIR /app
RUN mkdir -p /app/build /app/core/selfhost /app/hf_space /tmp/vinext_state \
    && chown -R 1000:1000 /app /tmp/vinext_state

COPY --from=builder --chown=1000:1000 /out_bins/ /app/build/
COPY --from=builder --chown=1000:1000 /src/core/soar_gems.json /src/core/std.vn /app/core/
COPY --from=builder --chown=1000:1000 /src/core/libs /app/core/libs
COPY --from=builder --chown=1000:1000 /src/core/evolve_engine.c /app/core/
COPY --from=builder --chown=1000:1000 /src/scripts /app/scripts
COPY --from=builder --chown=1000:1000 /src/packages /app/packages
COPY --from=builder --chown=1000:1000 /src/grammar /app/grammar
COPY --from=builder --chown=1000:1000 /src/hf_space/daemon.mjs /src/hf_space/dynamic_receipt.mjs /src/hf_space/omni_modules.mjs /src/hf_space/omni_cortex.mjs /src/hf_space/swarm_git.mjs /src/hf_space/index.html /app/hf_space/
# v9.0 OMNI-BRIDGE: daemon.mjs imports ../mcp/server.mjs (MCP/A2A codec bridge)
COPY --from=builder --chown=1000:1000 /src/mcp /app/mcp
# v14.0 OMEGA SOVEREIGN: mcp/server.mjs imports ../security/secret_shield.mjs
# (C2 choke point) — the runtime image must carry the JS mirror too
COPY --from=builder --chown=1000:1000 /src/security/*.mjs /app/security/

USER 1000
ENV HOST=0.0.0.0 \
    PORT=7860 \
    BIN_DIR=/app/build \
    STATE_DIR=/tmp/vinext_state \
    FUZZ_CASES=1200 \
    STANDALONE_CASES=60 \
    STOKE_ITERS=80000 \
    NOVELTY_STEPS=35000 \
    WORLD_EPISODES=120 \
    CYCLE_REST_MS=25000

EXPOSE 7860
CMD ["node", "/app/hf_space/daemon.mjs"]
