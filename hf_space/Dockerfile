# ViNext v3.1 — Lightweight Multi-Stage Dockerfile for Hugging Face Space
# Tuned for free-tier CPU hardware (2 vCPU, 16 GB RAM), port 7860, non-root UID 1000.

FROM debian:bookworm-slim AS builder
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev make ca-certificates \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY Makefile ./
COPY core ./core
COPY compression ./compression
COPY graphics_physics ./graphics_physics
COPY ai_train ./ai_train
COPY security ./security
COPY targets ./targets
COPY grammar ./grammar
RUN make -j2 build/genesis_stage0 build/genesis_compiler build/evolve_engine build/proofgrid_node build/genesis_cli build/world_sim

FROM node:22-bookworm-slim AS runtime
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && id -u node >/dev/null 2>&1 || useradd -m -u 1000 node

WORKDIR /app
RUN mkdir -p /app/build /app/core/selfhost /app/hf_space /tmp/vinext_state \
    && chown -R 1000:1000 /app /tmp/vinext_state

COPY --from=builder --chown=1000:1000 /src/build/genesis_stage0 /app/build/
COPY --from=builder --chown=1000:1000 /src/build/genesis_compiler /app/build/
COPY --from=builder --chown=1000:1000 /src/build/evolve_engine /app/build/
COPY --from=builder --chown=1000:1000 /src/build/proofgrid_node /app/build/
COPY --from=builder --chown=1000:1000 /src/build/genesis_cli /app/build/
COPY --from=builder --chown=1000:1000 /src/build/world_sim /app/build/
COPY --chown=1000:1000 core/soar_gems.json /app/core/
COPY --chown=1000:1000 core/std.vn /app/core/
COPY --chown=1000:1000 hf_space/daemon.mjs hf_space/index.html /app/hf_space/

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
