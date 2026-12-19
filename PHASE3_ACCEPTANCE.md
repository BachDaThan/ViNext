# Phase 3: on-device acceptance checklist

PR #25 validates the local SOPH/AEON implementation, not the connected devices. Keep real hardware de-energized or in read-only mode during protocol checks. HIL telemetry is passive, and neither its CRC nor a checkpoint digest authenticates the sender. Use an authenticated private transport where required.

## HIL: physical endpoint

1. Record the device model, firmware, transport (TCP or raw serial), and serial parameters if applicable. Disable actuation and use the device's read-only telemetry endpoint. Set the descriptor nonblocking before calling `hil_exchange`.
2. Run `make build/test_hil_telemetry && ./build/test_hil_telemetry` for a known-good host baseline. On the device link, request passive telemetry for each supported kernel ID. Log the request/response kernel, sequence, result, and measured latency. Decode version-1 telemetry with `hil_decode_telemetry` and compare each field against an independent device reading. Mark unsupported routes as not tested, not passed.
3. For read-only tests, verify that a bad CRC or incorrect sequence is rejected, and that a disconnected or silent peer meets the configured deadline. Reconnect after an exchange error; do not automatically retry a possibly delivered request. Capture only non-sensitive telemetry and error codes.

## Catom: power gate and flash

1. Record board/OS, storage type, filesystem, and power telemetry units. Use the simulator first. `make build/test_evla_resume && ./build/test_evla_resume` is the known-good pause/resume baseline.
2. Connect board telemetry to the power callback and use a scratch checkpoint path on the target flash filesystem. Trigger a low-power transition at a known step without abrupt power removal. Require a suspension result and no final plan. Verify and save the checkpoint with `hdcmem_snapshot_save`.
3. Restart the process and resume from the file once power is nominal. Compare step, swarm count, shape, final pose metrics and plan bytes with an uninterrupted run of the same seed. Collision counts are segment-local. Verify that truncation or corruption is rejected and does not produce a plan.
4. Measure encode/verify, durable save (`fsync` included), and load/restore separately on the board. Report sample count, p50, p95 and maximum. The prior sub-millisecond result was RAM-only; do not apply it to flash writes. Run any power-loss durability testing on a disposable volume, not production storage.

## Hugging Face: two real Spaces

1. In repository Actions settings, configure `HF_SPACE_REPO` as `owner/space-one,owner/space-two` and set `HF_TOKEN` as an Actions secret with the required repository permissions. Do not expose the token or paste it into chat. Confirm the two Spaces have distinct ViNext `WORKER_ID` values.
2. Let the scheduled main-branch workflow run, or use an authorized manual run on `main`. Check the step summary separately for each Space. A running Space confirms dispatch/sync, **not** wake. For wake acceptance, record an initially `SLEEPING` Space and verify it reaches its expected running stage and healthy `/health` response after the restart request. Repeat for the other Space.
3. Check each daemon's `/api/status` for its expected worker ID, cycle progress, and the SOPH/AEON summaries. Record the workflow run URL and the observed state transition for each Space, not the token.

Do not mark this checklist complete until evidence exists for each required physical route and both Spaces. It does not extend the finite-domain conformance audit into cryptographic certification.
