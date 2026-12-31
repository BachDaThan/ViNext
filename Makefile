CC      := gcc
CFLAGS  := -std=c11 -O2 -Wall -Wextra -Werror
ASAN    := -std=c11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -Wall -Wextra -Werror
BUILD   := build

CORE_LIB := core/cache_blake3.c core/egraph.c core/smt.c core/diff_dataflow.c core/type_effects.c
# v10.1 GENESIS-COSMOS test link set
V101_SRC := core/genesis_cosmos.c core/factions.c core/hlm_dag.c core/scratch_arena.c core/proof_dag.c core/tokcom.c \
            security/secret_shield.c \
            core/evopath.c core/omni_narrative.c core/domain_functor.c core/omni_num.c \
            core/egraph.c core/smt.c core/dgm_archive.c ai_train/omni_lexicon.c \
            ai_train/hdc.c ai_train/hdc_memory.c ai_train/hdc_snapshot.c \
            security/sha3.c security/pq_sig.c security/mfotl_media.c \
            core/society.c core/seed_atlas.c core/ast_opt.c
COMP_LIB := compression/bitnet.c compression/entropy.c compression/tensor_net.c
GRAM_LIB := grammar/parser.c
GP_LIB   := graphics_physics/sdf.c graphics_physics/ntc.c graphics_physics/pino.c ai_train/hdc.c
AI_LIB   := ai_train/ff.c ai_train/mezo.c ai_train/hdc.c
SEC_LIB  := security/sha3.c security/mlkem512.c security/pq_sig.c security/caps_mtd_mfotl_tt.c \
            security/mfotl_media.c security/crash_telemetry.c
TGT_LIB  := targets/emit_backends.c targets/robotics_rt.c targets/proofgrid.c

VOICE_SDK_SRC := targets/voice_sdk/vxs_common.c targets/voice_sdk/vxs_narrative.c \
                 targets/voice_sdk/vxs_text.c targets/voice_sdk/vxs_governor.c \
                 targets/voice_sdk/vxs_codec.c targets/voice_sdk/vxs_fx.c \
                 targets/voice_sdk/vxs_stft.c \
                 targets/voice_sdk/vxs_minimalloc.c targets/voice_sdk/vxs_deadband.c \
                 targets/voice_sdk/vxs_gate.c targets/voice_sdk/vxs_budget.c \
                 targets/voice_sdk/vxs_stream.c targets/voice_sdk/vxs_archetype.c \
                 targets/voice_sdk/vxs_hdc_two_stage.c
VOICE_SDK_DEPS := ai_train/hdc.c security/sha3.c security/pq_sig.c

# ---- v11.0 verification link sets ----------------------------------------
V11_CORE_SRC := core/genspan.c core/epoch_arena.c core/flat_ast.c core/smt.c \
                core/vericode.c core/vericode_cert.c security/sha3.c security/pq_sig.c
V11_VOICE_SRC := targets/voice_sdk/vxs_minimalloc.c targets/voice_sdk/vxs_deadband.c \
                 targets/voice_sdk/vxs_gate.c targets/voice_sdk/vxs_budget.c \
                 targets/voice_sdk/vxs_stream.c targets/voice_sdk/vxs_archetype.c \
                 targets/voice_sdk/vxs_hdc_two_stage.c targets/emit_backends.c ai_train/hdc.c

V2_LIB   := targets/net_url.c targets/net_tls.c targets/json_gemini.c targets/audio_codec.c \
            targets/tts_formant.c targets/emit_backends.c \
            ai_train/hdc.c ai_train/hdc_memory.c

PHANTOM_FEATURE_SRC := targets/phantom_launcher.c targets/phantom_voice.c targets/phantom_media.c \
                       targets/phantom_device.c targets/phantom_language.c core/mem_defrag.c \
                       core/omni_num.c core/soma_interoception.c \
                       ai_train/kolmogorov_pager.c ai_train/seal_bitnet.c compression/bitnet.c \
                       compression/entropy.c grammar/layout_flex.c graphics_physics/ntc.c \
                       graphics_physics/pino.c graphics_physics/sdf.c security/sha3.c security/mfotl_media.c
PHANTOM_SRC := $(PHANTOM_FEATURE_SRC) targets/tts_formant.c targets/audio_codec.c \
               targets/net_url.c targets/net_tls.c targets/emit_backends.c ai_train/hdc.c ai_train/hdc_memory.c

CT_LIB   := security/sha3.c security/caps_mtd_mfotl_tt.c security/crash_telemetry.c

PG_SRC   := targets/proofgrid.c targets/proofgrid_shards.c targets/proofgrid_node.c \
            security/sha3.c security/pq_sig.c compression/entropy.c graphics_physics/sdf.c

WS_SRC   := core/world_sim.c targets/robotics_rt.c $(V2_LIB) \
            graphics_physics/sdf.c graphics_physics/sdf_wasm.c $(COMP_LIB)

V4_SRC   := core/vinext_v4_tool.c core/egraph.c core/smt.c core/type_effects.c \
            core/ffi_runtime.c core/vericode.c core/smocq_cov.c \
            compression/bitnet.c compression/entropy.c \
            graphics_physics/liquid_gpu.c graphics_physics/sdf.c \
            security/heracles.c security/hotpatch.c \
            security/sha3.c security/pq_sig.c ai_train/hdc.c ai_train/hdc_memory.c \
            targets/proofgrid.c targets/proofgrid_shards.c targets/vn_transpile.c

OMEGA_SRC := core/vinext_omega_tool.c core/dgm_archive.c core/mem_defrag.c core/omni_num.c core/soma_interoception.c core/egraph.c core/smt.c \
             ai_train/seal_bitnet.c ai_train/kolmogorov_pager.c ai_train/hdc.c ai_train/hdc_memory.c \
             compression/bitnet.c compression/entropy.c compression/tensor_net.c compression/spec_moe.c \
             grammar/layout_flex.c graphics_physics/holo_engine.c graphics_physics/ntc.c \
             graphics_physics/pino.c graphics_physics/sdf.c \
             security/hotpatch.c security/sha3.c security/pq_sig.c security/caps_mtd_mfotl_tt.c \
             security/mfotl_media.c targets/phantom_launcher.c targets/phantom_voice.c targets/phantom_media.c \
             targets/phantom_device.c targets/phantom_language.c targets/tts_formant.c targets/audio_codec.c \
             targets/net_url.c targets/net_tls.c targets/emit_backends.c targets/proofgrid.c targets/proofgrid_shards.c

V8_SRC    := core/vinext_v8_tool.c \
             core/os_kernel/kernel.c core/os_kernel/mmu_cap.c core/os_kernel/sched_rt.c \
             core/os_kernel/fdt.c core/os_kernel/syscall_posix.c core/os_kernel/phantom_shell.c \
             security/heracles.c security/sha3.c security/pq_sig.c \
             ai_train/hdc.c ai_train/hdc_memory.c \
             compression/bitnet.c compression/entropy.c compression/tensor_net.c \
             graphics_physics/sdf.c graphics_physics/pino.c \
             targets/transcendent_hw.c targets/embodied_vla.c targets/evla_snapshot.c ai_train/hdc_snapshot.c \
             targets/proofgrid.c targets/proofgrid_shards.c

V12_SRC := core/vacuum_sea.c core/hyper_space.c core/world_tree.c core/causal_weaver.c \
           core/multiverse_law.c security/q_entropy.c security/sha3.c security/pq_sig.c core/smt.c

V13_SRC := core/vhsr_router.c security/file_guard.c security/chrono_sandbox.c \
           security/heracles.c core/smocq_cov.c core/egraph.c \
           ai_train/hdc_memory.c ai_train/hdc.c ai_train/hdc_snapshot.c \
           security/mfotl_media.c core/scratch_arena.c $(V12_SRC)

# v14.0 OMEGA SOVEREIGN: secret shield (C1/C2 gate core), approval gate,
# browser actuator on top of the full v13 surface.
V14_SRC := core/vhsr_router.c security/secret_shield.c core/approval_gate.c \
           targets/browser_actuator.c security/chrono_sandbox.c \
           security/heracles.c core/smocq_cov.c core/egraph.c core/omni_num.c \
           ai_train/hdc_memory.c ai_train/hdc.c ai_train/hdc_snapshot.c \
           security/mfotl_media.c core/scratch_arena.c $(V12_SRC)

.PHONY: all os-images bootstrap test asan evolve pack ui portal mcp clean qdice-wasm

all: $(BUILD)/genesis_stage0 $(BUILD)/genesis_compiler $(BUILD)/evolve_engine $(BUILD)/genesis_cli \
     $(BUILD)/vinext_v4_tool $(BUILD)/vinext_omega $(BUILD)/vinext_v8 os-images \
     $(BUILD)/proofgrid_node $(BUILD)/vinext_assistant $(BUILD)/vinext-r1 $(BUILD)/sdf_engine.wasm \
     $(BUILD)/vinext_pack $(BUILD)/world_sim $(BUILD)/test_arm_twin \
     $(BUILD)/test_core $(BUILD)/test_compression $(BUILD)/test_grammar $(BUILD)/test_gp \
     $(BUILD)/test_ai $(BUILD)/test_security $(BUILD)/test_targets $(BUILD)/test_v2_stack \
     $(BUILD)/test_phantom_reality $(BUILD)/test_windows_launcher_wav \
     $(BUILD)/libvinext_voice_sdk.so $(BUILD)/test_voice_sdk $(BUILD)/vinext_v12_tool $(BUILD)/vinext_v13_tool \
     $(BUILD)/vinext_v14_tool

os-images: | $(BUILD)
	$(MAKE) -s -C core/os_kernel all

$(BUILD):
	@mkdir -p $(BUILD)

$(BUILD)/genesis_stage0: core/stage0/genesis0.c | $(BUILD)
	$(CC) $(CFLAGS) $< -o $@

$(BUILD)/genesis_compiler: $(BUILD)/genesis_stage0 core/selfhost/genesis.vn
	./$(BUILD)/genesis_stage0 core/selfhost/genesis.vn -o $(BUILD)/genesis_stage1
	./$(BUILD)/genesis_stage1 core/selfhost/genesis.vn -o $(BUILD)/genesis_stage2
	./$(BUILD)/genesis_stage2 core/selfhost/genesis.vn -o $(BUILD)/genesis_stage3
	cmp $(BUILD)/genesis_stage1 $(BUILD)/genesis_stage2
	cmp $(BUILD)/genesis_stage2 $(BUILD)/genesis_stage3
	cp $(BUILD)/genesis_stage2 $@
	chmod +x $@

$(BUILD)/vinext_v4_tool: $(V4_SRC) core/ffi_runtime.h core/vericode.h core/smocq_cov.h graphics_physics/liquid_gpu.h security/heracles.h security/hotpatch.h targets/vn_transpile.h targets/proofgrid_proto.h | $(BUILD)
	$(CC) $(CFLAGS) -pthread $(filter %.c,$^) -lm -ldl -o $@

$(BUILD)/vinext_omega: $(OMEGA_SRC) core/dgm_archive.h core/mem_defrag.h ai_train/seal_bitnet.h ai_train/kolmogorov_pager.h compression/spec_moe.h grammar/layout_flex.h graphics_physics/holo_engine.h targets/phantom_launcher.h targets/phantom_reality.h targets/phantom_edition.h targets/proofgrid_proto.h security/hotpatch.h | $(BUILD)
	$(CC) $(CFLAGS) -pthread $(filter %.c,$^) -lm -ldl -o $@

$(BUILD)/vinext_v8: $(V8_SRC) core/os_kernel/kernel.h targets/phantom_edition.h security/heracles.h targets/transcendent_hw.h targets/embodied_vla.h targets/proofgrid_proto.h | $(BUILD)
	$(CC) $(CFLAGS) -pthread $(filter %.c,$^) -lm -o $@

EVLA_TEST_SRC := $(filter-out core/vinext_v8_tool.c,$(V8_SRC))

$(BUILD)/test_hil_telemetry: tests/test_hil_telemetry.c targets/hil_telemetry.c targets/hil_hal.c $(EVLA_TEST_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -pthread $^ -lm -o $@

$(BUILD)/test_evla_resume: tests/test_evla_resume.c $(EVLA_TEST_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -pthread $^ -lm -o $@

$(BUILD)/soph_host: targets/soph_host.c core/soph_active.c core/soph_snapshot.c ai_train/hdc_snapshot.c security/sha3.c core/soph_active.h core/soph_snapshot.h ai_train/hdc_memory.h | $(BUILD)
	$(CC) $(CFLAGS) $(filter %.c,$^) -o $@

$(BUILD)/evolve_engine: core/cache_blake3.c core/egraph.c core/smt.c core/diff_fuzz.c core/evolve_engine.c core/dgm_archive.c ai_train/hdc.c ai_train/hdc_memory.c ai_train/seal_bitnet.c compression/bitnet.c security/sha3.c core/evolve_isa.h core/evolve_engine.h core/world_sim.h core/aeon_mspd.h security/aeon_conformance.h | $(BUILD)
	$(CC) $(CFLAGS) $(filter %.c,$^) -lm -o $@

$(BUILD)/proofgrid_node: $(PG_SRC) targets/proofgrid_proto.h core/evolve_isa.h core/world_sim.h security/security.h security/artifact_verify.h | $(BUILD)
	$(CC) $(CFLAGS) -pthread $(filter %.c,$^) -lm -o $@

$(BUILD)/genesis_cli: core/genesis_cli.c core/cache_blake3.c core/smt.c $(GRAM_LIB) targets/emit_backends.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

$(BUILD)/vinext_assistant: targets/vinext_assistant.c $(V2_LIB) $(CT_LIB) | $(BUILD)
	$(CC) $(CFLAGS) -pthread $^ -lm -ldl -o $@

$(BUILD)/vinext_pack: targets/vinext_pack.c targets/ape_packer.c targets/emit_backends.c \
                      core/type_effects.c graphics_physics/sdf.c graphics_physics/sdf_wasm.c security/sha3.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -lm -o $@

$(BUILD)/world_sim: $(WS_SRC) core/world_sim.h | $(BUILD)
	$(CC) $(CFLAGS) -pthread $(filter %.c,$^) -lm -ldl -o $@

$(BUILD)/test_arm_twin: tests/test_arm_twin.c $(CT_LIB) targets/tts_formant.c targets/audio_codec.c \
                        targets/emit_backends.c targets/net_url.c targets/net_tls.c ai_train/hdc.c ai_train/hdc_memory.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -lm -ldl -o $@

$(BUILD)/vinext-r1: targets/firmware/phicomm_r1/r1_daemon.c targets/firmware/phicomm_r1/r1_config.c \
                    targets/firmware/phicomm_r1/r1_audio.c $(V2_LIB) $(PHANTOM_FEATURE_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -pthread $^ -lm -ldl -o $@

$(BUILD)/sdf_wasm_gen: graphics_physics/sdf.c graphics_physics/sdf_wasm.c | $(BUILD)
	$(CC) $(CFLAGS) -DSDF_WASM_MAIN $^ -lm -o $@

$(BUILD)/sdf_engine.wasm: $(BUILD)/sdf_wasm_gen
	./$(BUILD)/sdf_wasm_gen $@

$(BUILD)/test_core: $(CORE_LIB) core/test_core.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

$(BUILD)/test_compression: $(COMP_LIB) compression/test_compression.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -lm -o $@

$(BUILD)/test_grammar: $(GRAM_LIB) grammar/test_grammar.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

$(BUILD)/test_gp: $(GP_LIB) graphics_physics/test_gp.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -lm -o $@

$(BUILD)/test_ai: $(AI_LIB) ai_train/test_ai.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -lm -o $@

$(BUILD)/test_security: $(SEC_LIB) security/test_security.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -o $@

$(BUILD)/test_targets: $(TGT_LIB) security/sha3.c security/pq_sig.c targets/test_targets.c | $(BUILD)
	$(CC) $(CFLAGS) -pthread $^ -lm -o $@

$(BUILD)/test_v2_stack: tests/test_v2_stack.c $(V2_LIB) graphics_physics/sdf.c graphics_physics/sdf_wasm.c | $(BUILD)
	$(CC) $(CFLAGS) -pthread $^ -lm -ldl -o $@

$(BUILD)/test_phantom_reality: tests/test_phantom_reality.c $(PHANTOM_SRC) targets/phantom_reality.h targets/phantom_edition.h | $(BUILD)
	$(CC) $(CFLAGS) -pthread $(filter %.c,$^) -lm -ldl -o $@

$(BUILD)/vinext_windows_launcher_host.o: targets/vinext_windows_launcher.c targets/tts_formant.h targets/audio_codec.h | $(BUILD)
	$(CC) $(CFLAGS) -Dmain=vinext_windows_launcher_host_main -c $< -o $@

$(BUILD)/test_windows_launcher_wav: tests/test_windows_launcher_wav.c $(BUILD)/vinext_windows_launcher_host.o targets/tts_formant.c targets/tts_formant.h targets/audio_codec.h | $(BUILD)
	$(CC) $(CFLAGS) tests/test_windows_launcher_wav.c $(BUILD)/vinext_windows_launcher_host.o targets/tts_formant.c -lm -o $@

$(BUILD)/libvinext_voice_sdk.so: $(VOICE_SDK_SRC) $(VOICE_SDK_DEPS) targets/voice_sdk/vinext_voice_sdk.h | $(BUILD)
	$(CC) $(CFLAGS) -fPIC -shared -Wl,--no-undefined -I. $(VOICE_SDK_SRC) $(VOICE_SDK_DEPS) -lm -o $@

$(BUILD)/test_voice_sdk: tests/test_voice_sdk.c $(VOICE_SDK_SRC) $(VOICE_SDK_DEPS) targets/voice_sdk/vinext_voice_sdk.h | $(BUILD)
	$(CC) $(CFLAGS) -I. tests/test_voice_sdk.c $(VOICE_SDK_SRC) $(VOICE_SDK_DEPS) -lm -o $@

$(BUILD)/test_v11_core: tests/test_v11_core.c $(V11_CORE_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -I. $^ -o $@

$(BUILD)/test_v11_voice: tests/test_v11_voice.c $(V11_VOICE_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -I. $^ -o $@

.PHONY: voice-sdk
voice-sdk: $(BUILD)/libvinext_voice_sdk.so $(BUILD)/test_voice_sdk
	./$(BUILD)/test_voice_sdk
	bash scripts/build_voice_sdk.sh

bootstrap: $(BUILD)/genesis_stage0
	bash tests/verify_bootstrap.sh

# ---- v9.1 VINEXT-OMNI-CAPSULE toolchain (Item 1-3) ---------------------
$(BUILD)/omni_lex: ai_train/omni_lexicon_tool.c ai_train/omni_lexicon.c core/omni_num.c \
		core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c \
		security/sha3.c security/pq_sig.c security/mfotl_media.c | $(BUILD)
	$(CC) $(CFLAGS) $^ -lm -o $@

$(BUILD)/gen_capsule_data: targets/gen_capsule_data.c compression/entropy.c | $(BUILD)
	$(CC) $(CFLAGS) -I. $^ -lm -o $@

$(BUILD)/capsule_data.c: $(BUILD)/gen_capsule_data ai_train/omni_lexicon_seed_v9.txt \
		ai_train/omni_lexicon_seed_v9.txt.pk ai_train/omni_lexicon_seed_v9.txt.slhsig | $(BUILD)
	$(BUILD)/gen_capsule_data ai_train/omni_lexicon_seed_v9.txt \
		ai_train/omni_lexicon_seed_v9.txt.pk ai_train/omni_lexicon_seed_v9.txt.slhsig \
		$@ $(BUILD)/omni_lex_seed.v9l

$(BUILD)/omni_lex_seed.v9l: $(BUILD)/capsule_data.c
	@test -f $@ || $(BUILD)/gen_capsule_data ai_train/omni_lexicon_seed_v9.txt \
		ai_train/omni_lexicon_seed_v9.txt.pk ai_train/omni_lexicon_seed_v9.txt.slhsig \
		$(BUILD)/capsule_data.c $@

$(BUILD)/vinext_omni_capsule: targets/omni_capsule_tool.c $(BUILD)/capsule_data.c \
		core/omni_num.c core/soma_interoception.c ai_train/omni_lexicon.c \
		security/mfotl_media.c ai_train/hdc_memory.c core/egraph.c core/smt.c \
		ai_train/hdc.c security/sha3.c security/pq_sig.c graphics_physics/sdf.c \
		targets/tts_formant.c targets/audio_codec.c | $(BUILD)
	$(CC) $(CFLAGS) -O3 -ffunction-sections -fdata-sections -I. $^ \
		-Wl,--gc-sections -lm -s -o $@

$(BUILD)/offline_delta: targets/offline_delta.c ai_train/omni_lexicon.c core/omni_num.c \
		security/mfotl_media.c core/egraph.c core/smt.c ai_train/hdc.c \
		ai_train/hdc_memory.c security/sha3.c security/pq_sig.c | $(BUILD)
	$(CC) $(CFLAGS) -I. $^ -lm -s -o $@

# Wasm capsule (Item 1): needs the `ziglang` PyPI wheel; CI uses the committed
# copy at .agents/skills/vinext-omni/vinext_omni.component.wasm instead.
$(BUILD)/vinext_omni.component.wasm: targets/omni_wasm_capsule.c targets/wasm_shim.c \
		targets/freestanding/string.h targets/freestanding/stdio.h \
		targets/freestanding/stdlib.h targets/freestanding/math.h \
		targets/freestanding/ctype.h targets/freestanding/time.h \
		targets/freestanding/errno.h targets/freestanding/inttypes.h \
		targets/freestanding/unistd.h core/omni_num.c core/soma_interoception.c \
		ai_train/omni_lexicon.c security/mfotl_media.c ai_train/hdc_memory.c \
		core/egraph.c core/smt.c ai_train/hdc.c security/sha3.c security/pq_sig.c \
		compression/entropy.c scripts/build_omni_wasm.sh | $(BUILD)
	@if [ -x /tmp/zigenv/bin/python ]; then \
		bash scripts/build_omni_wasm.sh; \
	elif python3 -c "import ziglang" 2>/dev/null; then \
		ZIGPY="$$(command -v python3)" bash scripts/build_omni_wasm.sh; \
	else \
		test -f .agents/skills/vinext-omni/vinext_omni.component.wasm || { \
			echo "FATAL: no zig toolchain and no committed wasm artifact" >&2; exit 1; }; \
		cp .agents/skills/vinext-omni/vinext_omni.component.wasm $@; \
		echo "[wasm] zig unavailable — using committed artifact (regenerate: bash scripts/build_omni_wasm.sh)"; \
	fi

$(BUILD)/dist/vinext-omni-capsule.com: $(BUILD)/vinext_omni_capsule \
		$(BUILD)/vinext_pack $(BUILD)/vinext_omni.component.wasm \
		$(BUILD)/omni_lex_seed.v9l | $(BUILD)
	$(BUILD)/vinext_pack --capsule

.PHONY: capsule
capsule: $(BUILD)/dist/vinext-omni-capsule.com $(BUILD)/offline_delta


# ---- ViNext v12.0 OMEGA MULTIVERSE ----
$(BUILD)/vinext_v12_tool: core/vinext_v12_tool.c $(V12_SRC) security/q_entropy.h core/vacuum_sea.h \
                          core/hyper_space.h core/world_tree.h core/causal_weaver.h core/multiverse_law.h | $(BUILD)
	$(CC) $(CFLAGS) -I. core/vinext_v12_tool.c $(V12_SRC) -lm -o $@

$(BUILD)/qdice_wasm_gen: security/q_entropy_wasm.c | $(BUILD)
	$(CC) $(CFLAGS) -DQWASM_MAIN $< -o $@

dist/vinext_qdice.wasm: $(BUILD)/qdice_wasm_gen
	@mkdir -p dist
	./$(BUILD)/qdice_wasm_gen $@

dist/vinext_qdice.h: dist/vinext_qdice.wasm scripts/qdice_header.py
	python3 scripts/qdice_header.py dist/vinext_qdice.wasm dist/vinext_qdice.h


# ---- ViNext v13.0 OMEGA AEGIS & HYPER-SUBSTRATE ----
$(BUILD)/vinext_v13_tool: core/vinext_v13_tool.c core/vhsr_router.c core/vhsr_router.h \
                          security/file_guard.c security/file_guard.h \
                          security/chrono_sandbox.c security/chrono_sandbox.h $(V13_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -I. core/vinext_v13_tool.c $(V13_SRC) -lm -o $@

# ---- ViNext v14.0 OMEGA SOVEREIGN ----
$(BUILD)/vinext_v14_tool: core/vinext_v14_tool.c core/vhsr_router.c core/vhsr_router.h \
                          core/approval_gate.c core/approval_gate.h \
                          security/secret_shield.c security/secret_shield.h \
                          targets/browser_actuator.c targets/browser_actuator.h \
                          core/omni_num.c core/omni_num.h $(V14_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -I. core/vinext_v14_tool.c $(V14_SRC) -lm -o $@

$(BUILD)/test_v14_core: tests/test_v14_core.c $(V14_SRC) | $(BUILD)
	$(CC) $(CFLAGS) -I. tests/test_v14_core.c $(V14_SRC) -lm -o $@

qdice-wasm: dist/vinext_qdice.wasm dist/vinext_qdice.h
	@test $$(wc -c < dist/vinext_qdice.wasm) -lt 30720 || { echo "qdice wasm exceeds 30 KB budget"; exit 1; }
	@echo "[qdice-wasm] dist/vinext_qdice.wasm ($$(wc -c < dist/vinext_qdice.wasm) B, 0 imports) + dist/vinext_qdice.h ready"

test: all $(BUILD)/soph_host $(BUILD)/test_evla_resume $(BUILD)/test_hil_telemetry $(BUILD)/omni_lex $(BUILD)/offline_delta $(BUILD)/vinext_omni_capsule $(BUILD)/dist/vinext-omni-capsule.com $(BUILD)/test_v11_core $(BUILD)/test_v11_voice $(BUILD)/test_v14_core
	bash tests/test_android_signing_policy.sh
	./$(BUILD)/test_hil_telemetry
	$(CC) $(CFLAGS) tests/test_aeon_conformance.c -o $(BUILD)/test_aeon_conformance
	./$(BUILD)/test_aeon_conformance
	$(CC) $(CFLAGS) tests/test_hil_stream.c targets/hil_hal.c targets/hil_stream.c -o $(BUILD)/test_hil_stream
	./$(BUILD)/test_hil_stream
	./$(BUILD)/test_evla_resume
	node tests/test_soph_host.mjs $(BUILD)/soph_host
	$(CC) $(CFLAGS) tests/test_aeon_mspd.c ai_train/hdc.c -lm -o $(BUILD)/test_aeon_mspd
	./$(BUILD)/test_aeon_mspd
	node tests/test_aeon_mspd.mjs $(BUILD)/evolve_engine
	$(CC) $(CFLAGS) tests/test_aeon_snapshot.c core/soph_active.c core/soph_snapshot.c targets/evla_snapshot.c ai_train/hdc_snapshot.c security/sha3.c -o $(BUILD)/test_aeon_snapshot
	./$(BUILD)/test_aeon_snapshot
	$(CC) $(CFLAGS) tests/test_hil_hal.c targets/hil_hal.c -o $(BUILD)/test_hil_hal
	./$(BUILD)/test_hil_hal
	$(CC) $(CFLAGS) tests/test_soph_active.c core/soph_active.c -o $(BUILD)/test_soph_active
	./$(BUILD)/test_soph_active
	bash tests/verify_bootstrap.sh
	./$(BUILD)/test_core
	$(CC) $(CFLAGS) tests/test_omni_num.c core/omni_num.c ai_train/hdc.c security/mfotl_media.c -o $(BUILD)/test_omni_num
	./$(BUILD)/test_omni_num
	$(CC) $(CFLAGS) tests/test_v10_wire.c core/genesis_wire.c ai_train/omni_lexicon.c core/omni_num.c core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_v10_wire
	./$(BUILD)/test_v10_wire
	$(CC) $(CFLAGS) tests/test_v10_hermes.c core/genesis_hermes.c ai_train/omni_lexicon.c core/omni_num.c core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_v10_hermes
	./$(BUILD)/test_v10_hermes
	$(CC) $(CFLAGS) tests/test_v10_narrative.c core/omni_narrative.c core/domain_functor.c ai_train/omni_lexicon.c core/omni_num.c core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_v10_narrative
	./$(BUILD)/test_v10_narrative
	$(CC) $(CFLAGS) tests/test_v10_actuator.c targets/omni_actuator.c core/omni_num.c ai_train/hdc.c ai_train/hdc_memory.c ai_train/seal_bitnet.c compression/bitnet.c security/sha3.c core/egraph.c core/smt.c ai_train/omni_lexicon.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_v10_actuator
	./$(BUILD)/test_v10_actuator
	$(CC) $(CFLAGS) tests/bench_omni_tokens.c targets/omni_actuator.c core/omni_narrative.c core/omni_num.c ai_train/hdc.c ai_train/hdc_memory.c ai_train/seal_bitnet.c compression/bitnet.c security/sha3.c core/egraph.c core/smt.c ai_train/omni_lexicon.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/bench_omni_tokens
	node tests/test_v10_seed.mjs
	node scripts/bench_omni_tokens.mjs --min-saving 15 --out $(BUILD)/bench_omni_tokens.json
	$(CC) $(CFLAGS) tests/test_omni_lexicon.c ai_train/omni_lexicon.c core/omni_num.c core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_omni_lexicon
	./$(BUILD)/test_omni_lexicon
	$(CC) $(CFLAGS) tests/test_dgm_dei.c core/dgm_archive.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c -lm -o $(BUILD)/test_dgm_dei
	./$(BUILD)/test_dgm_dei
	$(CC) $(CFLAGS) tests/test_soma_synesthesia.c ai_train/synesthesia_hdc.c core/soma_interoception.c graphics_physics/sdf.c graphics_physics/pino.c graphics_physics/liquid_gpu.c targets/embodied_vla.c targets/evla_snapshot.c targets/proofgrid.c targets/proofgrid_shards.c targets/transcendent_hw.c ai_train/hdc.c ai_train/hdc_snapshot.c compression/bitnet.c compression/entropy.c compression/spec_moe.c compression/tensor_net.c security/sha3.c security/pq_sig.c -lm -o $(BUILD)/test_soma_synesthesia
	./$(BUILD)/test_soma_synesthesia
	./$(BUILD)/evolve_engine --fast --fuzz 600 --standalone 40 --seed 1337 \
		--compiler $(BUILD)/genesis_compiler --ref-compiler $(BUILD)/genesis_stage0 \
		--regress-dir tests/regressions --fuzz-report $(BUILD)/fuzz_report.json \
		--out $(BUILD)/soar_gems_test.json
	@for f in tests/regressions/*.vn; do [ -e "$$f" ] || break; \
		./$(BUILD)/genesis_stage0 "$$f" -o $(BUILD)/reg_s0 && \
		./$(BUILD)/genesis_compiler "$$f" -o $(BUILD)/reg_s2 && \
		cmp $(BUILD)/reg_s0 $(BUILD)/reg_s2; \
	done
	./$(BUILD)/test_compression
	./$(BUILD)/test_grammar
	node grammar/test_bidi_ui.mjs
	./$(BUILD)/test_gp
	node graphics_physics/test_sdf_wasm.mjs $(BUILD)/sdf_engine.wasm
	./$(BUILD)/test_ai
	./$(BUILD)/test_security
	./$(BUILD)/test_targets
	./$(BUILD)/test_v2_stack
	./$(BUILD)/test_phantom_reality
	./$(BUILD)/test_windows_launcher_wav
	node tests/test_https_gemini.mjs
	node tests/test_r1_portal.mjs
	bash tests/test_esp32_syntax.sh
	! ./$(BUILD)/proofgrid_node selftest 2>/dev/null
	./$(BUILD)/proofgrid_node selftest --opt-in
	rm -f $(BUILD)/pg_ci.trust
	./$(BUILD)/proofgrid_node keygen --seed ci-node --out-key $(BUILD)/pg_ci.key --append-trust $(BUILD)/pg_ci.trust >/dev/null
	./$(BUILD)/proofgrid_node emit-demo --out-dir $(BUILD)/pg_shards >/dev/null
	./$(BUILD)/proofgrid_node solve-shard --opt-in --key $(BUILD)/pg_ci.key --in $(BUILD)/pg_shards/shard_1_mezo.shard --out $(BUILD)/pg_shards/shard_1_mezo.receipt >/dev/null
	./$(BUILD)/proofgrid_node verify --trust $(BUILD)/pg_ci.trust --shard $(BUILD)/pg_shards/shard_1_mezo.shard --receipt $(BUILD)/pg_shards/shard_1_mezo.receipt >/dev/null
	node tests/test_v3_cloud.mjs
	./$(BUILD)/test_arm_twin
	./$(BUILD)/world_sim --seed 20261217 --episodes 180 --out $(BUILD)/world_report.json
	bash scripts/digital_twin.sh --out $(BUILD)/digital_twin_report.json
	node tests/test_v31_suite.mjs
	node tests/test_omni_capsule.mjs
	node tests/test_dynamic_curriculum.mjs $(BUILD)/evolve_engine
	node tests/test_omni_graph.mjs $(BUILD)/evolve_engine
	node tests/test_omni_text.mjs $(BUILD)/evolve_engine
	node tests/test_omni_modules.mjs $(BUILD)/evolve_engine $(BUILD)/proofgrid_node $(BUILD)/genesis_compiler
	node tests/test_omni_cortex.mjs
	node tests/test_abi_wrappers.mjs
	node tests/test_swarm_git.mjs
	node tests/test_civitas.mjs $(BUILD)/evolve_engine
	node tests/test_dynamic_receipt.mjs $(BUILD)/evolve_engine $(BUILD)/proofgrid_node
	node targets/test_wasm.mjs
	node mcp/test_mcp.mjs
	node tests/test_v4_suite.mjs
	node tests/test_v5_suite.mjs
	./$(BUILD)/vinext_omega selftest
	node tests/test_v6_omega_suite.mjs
	./$(BUILD)/vinext_v8 selftest
	node scripts/forge_library.mjs --drivers --inject-bug-demo --out $(BUILD)/driver_forge_report.json >/dev/null
	node tests/test_v8_reality_suite.mjs
	node tests/test_v10_suite.mjs
	$(CC) $(CFLAGS) tests/test_v101_core.c $(V101_SRC) -lm -o $(BUILD)/test_v101_core
	./$(BUILD)/test_v101_core
	$(CC) $(CFLAGS) tests/test_v103_omega.c $(V101_SRC) -lm -o $(BUILD)/test_v103_omega
	./$(BUILD)/test_v103_omega
	$(CC) $(CFLAGS) tests/test_v104_factions.c $(V101_SRC) -lm -o $(BUILD)/test_v104_factions
	./$(BUILD)/test_v104_factions
	$(CC) $(CFLAGS) tests/test_v10_ooc.c ai_train/kolmogorov_pager.c ai_train/hdc.c ai_train/hdc_memory.c compression/entropy.c -lm -o $(BUILD)/test_v10_ooc
	./$(BUILD)/test_v10_ooc
	node tests/test_v101_suite.mjs
	node tests/test_v103_suite.mjs
	node tests/test_v104_suite.mjs
	$(CC) $(CFLAGS) tests/test_v105_hlm.c core/hlm_dag.c ai_train/hdc.c ai_train/hdc_memory.c ai_train/hdc_snapshot.c security/pq_sig.c security/sha3.c security/secret_shield.c core/scratch_arena.c -lm -o $(BUILD)/test_v105_hlm
	./$(BUILD)/test_v105_hlm
	node tests/test_v105_suite.mjs
	./$(BUILD)/test_voice_sdk
	test -s $(BUILD)/libvinext_voice_sdk.so
	./$(BUILD)/test_v11_core
	./$(BUILD)/test_v11_voice
	node tests/test_v11_suite.mjs
	$(CC) $(CFLAGS) -I. tests/test_v12_core.c $(V12_SRC) -lm -o $(BUILD)/test_v12_core
	./$(BUILD)/test_v12_core
	./$(BUILD)/vinext_v12_tool selftest
	$(MAKE) --no-print-directory dist/vinext_qdice.wasm dist/vinext_qdice.h
	node tests/test_v12_suite.mjs $(BUILD)/vinext_v12_tool dist/vinext_qdice.wasm
	$(CC) $(CFLAGS) -I. tests/test_v13_core.c $(V13_SRC) -lm -o $(BUILD)/test_v13_core
	./$(BUILD)/test_v13_core
	./$(BUILD)/vinext_v13_tool selftest
	node tests/test_v13_suite.mjs $(BUILD)/vinext_v13_tool
	./$(BUILD)/test_v14_core
	./$(BUILD)/vinext_v14_tool selftest
	./$(BUILD)/vinext_v14_tool approve-loop
	node tests/test_v14_suite.mjs $(BUILD)/vinext_v14_tool
	@echo "========================================"
	@echo "ALL 9 DIRECTORIES + v4.0 + v5.0 + v6.0 + v8.0 + v11.0 + v12.0 + v13.0 + v14.0 OMEGA-SOVEREIGN: PASS"
	@echo "========================================"

asan: | $(BUILD)
	$(CC) $(ASAN) -pthread tests/test_hil_telemetry.c targets/hil_telemetry.c targets/hil_hal.c $(EVLA_TEST_SRC) -lm -o $(BUILD)/hil_telemetry_asan
	UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/hil_telemetry_asan
	$(CC) $(ASAN) tests/test_hil_stream.c targets/hil_hal.c targets/hil_stream.c -o $(BUILD)/hil_stream_asan
	UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/hil_stream_asan
	$(CC) $(ASAN) -pthread tests/test_evla_resume.c $(EVLA_TEST_SRC) -lm -o $(BUILD)/evla_resume_asan
	UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/evla_resume_asan
	$(CC) -std=c11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -Wall -Wextra -Werror tests/test_aeon_snapshot.c core/soph_active.c core/soph_snapshot.c targets/evla_snapshot.c ai_train/hdc_snapshot.c security/sha3.c -o $(BUILD)/aeon_asan
	UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/aeon_asan
	$(CC) -std=c11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -Wall -Wextra -Werror tests/test_hil_hal.c targets/hil_hal.c -o $(BUILD)/hil_asan
	UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/hil_asan
	$(CC) -std=c11 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -Wall -Wextra -Werror tests/test_soph_active.c core/soph_active.c -o $(BUILD)/soph_asan
	UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/soph_asan
	$(CC) $(ASAN) core/stage0/genesis0.c -o $(BUILD)/genesis_stage0_asan
	UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/genesis_stage0_asan core/selfhost/genesis.vn -o $(BUILD)/s1_asan
	UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/genesis_stage0_asan tests/test_std.vn -o $(BUILD)/tstd_asan
	$(CC) $(ASAN) $(CORE_LIB) core/test_core.c -o $(BUILD)/tc_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/tc_asan
	$(CC) $(ASAN) $(COMP_LIB) compression/test_compression.c -lm -o $(BUILD)/tcomp_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/tcomp_asan
	$(CC) $(ASAN) $(GRAM_LIB) grammar/test_grammar.c -o $(BUILD)/tg_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/tg_asan
	$(CC) $(ASAN) $(GP_LIB) graphics_physics/test_gp.c -lm -o $(BUILD)/tgp_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/tgp_asan
	$(CC) $(ASAN) -DSDF_WASM_MAIN graphics_physics/sdf.c graphics_physics/sdf_wasm.c -lm -o $(BUILD)/sw_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/sw_asan $(BUILD)/sdf_asan.wasm
	$(CC) $(ASAN) $(AI_LIB) ai_train/test_ai.c -lm -o $(BUILD)/tai_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/tai_asan
	$(CC) $(ASAN) $(SEC_LIB) security/test_security.c -o $(BUILD)/ts_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/ts_asan
	$(CC) $(ASAN) -pthread $(TGT_LIB) security/sha3.c security/pq_sig.c targets/test_targets.c -lm -o $(BUILD)/tt_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/tt_asan
	$(CC) $(ASAN) -pthread tests/test_v2_stack.c $(V2_LIB) graphics_physics/sdf.c graphics_physics/sdf_wasm.c -lm -ldl -o $(BUILD)/tv2_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/tv2_asan
	$(CC) $(ASAN) -pthread tests/test_phantom_reality.c $(PHANTOM_SRC) -lm -ldl -o $(BUILD)/tphantom_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/tphantom_asan
	$(CC) $(ASAN) core/cache_blake3.c core/egraph.c core/smt.c core/diff_fuzz.c core/evolve_engine.c core/dgm_archive.c ai_train/hdc.c ai_train/hdc_memory.c ai_train/seal_bitnet.c compression/bitnet.c security/sha3.c -lm -o $(BUILD)/ev_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/ev_asan --fast --fuzz 100 --standalone 10 --seed 99 --compiler $(BUILD)/s1_asan --ref-compiler $(BUILD)/genesis_stage0_asan --out $(BUILD)/ev_asan.json
	$(CC) $(ASAN) tests/test_omni_num.c core/omni_num.c ai_train/hdc.c security/mfotl_media.c -o $(BUILD)/test_omni_num_asan && UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/test_omni_num_asan
	$(CC) $(ASAN) tests/test_v10_wire.c core/genesis_wire.c ai_train/omni_lexicon.c core/omni_num.c core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_v10_wire_asan && UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/test_v10_wire_asan
	$(CC) $(ASAN) tests/test_v10_hermes.c core/genesis_hermes.c ai_train/omni_lexicon.c core/omni_num.c core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_v10_hermes_asan && UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/test_v10_hermes_asan
	$(CC) $(ASAN) tests/test_v10_narrative.c core/omni_narrative.c core/domain_functor.c ai_train/omni_lexicon.c core/omni_num.c core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_v10_narrative_asan && UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/test_v10_narrative_asan
	$(CC) $(ASAN) tests/test_v10_actuator.c targets/omni_actuator.c core/omni_num.c ai_train/hdc.c ai_train/hdc_memory.c ai_train/seal_bitnet.c compression/bitnet.c security/sha3.c core/egraph.c core/smt.c ai_train/omni_lexicon.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_v10_actuator_asan && UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/test_v10_actuator_asan
	$(CC) $(ASAN) tests/test_omni_lexicon.c ai_train/omni_lexicon.c core/omni_num.c core/egraph.c core/smt.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c security/pq_sig.c security/mfotl_media.c -lm -o $(BUILD)/test_omni_lexicon_asan && UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/test_omni_lexicon_asan
	$(CC) $(ASAN) tests/test_dgm_dei.c core/dgm_archive.c ai_train/hdc.c ai_train/hdc_memory.c security/sha3.c -lm -o $(BUILD)/test_dgm_dei_asan && UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/test_dgm_dei_asan
	$(CC) $(ASAN) tests/test_soma_synesthesia.c ai_train/synesthesia_hdc.c core/soma_interoception.c graphics_physics/sdf.c graphics_physics/pino.c graphics_physics/liquid_gpu.c targets/embodied_vla.c targets/evla_snapshot.c targets/proofgrid.c targets/proofgrid_shards.c targets/transcendent_hw.c ai_train/hdc.c ai_train/hdc_snapshot.c compression/bitnet.c compression/entropy.c compression/spec_moe.c compression/tensor_net.c security/sha3.c security/pq_sig.c -lm -o $(BUILD)/test_soma_synesthesia_asan && UBSAN_OPTIONS=halt_on_error=1 ./$(BUILD)/test_soma_synesthesia_asan
	$(CC) $(ASAN) -pthread $(V4_SRC) -lm -ldl -o $(BUILD)/v4_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/v4_asan selftest
	$(CC) $(ASAN) -pthread $(OMEGA_SRC) -lm -o $(BUILD)/omega_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/omega_asan selftest
	$(CC) $(ASAN) -pthread $(V8_SRC) -lm -o $(BUILD)/v8_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/v8_asan selftest
	$(CC) $(ASAN) -pthread $(PG_SRC) -lm -o $(BUILD)/pg_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/pg_asan selftest --opt-in
	UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 node tests/test_dynamic_receipt.mjs $(BUILD)/ev_asan $(BUILD)/pg_asan
	UBSAN_OPTIONS=halt_on_error=1 node tests/test_aeon_mspd.mjs $(BUILD)/ev_asan
	$(CC) $(ASAN) tests/test_v105_hlm.c core/hlm_dag.c ai_train/hdc.c ai_train/hdc_memory.c ai_train/hdc_snapshot.c security/pq_sig.c security/sha3.c security/secret_shield.c core/scratch_arena.c -lm -o $(BUILD)/test_v105_hlm_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v105_hlm_asan
	$(CC) $(ASAN) tests/test_v101_core.c $(V101_SRC) -lm -o $(BUILD)/test_v101_core_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v101_core_asan
	$(CC) $(ASAN) tests/test_v103_omega.c $(V101_SRC) -lm -o $(BUILD)/test_v103_omega_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v103_omega_asan
	$(CC) $(ASAN) tests/test_v104_factions.c $(V101_SRC) -lm -o $(BUILD)/test_v104_factions_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v104_factions_asan
	$(CC) $(ASAN) tests/test_v10_ooc.c ai_train/kolmogorov_pager.c ai_train/hdc.c ai_train/hdc_memory.c compression/entropy.c -lm -o $(BUILD)/test_v10_ooc_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v10_ooc_asan
	$(CC) $(ASAN) -pthread $(WS_SRC) -lm -ldl -o $(BUILD)/ws_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/ws_asan --fast --seed 42 --out $(BUILD)/ws_asan.json
	$(CC) $(ASAN) tests/test_arm_twin.c $(CT_LIB) targets/tts_formant.c targets/audio_codec.c targets/emit_backends.c targets/net_url.c targets/net_tls.c ai_train/hdc.c ai_train/hdc_memory.c -lm -ldl -o $(BUILD)/at_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/at_asan
	$(CC) $(ASAN) targets/vinext_pack.c targets/ape_packer.c targets/emit_backends.c core/type_effects.c graphics_physics/sdf.c graphics_physics/sdf_wasm.c security/sha3.c -lm -o $(BUILD)/vp_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/vp_asan --all --out $(BUILD)/dist_asan >/dev/null
	$(CC) $(ASAN) -I. tests/test_voice_sdk.c $(VOICE_SDK_SRC) $(VOICE_SDK_DEPS) -lm -o $(BUILD)/test_voice_sdk_asan
	UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_voice_sdk_asan
	$(CC) $(ASAN) -I. tests/test_v11_core.c $(V11_CORE_SRC) -o $(BUILD)/test_v11_core_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v11_core_asan
	$(CC) $(ASAN) -I. tests/test_v11_voice.c $(V11_VOICE_SRC) -o $(BUILD)/test_v11_voice_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v11_voice_asan
	$(CC) $(ASAN) -I. tests/test_v12_core.c $(V12_SRC) -lm -o $(BUILD)/test_v12_core_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v12_core_asan
	$(CC) $(ASAN) -I. tests/test_v13_core.c $(V13_SRC) -lm -o $(BUILD)/test_v13_core_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v13_core_asan
	$(CC) $(ASAN) -I. tests/test_v14_core.c $(V14_SRC) -lm -o $(BUILD)/test_v14_core_asan && UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 ./$(BUILD)/test_v14_core_asan
	@echo "ALL ASAN/UBSAN CHECKS PASS"

pack: $(BUILD)/vinext_pack $(BUILD)/vinext_assistant
	./$(BUILD)/vinext_pack --all --out $(BUILD)/dist

evolve: $(BUILD)/evolve_engine $(BUILD)/genesis_compiler $(BUILD)/genesis_stage0
	./$(BUILD)/genesis_compiler --self-test --evolve --anti-bloat
	./$(BUILD)/evolve_engine --fuzz 2500 --standalone 100 --compiler $(BUILD)/genesis_compiler --ref-compiler $(BUILD)/genesis_stage0 --fuzz-report $(BUILD)/fuzz_report.json --regress-dir tests/regressions --out core/soar_gems.json

ui: $(BUILD)/sdf_engine.wasm
	node grammar/bidi_ui_server.mjs

portal: $(BUILD)/vinext-r1
	mkdir -p $(BUILD)/r1_data
	./$(BUILD)/vinext-r1 --bind 0.0.0.0 --port 8080 --config $(BUILD)/r1_data/config.env --db $(BUILD)/r1_data/memory.fdb

mcp: $(BUILD)/genesis_compiler $(BUILD)/genesis_cli $(BUILD)/evolve_engine
	node mcp/server.mjs

clean:
	rm -rf $(BUILD)
