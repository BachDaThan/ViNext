> **ViNext v10.5 HLM-DAG & INFINITE CONTEXT ENGINE (2026-12-22):** `core/hlm_dag.{h,c}` C11 **0 malloc hot path** (RAM **7.960 ≤8.192 B**) hợp nhất Summary-DAG + H-MEM + Spreading Activation + Bi-temporal MFOTL qua3 tầng **Hot** (5 lượt cuối + hiến pháp137 B nguyên văn) / **Warm** (**626** nút `hlm_node_t` RPN+HDC-2048) / **Cold** (mọi byte -> LZ77+rANS+CRC32+SLH-DSA, store **1.841.136 B**) trên **5.003 sự kiện**: `hlm_expand` khớp SHA-256 **64/64**, max **12,7 µs <1 ms**, tamper event/idx **fail-closed**, bi-temporal **1 conflict +1 backfill +0 drift**. Cặp BPE thật `hlm_session_{verbose,wire}`: **o200k92,04% / cl100k92,03% ≥92%**. Crystal **3.576 B** FAR1+**HLM1** (root sha256 descriptor tái tính hai phía, stamp0x10500001) + tab **HLM-DAG Memory Tree**; cổng **(a)-(f)** xanh,4 worldline B1-B4 + Wormhole.

> **ViNext v10.4 RED QUEEN FACTIONS (2026-12-21):** 4 phe HDC (`The Ascetics/Expansionists/Wardens/Synthesists`) tái cấu trúc dân cư + **12 giải Red Queen** (cược CIVITAS, thưởng SLH-DSA, lãnh thổ Seed Atlas), **19 Synthesis Skill** chứng minh kép e-graph + AND-AND proof-DAG (>=16), stratification4 tầng (25/13/5/1 công dân) với **20 thăng/19 giáng** + **4 vòng field duty**, Underdog Coalition (max56% → chốt **50%**), **4 Black Swan** (hạn RAM16KB, bão nhiễu12 ngôn ngữ, biến thể luật gini_cap tự sửa, hạn CPU900→450MHz) + **4 hiệp ước MFOTL** (ONCE[0,5000] + SLH-DSA verify), sinh thái4 chỉ số /epoch. Crystal **3.520 B** có trailer FAR1 (24 territory) + tab **Red Queen**; cổng (a)-(e) xanh: BPE o200k **89,04%** / cl100k **89,16% ≥88%**, holdout480x hard0, CRC_ub0,006376.

# INFINITE-GENESIS — ViNext v9.0 OMNI-SYNTHESIS (Dual-Edition OS, Living App & Universal Substrate Compiler)

Ngôn ngữ lập trình **tự biên dịch chính mình (self-hosted, 0 LLVM/GCC/libc, `100,264 B <= 128 KB`, `MemSiz = 952,232 B < 1 MB`, `Stage 1 == Stage 2 == Stage 3` SHA-256 `19b339cb...7def`)** — nâng cấp **v9.0 OMNI-SYNTHESIS** trên nền v8.0 Genesis-Reality (v6.0 Omega) với **7 năng lực cốt lõi**:
1. **Edition 1 — ViNext-OS (`core/os_kernel/`, 0 libc, freestanding):** Hệ điều hành tự chủ khởi động độc lập trên **x86-64** (ISO 9660 / El Torito `ViNext-OS-x64.iso` **131,072 B**, nhân phẳng `12,287 B`, Multiboot2 ELF64 `24,304 B` `0 NEEDED`, stub UEFI `BOOTX64.EFI`), **ARM64** (Linux `ARM\x64` Image `ViNext-OS-arm64.img` + GIC), và **RISC-V 64** (OpenSBI UART + FDT), tích hợp **MMU 4 cấp `W^X`**, **capability SipHash-128**, **bộ lập lịch thời gian thực 10 kHz (FP + EDF + Priority Inheritance)**, **parser FDT (Flattened Device Tree)**, **ABI tương thích POSIX**, và **Phantom Shell** (`VINEXT_OS_BOOT_READY`, `self_check_mask = 0x7f`, shared Edition ABI `0x02010001` (Launcher Edition 2, feature mask `0x1f`; userspace contract only)).
2. **Cách ly Driver HERACLES (`security/heracles.{h,c}`):** Chạy từng driver trong miền cô lập có kiểm tra biên MMIO/DMA, khôi phục tức thì từ checkpoint SHA3-256 khi gặp lỗi tín hiệu (`SIGFPE`/`SIGILL`/`SIGBUS`) trong **`3.1 µs` (`< 1 ms`)**, circuit breaker cách ly vĩnh viễn khi vượt ngưỡng lỗi, và ghi nhật ký chuỗi băm **HFCL**.
3. **SACTOR Driver Harvester (`core/drivers/*.vn`, `scripts/forge_library.mjs --drivers`):** Rèn và kiểm chứng vi phân **5 driver phần cứng 0-libc** (`uart16550` MIT, `virtio_blk` Apache-2.0, `virtio_net` BSD-3-Clause, `virtio_gpu` MIT, `usb_hid` ISC) — **600/600 ca đối chiếu vs `gcc -O2`, 0 sai khác**, tự sửa lỗi tiêm vào `drv_uart16550` ở vòng 2, **SPDX Firewall** từ chối mẫu GPL, ký **FIPS 205 `SLH-DSA-SHAKE-128f`**, `CRC_ub = 0.001664 <= 0.01`, `CP_99 = 0.007646 <= 0.01`.
4. **Phát hành Dual-Edition (`./vinext pack --dual`, `.github/workflows/release-omega.yml`):** Đóng gói đồng thời **Edition 1 (ViNext-OS ISO/ARM64/ELF)** và **Edition 2 (Living App: PC APE `vinext.com`, Android/iOS Phantom Launcher, Web/TV PWA, Living App OTA `.vndelta` ký `SLH-DSA`)**; CI `ubuntu-latest` biên dịch chéo & kiểm thử boot thật bằng `qemu-system-x86_64` và `qemu-system-aarch64`.
5. **Trình biên dịch Nhiệt động lực & Quang tử (`targets/transcendent_hw.{h,c}`):** Biên dịch trọng số **BitNet b1.58** sang lưới **Ising/p-bit SPICE** (`E: +13.1771 → -13.1771`, `sign_acc = 1.0000`, `1,792 B` netlist); phân rã ma trận unita (DFT-4/6/8) sang **lưới ống dẫn sóng MZI quang tử 1550 nm** (`.phn`, sai số Frobenius **`6.18e-16`**, 4 cổng logic `XOR`/`AND`/`OR`/`NOT`, tỷ số tắt `45.98 dB`).
6. **Giao diện Sinh học Wetware/SNN & Lượng tử–Cổ điển (`targets/transcendent_hw.{h,c}`):** Mã hóa **HDC 2048-bit ↔ chuỗi xung MEA-64 AER** (**Hamming = 0** lossless, `986` xung), mô phỏng **LIF + STDP**, thực thi giới hạn an toàn cân bằng điện tích **Shannon (`k = -0.247 <= 1.5`, từ chối xung không an toàn)**; bộ biên dịch lai lượng tử dùng **SVD** phân hoạch nhánh cổ điển/lượng tử theo entropy von Neumann, **VQE phân tử H₂ (`-1.137306 Ha` khớp chính xác 6 chữ số)**, mã sửa lỗi **QEC 3-qubit (`F = 1.000000` cho mọi lỗi `q ∈ {-1,0,1,2}`)**, xuất **OpenQASM 3.0** ký **`SLH-DSA-SHAKE-128f`**.
7. **Vật chất Lập trình được & Hợp nhất Cảm biến VLA (`targets/embodied_vla.{h,c}`):** Điều khiển **128 catom** bằng **SDF + PINO (`L2 = 8.69e-12`) + PID** hội tụ hình xuyến 64 catom (`1.7691 m → 0.0254 m`), đóng gói **`PG_MATTER_PLAN = 8`** ký `SLH-DSA` qua ProofGrid v2; hợp nhất **IMU 6-DOF quaternion (`tilt_err = 0.0000°`) + lưới TSDF `24³` (`RMSE = 0.0468 m`) + lá chắn phản xạ VLA**.

- **MCP Server 27 công cụ / 12 tài nguyên** (`version: 9.0.0`, `server/discover` discoverVersion `2026-07-28`, Prompt Cache pinning, TOON, `structuredContent`, MCP Apps `ui://vinext/*`, `+ vinext_num_pipe` / `vinext_history_top3` / `vinext_soma_pulse`; `mcp/agent.json` ký lại `SLH-DSA-SHAKE-128f` với seed `vinext-agent-v9-omni`, `pk=3f6d40cf...8920`).
- **Cổng Conformal Risk Control (CRC) gộp:** **`n = 1,512` phép thử, `hard_failures = 0`, `CRC_ub = 0.000661 <= 0.01`, `CP_99 = 0.003041 <= 0.01`**.
- **Phantom Reality 1/2 dùng chung ABI** (`targets/phantom_edition.h`, ABI `0x02010001`): 4 persona TTS; khôi phục video grayscale có chặn vùng riêng tư MFOTL; tile wallpaper RGBA NTC 32×32; profile/input routing cho 7 lớp thiết bị; routing ngôn ngữ 8 script và dubbing bằng phrasebook chính xác, fallback im lặng an toàn. Đây là các mô hình C11/rule-based (TTS đa script chỉ xấp xỉ; không phải dịch máy tổng quát); marker của kernel kiểm tra hợp đồng ABI, không nhúng thuật toán userspace vào nhân.
- **Phantom audio/session hardening:** bốn kênh voice riêng (narrator, internal thought có reverb nhẹ, off-screen PCM giữ nguyên khi HDC speaker match, notification); limiter và audio ring cố định có epoch flush/crossfade, bù trễ Bluetooth, binaural/world spatialization; PCM fingerprint 32-band cho speaker/output và 60 giây audio history do caller cấp vùng nhớ; VAD sleep/wake, PID sharpening ở mục tiêu pin 39°C, scrub debounce/flush và khôi phục profile theo app/video session. Bộ route ngôn ngữ có thêm class-conditional conformal gate (alpha 0.10, chỉ auto-route khi prediction set đơn nhất); Android/iOS bridge trả về trạng thái accepted và số ứng viên.
- **Android Phantom Launcher (Edition 2):** `targets/mobile/android/{PhantomLauncherActivity.kt,ViNextBridge.kt,vinext_jni.c,AndroidManifest.xml}` cung cấp UI native cho app discovery/launch qua launcher intents được giới hạn trong `<queries>` (không `QUERY_ALL_PACKAGES`, root hay process/memory inspection), routing ngôn ngữ đã hiệu chuẩn, enumeration phrasebook 18 mục, app locks/dubbing, Klatt TTS và mix đồng thời 4 role (3 text channels + original PCM đã match), HDC/session memory, microphone chỉ sau thao tác/permission rõ ràng, VAD trạng thái, governor recommendations và viewport SDF. Unknown speaker/phrase vẫn fail-closed; raw microphone PCM chỉ ở bộ đệm tạm trong RAM, FlashDB giữ fingerprint chứ không giữ mẫu âm thanh.
- **Phát hành Launcher đa nền tảng:** CI biên dịch launcher Windows x64 native (status + offline TTS), kiểm tra PE machine type và chỉ đóng gói khi PE thật được nhúng vào APE; APK là bước bắt buộc, `versionCode` release tăng theo GitHub Actions run, Android Build Tools `35.0.0` được pin để kiểm tra zipalign 16 KB, NDK `26.3.11579264` được pin đồng nhất với Gradle, gói ABI `arm64-v8a`, `armeabi-v7a`, `x86_64`, `x86`, kiểm tra chữ ký APK cùng tương thích trang nhớ Android 16 KB. Release bắt buộc bốn GitHub Secrets `ANDROID_KEYSTORE_BASE64`, `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD` và biến `ANDROID_RELEASE_CERT_SHA256` để giữ signer lâu dài. Chỉ bản kiểm thử mới được dùng khóa tạm; file Windows PE hiện chưa ký Authenticode. Release run `50295104320` (commit `7379fc1`) đã tạo APK `1,725,961 B`, `versionCode 600049`, ký và xác minh thành công bằng khóa fallback một-run; vì run này không có bốn signing secret persistent, APK đó không thể cập nhật đè qua signer khác.

## Mới trong ViNext v10.1 — GENESIS-COSMOS (Tự tiến hóa qua nền kinh tế)

- **5 vai đồng tiến hóa** (Proposer/Solver/Toolsmith/Adversary/Judge) trên
  GENESIS-CIVITAS **65.536 credit** (bất biến bảo toàn qua `ev_civitas_move`);
  **14 lĩnh vực** (Toán-Logic … Nông nghiệp-IoT + carrier zero-shot với
  **40 tình huống mới** sinh miền động **11..255**), **≥10 ngôn ngữ + slang**,
  **240 bài public + 80 bài hidden** — hidden chỉ được sinh ra **SAU** khi 4
  cổng xanh, tối đa **3 vòng tinh luyện**, thiếu là `exit 1` (bắt buộc chạy tiếp).
- **4 cổng (đo thật, không tính skip là pass):** (a) conformal `hard=0`,
  `R̂_CRC ≤ 0.01`, `CP₉₉ ≤ 0.01`; (b) `MemSiz < 1.048.576 B` +
  `genesis_compiler ≤ 131.072 B`; (c) **BPE thật** o200k/cl100k **≥80%**
  (đo `gpt-tokenizer` trên corpus verbose → wire); (d) **Infinite-Creativity:
  ≥12 skill NUM-3 mới + ≥10 miền động + QD-Score +20%** so với vòng khởi tạo.
- **Kỷ luật bộ nhớ:** một scratch arena tĩnh **64 KB** (canary + scope) dùng
  chung; truyện **1.000 chương** + trang **4 KB** đẩy ra FlashDB v2 +
  Kolmogorov Pager cửa sổ payload **≤8 KB**.
- **Bốn hợp chất late-2026:** EVOLVE-BLOCK meta-harness (marker trong
  SKILL.md + bandit đọc trace lỗi), AND-OR Proof-DAG (mint `pd_*`),
  Session-TokCom + C-GRiD (thông báo ~10 token), EvoPathBench (audit từng
  bước EG+SMT+MFOTL chống score-gaming).
- **Sandbox tự cấp `/tmp/tools`:** zig **0.17.1** (PyPI) → **PE32+ thật**
  (`native_pe:1`), wasmtime-py **51** chạy WASM thật; qemu-user bị chặn
  redirect → **`skipped_unavailable`** trung thực.
- Chạy: `node scripts/genesis_cosmos.mjs` (gate) ·
  `node tests/test_v101_suite.mjs` · `./build/test_v101_core` ·
  `./build/test_v10_ooc` · bảng Before/After: `build/v10_cosmos_benchmark.json`.

## Nâng cấp v9.1 — VINEXT-OMNI-CAPSULE (Đóng gói Offline & Sandbox,4 hạng mục)

- **`vinext_omni.component.wasm` — **48,673 B (<150 KB,0 import)**: NUM-3 + SOMA-PULSE +32 OMNI-LEXICON seeds + SLH-DSA-SHAKE-128f verify chạy trong sandbox ChatGPT/Claude/E2B/Node/Wasmtime (WebAssembly.validate ✓, selfcheck index1,794 B). Dùng `scripts/build_omni_wasm.sh` (zig qua PyPI) để tái tạo; CI dùng artefact committed.
- **`./vinext pack --capsule` → `vinext-omni-capsule.com` — **174,468 B (<450 KB)**: APE polyglot (MZ/PE32+ stub local — **PE MinGW thật do CI Release sinh**), ZIP tail = lexicon Kolmogorov-HDC **2,902 B (6.48×)** + `root_pk` + `root_sig.slhsig`17,088 B + wasm48,673 B + `sdf_engine.wasm`1,020 B; payload tự chạy `selftest/verify/decode/lex/sdf/tts` **offline** (SDF `.ppm` P620,749 B; TTS `.wav` vi6 thanh33,654 B).
- **`offline_delta_box.vndelta` — **202–256 B (<16 KB)**: `VNDL` + SHA-256 + Verhoeff fail-closed; `./vinext sync-offline <box>` verify offline → sign → T1 quarantine local (PASS6/6) → `repository_dispatch` vào gate `ingest-omni-lexicon.yml` (batch43,308 B ≤65,536).
- **Skill & Release**: `SKILL.md` v9.1.0 + `run.sh` (native trước → **fallback wasm im lặng**, đã chứng minh trong thư mục sạch) + `release-omega.yml` đóng capsule với **PE32+ MinGW thật**, `vinext-skill-pack.zip`, `SHA256SUMS.txt` ký **SLH-DSA-SHAKE-128f**.
- **Số đo DGM (≥3 phương án)**: lz77+rANS HDC-zeroed **6.48×** (chọn — có C decompressor in-repo) · gzip stripped16.54× (không có C inflate — ứng viên merge) · gzip full1.85× · store1×. SLH sign122.5 ms / verify **6.5–12.6 ms** (mục tiêu <1 ms chỉ đạt ở đường SHA-256 selfcheck sub-ms — ghi trung thực).
- **Cổng**: `make test` RC=0 (+62 assert capsule), `make asan` ALL PASS, bootstrap Stage1==2==3 `952,232 B <1MB`, digital_twin exit0 (ESP32 **27/27**), conformal gate **PASS n=910, R_hat_CRC=0.001098 ≤0.01, CP_99=0.005048**.

## Nâng cấp v9.0 OMNI-SYNTHESIS — 7 trụ cột (đã kiểm chứng trong worktree)

1. **Skill bundle zero-server** (`.agents/skills/vinext-omni/SKILL.md`): YAML progressive disclosure ~55 token, liên kết `.claude/skills/`, `.gemini/skills/`, `.github/skills/`, đóng gói `bundle/vinext.com` (APE `325,135 B`) + `bundle/sdf_engine.wasm` (`1,020 B`) — 0 MCP server, 0 JSON config, 0 compiler install.
2. **NUM-3 + hyper_router** (`core/omni_num.{h,c}`, `grammar/num_wire.gbnf`): mã hóa lossless `D.CCC.SSS.PPP.KK` (Verhoeff xích fail-closed), 4 tầng T0 ZTA 0-token → T1 handle → T2 Latent-HDC (MFOTL) → T3; **`=== PILLAR 2 NUM-3: 21 PASS ===`**.
3. **OMNI-LEXICON 5 lớp** (`ai_train/omni_lexicon.{h,c}`, CLI `build/omni_lex`): ontology → DRQ → DAG → morphogenesis → PLA + `SLH-DSA-SHAKE-128f`, `lexicon_mint` (E-Graph) + `lexicon_autophagy` (HDC 2048 + đẳng cấu cây con); **15 PASS**, seed32 / DAG52 / PLA 94 B.
4. **DEI/QD + ERR_LAZY_SOLUTION** (`core/dgm_archive.{h,c}`, `core/evolve_engine.c`): khoảng cách hành vi k-NN HDC + phủ biên cạnh, từ chối ứng viên lười; **11 PASS** (fill 507/512).
5. **SOMA-PULSE + synesthesia SNN** (`core/soma_interoception.{h,c}`, `ai_train/synesthesia_hdc.{h,c}`): vector xâm nhập 10 kHz (SOPH/nhiệt/pin/fragmentation/free-energy), wire ~8 token `S.TTT.EEE.HHH.PPP.FFF.BBB.D`, SNN LIF+STDP gắn đa giác quan; **11 PASS**.
6. **OMNI-BRIDGE**: `hf_space/daemon.mjs` serve MCP 2026-07-28 Stateless (`POST /mcp`) + A2A v1.0 (`POST /a2a`, `GET /.well-known/agent.json`) trên :7860; `grammar/ui_studio.html` W3C WebMCP; `targets/phantom_launcher.{h,c}` + JNI `nativeDecodeClipboard`/`nativeDecodeNotification` decode NUM-3/SOMA-PULSE clipboard–notification (fail-closed, có regression trong `test_phantom_reality`).
7. **Quarantine ingest** (`.github/workflows/ingest-omni-lexicon.yml` + `scripts/quarantine_lexicon.mjs`): batch `repository_dispatch` ≤ 65 KB → T1 (secret/PII, SPDX firewall, Verhoeff, SLH-DSA) → T2 (`make test && make asan`, world_sim, fuzz, cổng CRC `R_hat_CRC ≤ 0.01`) → mint + đóng gói lại `vinext.com` + merge main. Đã dry-run T1 cục bộ: batch hợp lệ PASS, sửa chữ ký / wire sai / PII / quá khổ đều REJECT.

**Số đo thực tế (sandbox này):** `make test` PASS, `make asan` PASS, `make bootstrap` PASS (`Stage1==2==3` SHA-256 `19b339cb...7def`, `100,264 B`, `MemSiz=952,232 B`), `bash scripts/digital_twin.sh` exit 0 (native + ESP32 `27/27` pass; QEMU/Renode `skipped_unavailable`), cổng CRC `n=912, hard=0, crc_ub=0.001095, cp_ub=0.005037`. Benchmark `scripts/bench_omni_tokens.mjs`: tiết kiệm **77,1% (o200k thật) / 73,7% (cl100k proxy cho Claude) / 81,1% (Gemini, heuristic) / 81,2% (Qwen-DeepSeek, heuristic)** — Gemini/Qwen là ước lượng có ghi rõ (`estimated:true`), không phải BPE thật.

Chi tiết đối chiếu trung thực từng trụ cột, số liệu đo đạc thực tế và giới hạn sandbox xem tại **[STATUS.md](STATUS.md)** và **[llms.txt](llms.txt)**.


**Evolution search:** STOKE and novelty mutations mix predecessor-conditioned SEAL-BitNet opcode scores with uniform exploration. Oracle-verified SOAR programs supply transition training examples; novelty search uses the resulting model after the existing rollback check. The Space defaults to a 300-second cycle rest. `build/evolve_engine --dynamic-curriculum --seed 42` runs the v2 reversible byte-codec, byte-state stream-filter, and three-nibble bit/hash curriculum: five independently seeded trials with 256 proposals each, retention at 1–4 solves, exhaustive per-family equivalence: 65,536 codec byte/key or stream state/input pairs, or 4,096 hash input triples, plus codec round-trip and hash swap invariance, and hierarchical macro induction between groups of 16 tasks. Sleep composes recurring token pairs, including existing macros, into a bounded acyclic library (32 macros, at most seven primitive instructions per expansion). The daemon atomically saves the report and reloads its macro library next cycle. The dynamic solver mixes transition-conditioned SEAL-BitNet scores with uniform exploration, using accepted codec transitions for rollback-guarded edits between groups. The daemon signs non-empty batches as ProofGrid kind 9 (`DYN2`) with SLH-DSA-SHAKE-128f and keeps the JSON, shard, and receipt together. The receipt commits to exact report bytes via SHA3-256; `proofgrid_node verify --shard … --receipt … --trust … --in report.json` checks that digest and exhaustively replays the canonical binary discoveries. ZPD counts and niche labels are signed metadata, not proofs of solver execution. Legacy kind 5, its receipt layout and SOAR IDs are unchanged. A 2,048-bit HDC projection assigns behaviors to 16 niches per family; retained hosts seed new task IDs and elites seed mutated solver proposals. The archive is per run.


**GENESIS-OMNI storage groundwork:** `ai_train/hdc_memory.{h,c}` provides a dedicated, single-writer FlashDB v2 log for immutable macro DAG nodes. It pages fixed-width CRC-checked records by ID without loading a RAM index and supports a caller-owned 16-page cache with aging utility eviction. The regression covers 96 linked records, invalid references, partial tails, and hot-page retention. The daemon passes a persistent `--macro-db` to the dynamic engine; Sleep interns learned DAG nodes and Wake samples and expands nodes throughout the disk catalog. The local Sleep working dictionary still has 32 composite slots per run, and each expansion still has the seven-instruction codec budget. The disk catalog is not limited to 32 macros; native file offsets and 32-bit IDs impose finite storage bounds. `build/evolve_engine --omni-graph --seed N` synthesizes a minimum-round bitset traversal for seeded 2–4-vertex directed graphs, verifies it against exhaustive scalar walk enumeration and vertex reversal, and writes a separate unsigned v1 report. The daemon saves that report as `omni-graph.json`. This is a bounded reachability kernel, not a general graph planner. `--omni-utf8` searches strict Unicode scalar decoder guards and checks 2,164,936 shaped UTF-8 prefixes, including round-trip, truncation, invalid continuation, and concatenation checks. `--omni-protocol` searches field order and wire endianness for a seeded two-field telemetry ABI and checks all 65,536 records against JSON and binary round-trip oracles. The daemon writes separate unsigned reports and distills graph traversal, UTF-8 scalar decoding, and both telemetry encoders into dependency-free `.vn` modules. It compiles and runs a harness with the self-hosted compiler before signing the exact module bytes as `VNM1` using the ProofGrid node’s SLH-DSA-SHAKE-128f key. Use `proofgrid_node verify-module --trust <trustfile> --in <module.vn> --receipt <module.vn.slhsig>` to check signer trust and byte integrity. Exhaustive oracle checks apply to the C11 kernels; the emitted modules receive compile-and-execute smoke checks. Set `OMNI_BITNET_CLI` and `OMNI_BITNET_GGUF` to absolute local paths to opt into the CPU-only GBNF-constrained task-seed hook. Model text is parsed only as allowlisted data; absent, invalid, or failing proposals leave the C11 forge seeds unchanged. No real GGUF inference was tested locally. `./vinext get --ffi <prototypes.h> --dest <dir> --key <key>` builds signed scalar SysV LP64 bindings with range guards and explicit symbol addresses. `./vinext get --wasi <interface.wit> --module <import-module> --dest <dir> --key <key>` builds signed scalar validators plus a validated core-Wasm import adapter; the signed manifest binds both generated files. Both paths compile and run a ViNext harness before signing. The supported input is an explicit scalar prototype list or one scalar WIT interface, not arbitrary preprocessed headers, pointer/aggregate/variadic ABIs, or full WASI Component Model linking. The application must supply the native symbol or Wasm host imports. Arbitrary JSON schemas are outside the forge’s current scope.


**Multi-Space swarm:** Configure a unique `WORKER_ID` (0–255) per Space and `WORKER_ROLE=fast|balanced|deep`. Worker IDs partition the 32-bit seed space; `fast` reduces search and E-Graph budgets and omits archive-wide distillation, while `deep` raises those budgets. Legacy signed shard/receipt pairs are pushed atomically in one Git commit. Concurrent non-fast-forward pushes retry with bounded exponential backoff and `git pull --rebase` in an isolated checkout; no force push or overwrite is used. A local bare-remote integration test checks concurrent publication, retry, and idempotency. **GENESIS-CIVITAS:** Dynamic curricula now use a conserved 65,536-credit epoch. Miners identify candidate tasks, Proposers fund escrow bounties, Solvers pay for proposal work, Toolsmiths receive macro royalties and consolidation rewards, Judges re-run the exhaustive oracle before payout, and Governors fund work and reallocate credits by batch yield. A rejected audit forfeits a credit; an ordinary search miss refunds the bounty, not a penalty. The daemon publishes the latest single-writer, CRC-checked 2,048-bit HDC FlashDB event blackboard and the ledger summary. Credit balances reset each epoch; this is not a distributed shared balance between Spaces. The integration test independently replays transfers, escrow, and conservation.


**Android post-quantum verifier:** The Launcher document-picker card verifies `VNM1` module signatures and `VNDT` v1 OTA envelopes offline via JNI and the same C11 SLH-DSA-SHAKE-128f module verifier used by `proofgrid_node`. Trust comes from the user-supplied 64-hex public key, not the embedded signer. OTA checking authenticates the header and compressed payload; it does not check the installed base or reconstructed target, apply updates, or execute modules. The host JNI integration test uses genuine signatures and rejects tampering, wrong keys, and truncation. Android CI built the Launcher APK for four ABIs in [run 50457646195](https://github.com/BachDaThan/ViNext/actions/runs/50457646195); runtime behavior on a physical phone remains unverified.

## Bắt đầu nhanh bằng 1 lệnh duy nhất

```bash
# Cài đặt, biên dịch toàn bộ ViNext v9.0 OMNI-SYNTHESIS (Stage 0→1→2→3 khớp SHA-256 + ViNext-OS) và chạy đủ bộ test:
./vinext setup
```

### Quickstart kiểm chứng trên Linux x86-64

Từ một bản clone sạch, cài `gcc`, `make`, `binutils`, Bash và các công cụ GNU cơ bản. Không cần SDK Android, emulator, API key hay tài khoản Space để chạy thử compiler. GCC dùng cho **Stage 0 và test harness**, không phải thư viện phụ thuộc của compiler tự host.

```bash
make bootstrap
./build/genesis_compiler examples/hello_vi.vn -o build/hello_vi --tiny
./build/hello_vi
```

`make bootstrap` kiểm tra Stage 1/2/3 cùng SHA-256, giới hạn compiler 128 KiB, và chạy các chương trình mẫu. Với Node.js 22, chạy `node scripts/bootstrap_evidence.mjs` để lấy JSON chứa hash, kích thước và commit đang checkout. JSON ghi nhận thay đổi tracked nếu worktree không sạch; nó không phải chữ ký phát hành.

Để chạy bộ kiểm chứng rộng hơn: `make test && make asan`, rồi `bash scripts/digital_twin.sh`. CI lưu JSON bootstrap, CRC, world/fuzz và Digital Twin trong `genesis-ci-artifacts`. Trạng thái `skipped_unavailable` có nghĩa là **chưa kiểm chứng**, không phải pass. Để kiểm chứng phần cứng và Space thật, xem [checklist Phase 3](PHASE3_ACCEPTANCE.md).

### Các lệnh sử dụng hằng ngày (`./vinext`)
| Nhu cầu | 1 lệnh duy nhất |
|---|---|
| Khởi tạo dự án mới / kiểm tra nhanh `--stats` / chẩn đoán toolchain | `./vinext init app` / `./vinext check app/main.vn` / `./vinext doctor` |
| Chạy chương trình tiếng Việt / V-Wire (`std.vn`, `cấu_trúc`, `lặp`, `.vnw`) | `./vinext run examples/v2_showcase_vi.vn` |
| **Biên dịch chéo AST sang ngôn ngữ chính thức** (`c`, `rust`, `ts`, `wasi`) | `./vinext emit app.vn --emit c -o app.c` |
| **Cài đặt gói 0-libc đã ký `SLH-DSA-SHAKE-128f` + SHA3-256** | `./vinext get base64_codec` |
| **Thu hoạch & rèn thư viện tự trị** (SPDX Firewall, diff-fuzz vs `gcc`, autophagy) | `./vinext harvest --live` / `./vinext forge` / `./vinext autophagy` |
| **Tiến hóa ngữ pháp DSL & cập nhật `vinext.gbnf`** | `./vinext evolve-grammar` |
| **Truy vấn Knowledge Graph** trên HDC FlashDB v2 (1–3 bước nhảy) | `./vinext kg-query build/knowledge_graph.hfdb base64_codec 2` |
| Chuyển đổi hai chiều VI ↔ V-Wire (giữ nguyên SHA-256 ELF64) | `./vinext fmt --wire app.vn` / `--vi app.vnw` / `--check-iso app.vn` |
| Mở **MCP Server 27 công cụ / 12 tài nguyên** (v8 OS/HW/Wetware/QM + v9 NUM-3/HDC history/SOMA) | `./vinext mcp` |
| **Biên dịch ViNext-OS (Edition 1)** / kiểm tra nhân & **HERACLES driver** | `./vinext os-build` / `./vinext os-check` / `./vinext heracles-drv-test` |
| **Rèn 5 driver phần cứng 0-libc** (SACTOR + SPDX Firewall + SLH-DSA) | `./vinext forge-drivers --inject-bug-demo` |
| **Biên dịch đa nền tảng vật lý** (Ising/p-bit SPICE, Quang tử MZI, Wetware SNN) | `./vinext thermo-compile` / `./vinext photonic-compile` / `./vinext wetware-sim` |
| **Lượng tử–Cổ điển (VQE/QEC)** / **Vật chất lập trình (128 catom)** / **IMU+TSDF** | `./vinext quantum-vqe` / `./vinext matter-sim --shape torus` / `./vinext sensor-fusion` |
| **Đóng gói Dual-Edition** (Edition 1 OS + Edition 2 Launcher/APE/OTA) | `./vinext pack --dual --out build/dist` |
| **Darwin Gödel Machine** đa nhánh / **SEAL-BitNet** Self-Edit | `./vinext dgm --steps 20` / `./vinext seal <db> "<rule>" <cls>` |
| **Whole-Module AlphaEvolve** (cụm 4 hàm vs `gcc -O3`) / **Meta-Objective** | `./vinext module-evolve --quick` / `./vinext meta-objective` |
| **Kolmogorov-HDC Pager** (RAM tĩnh) / **Speculative MoE 0.50 bpw** | `./vinext pager` / `./vinext spec-moe` |
| **Holographic PBR+NTC & E-Graph Shader** (`adreno`/`mali`/`apple`/`desktop`) | `./vinext holo --arch adreno` |
| **Phantom Launcher phi xâm lấn** / **Sức khỏe phần cứng & Compaction** | `./vinext launcher` / `./vinext health` |
| **Living App OTA Delta** ký `SLH-DSA-SHAKE-128f` | `./vinext ota --base a --target b --out patch.vndelta` |
| Đóng gói **Phantom Launcher** (Android Gradle / iOS SwiftPM / PC) & **OTA** | `./vinext pack --all --launcher --ota --out build/dist` |
| Kiểm chứng **Vericoding** (`@intent`/`@require`/`@ensure` + SMT) | `./vinext verify app.vn` |
| Xuất bộ dữ liệu **LoRA JSONL** đã biên dịch & chạy kiểm chứng | `./vinext export-dataset --out build/vinext_v4_dataset.jsonl` |
| Chạy benchmark **Multi-Oracle CPU-Cycle** so với `gcc -O3` | `./vinext oracle` |
| Chạy test vi phân thư viện thuần ViNext (`lz_codec.vn`, `kv_store.vn`) | `./vinext assimilate` |
| Biên dịch ra file thực thi ELF64 độc lập (0 libc) | `./vinext build app.vn app` |
| Mở **Live UI + 3D SDF Studio 60 FPS** (chuột/cảm ứng, `:4173`) | `./vinext studio` |
| Mở **Cổng cấu hình Wi-Fi / Gemini / TTS** (Phicomm R1 daemon, `:8080`) | `./vinext portal` |
| Đọc văn bản tiếng Việt/Anh bằng **TTS Formant offline** → WAV | `./vinext speak "Xin chào Việt Nam" out.wav` |
| Hỏi **Gemini API** (streaming SSE qua TLS + tự lưu ký ức + xuất WAV) | `GEMINI_API_KEY=... ./vinext ask "Xin chào" --db mem.fdb --wav out.wav` |
| Thêm / tìm kiếm ký ức dài hạn **HDC FlashDB v2** | `./vinext memory --db mem.fdb add "Tôi thích cà phê sữa đá"` |
| Biên dịch firmware **Phicomm R1 (Linux ARMv7)** | `./vinext firmware-r1 ARCH=armhf` |
| Biên dịch firmware **ESP32 (ESP-IDF v5.x)** | `./vinext firmware-esp32` |
| Đóng gói đa nền tảng (PC APE `.com`, Mobile, Smart TV/Web, Embedded) | `./vinext pack --all --out build/dist` |
| Gửi báo cáo lỗi ẩn danh (Time-Travel trace, **mặc định tắt**) | `./vinext telemetry --opt-in --detail "..."` |
| Chạy **Adversarial World Architect + Metamorphic Testing** | `./vinext world-sim --episodes 240` |
| Chạy **Hardware Digital Twins** (QEMU/Renode) | `./vinext digital-twin` |
| Chạy lại toàn bộ kiểm thử (9 thư mục + v3.1 + TLS + R1 + ESP32 + Wasm) | `./vinext test` |

## 5 Trụ cột nâng cấp trong ViNext v2.0
1. **Ngôn ngữ & Thư viện chuẩn (`/core`, `/grammar`):** `genesis.vn` (`0.2.0-vinext`, 76,944 byte, `Stage 1 == Stage 2 == Stage 3` khớp SHA-256, `MemSiz = 928,912 B < 1 MB`) hỗ trợ `struct`/`cấu_trúc`, `import`/`nhập`, `for`/`lặp`, `null`, `.`/`[]`, `sizeof`, cùng **`core/std.vn`** (UTF-8 `Str`, `Vec`, `Map`, `File I/O`, alias song ngữ VI/EN).
2. **Mạng, Âm thanh & Ký ức (`/targets`, `/ai_train`):** `net_tls.{h,c}` (TCP + TLS 1.2/1.3 qua OpenSSL / `dlopen`, xác thực CA/SNI, chunked/redirect/SSE), `json_gemini.{h,c}` (Streaming JSON không `malloc`, UTF-16 surrogate, gọi thẳng Gemini `streamGenerateContent?alt=sse`), `audio_codec.{h,c}` (WAV 8/16/24/32f/IMA ADPCM/µ-law/A-law, Sun AU, MP3 sync, HLS `.m3u8`/PLS/ICY, resampler + fallback `ffmpeg`), `tts_formant.{h,c}` (Klatt 3-formant offline tiếng Việt 6 thanh + tiếng Anh), `hdc_memory.{h,c}` (HDC 2048-bit FlashDB v2 an toàn mất điện có CRC32), gom gọn trong `build/vinext_assistant`.
3. **Firmware sẵn sàng nạp (`/targets/firmware/`):**
   - `esp32/` — Dự án ESP-IDF v5.x hoàn chỉnh (NVS, SPIFFS, Wi-Fi STA + SoftAP `ViNext-Setup`, `esp_http_server`, `esp_http_client` + `esp_crt_bundle`, I2S DMA).
   - `phicomm_r1/` — Daemon Linux ARM hoàn chỉnh (`vinext-r1`, cấu hình `0600` + `wpa_supplicant.conf`, ALSA qua `dlopen` + WAV fallback, `vinext-r1.service`, `install.sh`).
   - `portal_html.h` — Trang web cấu hình Wi-Fi / Gemini API Key / TTS nội bộ (~3.8 KB, 0 CDN, không bao giờ trả ngược mật khẩu hay API key).
4. **Đồ họa & UI thời gian thực (`/graphics_physics`, `/grammar`):** `graphics_physics/sdf_wasm.c` sinh `build/sdf_engine.wasm` (**1,020 byte**, Wasm 1.0 thuần 0 import) kết nối trực tiếp với `grammar/ui_studio.html` (WebGL2/1 60 FPS + nút chuyển Wasm 1.0, xoay/zoom chuột & cảm ứng đa điểm, đồng bộ hai chiều AST ↔ node 3D `mesh`/`khối`).
5. **Tự động hóa CI/CD (`/.github/workflows/`):**
   - `ci.yml` — **Genesis Guardian Bot**: build `-Wall -Wextra -Werror`, bootstrap SHA-256, test 9 thư mục + v2.0 + TLS Gemini + R1 portal + ESP32 syntax + Wasm 1.0, **biên dịch chéo Phicomm R1 ARMv7 (`gcc-arm-linux-gnueabihf`)**, chạy ASan/UBSan và bình luận báo cáo sticky lên PR.
   - `pure-evolution.yml` — **Pure Evolution Bot v3.0**: tự chạy **mỗi 1 giờ (`0 * * * *`)** — gom & kiểm chứng biên lai `SLH-DSA-SHAKE-128f` từ `/receipts_inbox`, chạy Differential Fuzzing + E-Graph + STOKE + Novelty Search, cổng kiểm tra đầy đủ `make test && make asan` rồi merge vào `main`, và đồng bộ mã nguồn lên Hugging Face Space (kèm wake nếu `SLEEPING`).

## Mới trong ViNext v5.0 — Cognitive Self-Evolving Language (CSEL)
- **Tầng 1 — An toàn lõi, Mật mã & Đa ngôn ngữ:** `0.5.0-vinext` (**100,264 B < 150 KB**, `MemSiz = 952,232 B < 1 MB`, `Stage 1 == Stage 2 == Stage 3` SHA-256 `4200b2b2...072a`), tự unwind `try_depth` qua `break`/`continue` (kể cả vòng lặp lồng nhau), JSON `--stats`, `// @dsl`, sửa UB tràn số hex 64-bit trong `genesis0.c`; **constant-time `ML-KEM-512` & `SLH-DSA-SHAKE-128f`** (**0 `div`/`idiv`**, `109,868` cặp Barrett `(x,d)` khớp); bộ nạp FFI `core/ffi_loader.vn` **đệ quy `DT_NEEDED`** (`$ORIGIN`, `.rela.plt`, chống chu trình, chặn `STB_GLOBAL` thiếu); **Universal Emitter** (`./vinext emit` → C11 / Safe Rust `#![forbid(unsafe_code)]` / TypeScript / WASI 0.3 `.wit` + `.wasm` + `.component.wasm`).
- **Tầng 2 — Thu hoạch tự trị, Rèn thư viện & Thực bào nội sinh:** `scripts/open_harvester.mjs` (**SPDX Firewall** fail-closed + DG-Miner → **Knowledge Graph trên HDC FlashDB v2**, truy vấn BFS 1–3 bước); `scripts/forge_library.mjs` (**SACTOR diff-fuzzing 378/378 ca vs `gcc -O2 -Werror`, 0 sai khác, tự sửa lỗi, `R_hat_CRC <= 0.01`**) sinh `base64_codec`, `varint_codec`, `hash_suite`; `scripts/harvest_lib.mjs` (quét trùng lặp HDC + E-Graph Subtree Isomorphism, lai ghép `kv_compressed.vn` nén **120 B → 9 B**), xuất **6 gói ký `SLH-DSA-SHAKE-128f`** (`SKILL.md < 50 token`) và cài đặt an toàn qua `./vinext get`. Tích hợp vào `hf_space/daemon.mjs` (24/7) & `pure-evolution.yml` (hàng giờ).
- **Tầng 3 — Runtime nhận thức tự tiến hóa:** **OMNI-EPIC/POET Problem Forge** trong `world_sim` (4 họ bài toán, `safety_viol=0`); **BitNet 1.58-bit** (1.60 bpw, GEMV không phép nhân `<= 1 LSB` vs C) + **Forward-Forward** + **MeZO** (`O(1)` heap) & `mem_set` 64-bit trong `core/std.vn`; **Meta-Circular Grammar Evolution** (`5` từ khóa DSL 1-token song ánh `rz`/`pp`/`mm`/`re`/`wh`, tiết kiệm `2,192` ký tự, tự cập nhật `grammar/vinext.gbnf`); **Swarm Cognitive Mesh** (`PG_SKILL_BUNDLE=6`, FedAvg theo `1/(loss+0.01)`, 9 bài kiểm tra chống giả mạo); **MCP Server 16 công cụ / 8 tài nguyên** & CLI `./vinext init|check|doctor|emit|get`.

## Mới trong ViNext v4.0 — Living Formal Organism (LFO) & AI-Native Token-Minified Language (5 Giai đoạn / 14 Hạng mục)
1. **Giai đoạn 1 — Tốc độ & Hệ sinh thái:**
   - **TPDE 2-pass & linear-scan regalloc (`0.4.0-vinext`):** `genesis_stage2` **92,936 B** (`< 150 KB`, `MemSiz = 944,904 B < 1 MB`, `Stage 1 == Stage 2 == Stage 3` SHA-256 `7f1e2a91...417c`), cấp phát thanh ghi cho **230/270 (85.2%)** biến cục bộ, bảng `--regmap` cho `x86_64`/`arm64`/`armv7` (+ `emit_get_regmap`). `abs_i64(-42)` sau DCE còn **440 B**; `v2_showcase_vi.vn` giảm `12,472 B` → **8,776 B** (`-29.6%`).
   - **Zero-libc FFI & Third Futamura Projection:** `core/ffi_loader.vn` nạp `.so` ELF64 `ET_DYN` thuần ViNext (`examples/ffi_demo.vn` **8,232 B** tĩnh, `0 libc`); `core/ffi_runtime.{h,c}` cầu nối `dlopen`/`LoadLibraryA`; `pe_futamura_third_cogen` rút gọn nhánh tĩnh (`10 → 5` nút) khi chạy `./vinext pack`.
2. **Giai đoạn 2 — Tiến hóa theo chu kỳ CPU & Hấp thụ thư viện:**
   - **Optimistic E-Graph & CASCADE (`core/egraph.{h,c}`, `core/smt.{h,c}`):** sửa UB tràn số Bellman-Ford, thêm `strict_modular`, nâng bất biến vòng lặp và lược bỏ `EN_BOUNDS_CHK` đã chứng minh an toàn (`2/3`).
   - **Multi-Oracle CPU-Cycle Gradient (`scripts/oracle_gradient.mjs`):** so sánh `core/std.vn` với `gcc -O3` (`400 × 64 KB`): `mem_copy` `byte` `38.491 ms` → `u64` **`5.936 ms` (`6.48×`)** → `u64_unroll4` **`4.272 ms` (`9.01×`, `1.63×` so với `gcc -O3`, ELF `1,392 B`)**.
   - **ExpEvolve & Autonomous Library Assimilator (`scripts/assimilate_lib.mjs`):** lưu Idea Sketches & Proof Patterns vào HDC FlashDB v2 (`--hdc-db`); đồng hóa `core/libs/lz_codec.vn` (**40/40** test vi phân, tỷ lệ `0.0379`, `0 libc`) và `core/libs/kv_store.vn` (**64** phép toán + snapshot FNV-1a + `fsync`, `0 libc`).
3. **Giai đoạn 3 — Tự chữa lành & Runtime độc quyền:**
   - **HERACLES (`try/bảo_vệ ... recover/phục_hồi`, `security/heracles.{h,c}`):** khôi phục lỗi `div/mod 0` & `require` (`fault_code()`, `Stage 0 == Stage 2` khớp bit-identical) kèm kiểm chứng CFG Healing Preservation & checkpoint `HFCL`.
   - **Hot-Patch Sandbox & Liquid CPU/WebGPU (`security/hotpatch.{h,c}`, `graphics_physics/liquid_gpu.{h,c}`):** ký **SLH-DSA-SHAKE-128f**, validator x86-64 chặn `syscall`/nhảy ngược/nhảy lệch biên lệnh/ghi callee-saved, sandbox `fork()`, `W^X` `mprotect`, tráo nguyên tử + rollback; `liquid_gpu.c` sinh **WGSL (`336 B`)** + **Wasm 1.0 (`45 B`)** hoặc fallback CPU khi có `EFF_IO`.
   - **Safe Self-Modifying Harness (`hf_space/daemon.mjs`):** tự tinh chỉnh tham số tìm kiếm kèm snapshot JSON kiểm chứng SHA-256 trên đĩa, rollback tức thì khi `hardFail` (`/api/harness`).
4. **Giai đoạn 4 — Vericoding, Lá chắn nhị phân & Causal Actors:**
   - **Dual-Track Vericoding (`core/vericode.{h,c}`, `./vinext verify`):** phân tích `@intent`/`@require`/`@ensure` (VI/EN) → SMT (`PROVED`/`REFUTED` + phản ví dụ/`GUARDED`).
   - **Smocq-CoV (`core/smocq_cov.{h,c}`, `./vinext cov`):** kiểm chứng tương đương ký hiệu mã máy x86-64 vào e-graph + chèn guard wrapper cho nhánh chưa chứng minh.
   - **Immortal Causal Actors (`ai_train/hdc_memory.{h,c}`):** nhật ký `HFCL` chuỗi băm 256-bit ARX + CRC32 + `fsync`, bỏ qua đuôi ghi dở và hợp nhất đa thiết bị lũy đẳng.
5. **Giai đoạn 5 — Cú pháp nén token & Hệ sinh thái tự lan tỏa:**
   - **V-Wire đồng cấu (`grammar/vwire.mjs`, `./vinext fmt`):** thụt lề 1-token BPE (`fn, let, mut, if, el, for, ret, and, or`), **khớp SHA-256 ELF64 tuyệt đối** với mã tiếng Việt, giảm **46.2%** ước lượng token.
   - **MCP Server 12 công cụ (`mcp/server.mjs`, `grammar/vinext.gbnf`, `./vinext mcp`):** `vinext_ast_slice` giảm **98.6%** token (`core/std.vn`) / **94.9%** (`genesis.vn`), xuất GBNF cho `llama.cpp`, `vinext_auto_repair` sửa lỗi cục bộ 0 token, `vinext_bench_c` (`48 tok` V-Wire vs `66 tok` C, ELF `488 B`).
   - **Dataset Exporter, A2A Agent Card & APE Bundle:** `scripts/export_dataset.mjs` (**61 dòng JSONL** đã biên dịch & chạy kiểm chứng); `mcp/agent.json` (+ `agent-card.json`) ký **SLH-DSA-SHAKE-128f** (`mcp/agent.json.slhsig`, `mcp/agent.json.pk`); `pc/vinext.com` (**266,181 B**, `13` mục ZIP) gom Compiler (`--compile`), 3D SDF Studio, VI TTS, FFI, `lz_codec`, `kv_store`, GBNF & `futamura_cogen.vn`.

## Mới trong ViNext v3.1 — Mô phỏng Thế giới Đối kháng & Tự kiểm chứng Conformal
1. **Đóng gói Đa nền tảng (`./vinext pack`, `targets/ape_packer.{h,c}`, `targets/vinext_pack.c`):** Xuất đồng bộ **PC APE Polyglot** (`vinext.com`: `MZ` + `PE32+` di dời tại `0x400` + PKZIP CRC32 + chạy trực tiếp trên POSIX `sh`/`bash`/`./vinext.com`), **Mobile** (Android JNI/Kotlin/CMake + iOS SwiftPM/C-ABI + Wasm 1.0), **Smart TV / Web** (PWA 60 FPS WebAssembly 1.0 kèm điều khiển D-pad/remote webOS/Tizen/Android TV), và **Embedded/Robotics** (RV64I/AArch64 ELF64, Verilog-2001 ALU, `renode_esp32.resc`, Phicomm R1 ARMv7) cùng `build-manifest.json` SHA3-256.
2. **Crash Telemetry Ẩn danh (Opt-in, `security/crash_telemetry.{h,c}`, `.github/workflows/crash-triage.yml`):** Mặc định **tắt**; khi bật `--opt-in`, bắt lỗi tín hiệu bằng handler async-signal-safe, đóng gói trace Time-Travel Debugger, tự động tẩy PII/token/đường dẫn/IP/email, gửi lên GitHub Issues qua `net_tls.c` (bỏ qua êm nếu thiếu `GH_TOKEN`), và được `crash-triage.yml` tự động lọc trùng & replay an toàn.
3. **Adversarial World Architect & Autonomous Metamorphic Testing (`core/world_sim.{h,c}`, `hf_space/`):** Đột biến tiến hóa kịch bản thảm họa (Robotics PID/SPSC, FlashDB mất điện/lật bit, Network SSE/JSON chia mảnh + fuzz, Audio header hỏng) kết hợp kiểm thử biến chất tự động (3D SDF, TTS Formant, LZ77/rANS/BitNet). Tích hợp thẳng vào vòng lặp 24/7 của Hugging Face Space.
4. **Hardware Digital Twins & Conformal Risk Control Gate (`scripts/digital_twin.sh`, `scripts/conformal_gate.mjs`):** Mô phỏng ARMv7 & x86-64 thật bằng QEMU trên GitHub Actions `ubuntu-latest` (kèm script Renode ESP32), và chặn merge vào `main` trong `pure-evolution.yml` nếu không đạt cận rủi ro **Conformal Risk Control** hữu hạn mẫu ($\hat{R}^+_{\text{CRC}} \le 0.01$, $\text{CP}_{99} \le 0.01$, `hard_failures = 0`). *(Lưu ý: CRC là bảo chứng xác suất hữu hạn mẫu dưới giả định khả hoán, không phải 0% lỗi tuyệt đối dưới dịch chuyển phân phối bất kỳ.)*

## Mới trong ViNext v3.0 — Tiến hóa Đám mây Tự động 100% (GitHub ↔ Hugging Face Space)
1. **DCE ở cấp linker (`0.3.0-vinext`):** Loại bỏ hàm không gọi tới từ `main` và helper `print_str`/`print_int` thừa trong cả Stage 0 & Stage 2 (giữ `Stage 1 == Stage 2 == Stage 3` khớp SHA-256). Ví dụ: `import "std.vn"` + `abs_i64(-42)` chỉ còn **472 byte** (giảm ~98% so với ~23 KB); `v2_showcase_vi.vn` giảm `23,920 B` → **12,472 byte**.
2. **Sáng tạo mở & Chưng cất chống phình (`core/evolve_engine.c`, `core/evolve_isa.h`):** Tích hợp **Open-Ended Novelty Search (Multi-Scale Path Divergence 3 tầng, k-NN)** tự động khám phá micro-kernel đại số/băm/bitset (tự tìm bộ trộn băm song ánh `x ^ ((x ^ y) << 3)` đạt 0% va chạm trên 64 khóa thử 2D, lọc bit `x & ~1`, và phép đối hợp `x ^ (1 & ~y)`), mở rộng SOAR lên **14 tác vụ** (13/14 kiểm chứng), và **Recursive Anti-Bloat Distillation** kiểm chứng giải nén ngược lossless (`roundtrip_verified: true`).
3. **Chữ ký hậu lượng tử phi trạng thái (`SLH-DSA-SHAKE-128f`, NIST FIPS 205):** Nâng cấp `ProofGrid` v2 (`19,256 B` / biên lai `< 100 KB`, khóa bí mật `const` ký không giới hạn) và thêm loại shard `evolve_discovery` kiểm chứng lại bytecode tất định.
4. **Bộ não chạy nền 24/7 (`/hf_space/`):** `Dockerfile` multi-stage nhẹ tối ưu cho 2 vCPU / 16 GB RAM (non-root UID 1000), `daemon.mjs` chạy fuzz + E-Graph + novelty search kèm khoảng nghỉ `300s`, đẩy biên lai về `/receipts_inbox` qua `GH_TOKEN`, và trang trạng thái tối giản chỉ đọc trên cổng `7860`.

### Kích hoạt tự động 2 chiều (chỉ cần dán 3 biến bí mật)
1. Tạo 1 **Hugging Face Space** mới chọn SDK **Docker (Blank)** (ví dụ `ten-cua-ban/vinext-brain`).
2. Vào **GitHub Repo → Settings → Secrets and variables → Actions → New repository secret**:
   - `HF_TOKEN`: Hugging Face Access Token có quyền **Write**.
   - `HF_SPACE_REPO`: tên Space dạng `ten-cua-ban/vinext-brain`.
3. Vào **HF Space → Settings → Variables and secrets → New secret**:
   - `GH_TOKEN`: GitHub Fine-grained PAT có quyền **Contents: Read and write** trên repo này.
   - *(Tùy chọn)* `PROOFGRID_SEED`: chuỗi bí mật bất kỳ để cố định khóa công khai `SLH-DSA-SHAKE-128f` của Space; sau khi Space khởi động, bạn có thể dán khóa công khai hiện trên trang `:7860` vào `receipts_inbox/TRUSTED_PEERS.txt`.

## Ghi chú trung thực về giới hạn
- **Kiểm chứng worktree hiện tại:** `make test && make asan` PASS; `bash scripts/digital_twin.sh` exit 0. Native x86-64 và ESP32 C11 syntax (27/27 TU) PASS; QEMU x86-64, ARMv7 cross/QEMU, Renode và ViNext-OS QEMU boot được báo `skipped_unavailable` do thiếu toolchain/emulator hoặc image tương ứng. Test mới kiểm tra thêm Windows launcher WAV writer với dữ liệu thật.
- **Windows / Android:** Máy sandbox này không có MinGW, Android SDK/NDK, `kotlinc` hay Gradle; do đó Windows PE/APK không được build cục bộ và Kotlin/Android runtime chưa được kiểm chứng tại đây. `make test`, `make asan`, `node tests/test_v31_suite.mjs` cùng strict host C11 syntax/link và Android source integration checks PASS; các kết quả này không thay thế Android Gradle build hay chạy thử trên thiết bị. Release workflow biên dịch/kiểm tra PE x86-64 thật và fail-closed nếu PE đó không được nhúng vào APE; Windows PE hiện chưa Authenticode-signed. APK kiểm thử CI có thể dùng khóa `keytool` tạm. Workflow phát hành yêu cầu đủ bốn GitHub Secrets của keystore và biến repository `ANDROID_RELEASE_CERT_SHA256` (64 ký tự hex từ chứng thư của bản phân phối đáng tin cậy); thiếu cấu hình hoặc sai signer sẽ chặn phát hành, không tự đổi khóa; job xác minh APK signature, bốn ABI và hỗ trợ trang nhớ 16 KB. Release run `50295104320` đã PASS; chưa chạy artifact trên thiết bị Windows/Android vật lý.
- **ESP32:** Mã nguồn ESP-IDF v5.x đã qua kiểm tra cú pháp/kiểu nghiêm ngặt với header stub (27/27 translation units, 0 lỗi, 0 cảnh báo); sandbox thiếu `idf.py` / Xtensa GCC nên chưa link firmware ESP-IDF thật hay nạp thử lên bo mạch ESP32/Phicomm R1 vật lý.
- **Gemini API:** Do sandbox giới hạn tên miền ra ngoài, luồng TLS 1.2/1.3 + SSE + `x-goog-api-key` + kiểm tra CA được kiểm chứng tự động với server HTTPS cục bộ tạo bằng `openssl`.
- **Âm thanh & TTS:** Định dạng MP3/AAC/Opus dùng `ffmpeg` tùy chọn trên Linux (native C11 giải mã trực tiếp WAV/ADPCM/µ-law/A-law/AU); TTS Formant là bộ tổng hợp siêu nhẹ (~12 KB RAM), giọng mang chất tổng hợp cơ học hơn so với mô hình neural nặng.

### Phase 3 integration status

- **SOPH:** The fixed-point local controller exposes compute, adaptation, and exploration signals. The Space daemon scales synthesis and novelty budgets, keeps fuzz verification budgets unchanged, and pauses new cycles at zero compute. Optional `SOPH_BATTERY_PATH` (percent) and `SOPH_THERMAL_PATH` (millidegrees Celsius) supply local readings. The daemon rehydrates its checked `soph.hfdb` state on every controller invocation; a configured unreadable sensor or invalid checkpoint prevents scheduling. This is cycle-boundary control, not live preemption.
- **AEON:** `--dynamic-curriculum --aeon` enables three-scale 2,048-bit HDC trajectory niches and exhaustively grades byte-codec chains, adding up to eight distinct stages per epoch to a 32-stage cap. The daemon reports `aeon_archive` alongside `civitas`. Legacy curriculum invocation keeps the original niche policy.
- **Checkpoints and HIL:** Verified codecs serialize SOPH and up to 128 catoms below 8 KiB. The gated catom simulation API checkpoints at completed steps when its power callback requests suspension. Resume restores the exact PID trajectory; collision counters are segment-local. HIL framing is transport-neutral; it does not authorize hardware commands. The HF workflow accepts comma-separated Space IDs and reports sync or wake failures per Space.
- **Defensive conformance audit:** AEON judges cross-check each retained closed-grammar program with a second byte-vector interpreter over its full finite domain. DYN2 signatures attest replayable results and the exact report, not cryptographic strength or resistance to real-world attacks.
- **HIL exchange:** The POSIX adapter accepts a nonblocking connected stream (TCP or configured raw serial), uses a single deadline, matches request/response sequence and kernel IDs, and never automatically retries a possibly delivered command. Loopback TCP and socket-pair tests cover framing, mismatches and timeouts. Versioned binary64 telemetry adapters round-trip reports from Ising, MZI, SNN/AER, VQE, QEC and matter kernels. These payloads are passive telemetry, not actuator commands. Physical device behavior is not certified.

### Hugging Face: hai Space, hai SDK

- **Space 1:** giữ Docker daemon từ [`hf_space/`](hf_space/), chọn **CPU Basic**. Cấu hình workflow `HF_SPACE_REPO` chỉ chứa các Space **Docker**: workflow này sẽ ghi đè README thành Docker nếu trỏ vào Space Gradio.
- **Space 2:** dùng [`hf_space_gradio/`](hf_space_gradio/), SDK **Gradio**, chạy curriculum AEON thật theo yêu cầu trên CPU. CPU Basic chạy trực tiếp; với ZeroGPU, app đăng ký marker `@spaces.GPU` lúc khởi động nhưng không gọi từ giao diện. Nút Submit chỉ chạy CPU. App không đẩy receipt và không cần token. Không phải daemon chạy nền.

Từ repo, tạo bundle vào một thư mục chưa tồn tại, sau đó upload **nội dung bên trong** vào root của Space 2 (không upload nguyên thư mục lồng). Giữ `sdk: gradio` từ README của bundle; bỏ Dockerfile cũ ở Space 2 nếu còn.

```bash
bash scripts/stage_gradio_space.sh build/space2-gradio
```

Mở tab **App**, dùng seed `42` và bấm **Submit**. JSON phải trả `worker_id: 1`, `compute: CPU` và báo cáo `archive`. Bản Gradio chưa được xác minh trên dịch vụ Hugging Face thật.

## Nâng cấp v10.0 — OMNI-SYNTHESIS GWP-1.0 (6 trụ cột)

- **GWP-1.0**: khung NUM-3 ký `GWP1|<KIND>|<seq>|<body>|S:pk:sig` (SHA3 preimage + seal Verhoeff + cửa sổ replay) và store tĩnh `lexicon_pages/` (5 trang 18,805 B, manifest ký SLH-DSA) để CDN đọc 0-trì trễ.
- **GENESIS-HERMES**: mô hình biện chứng ≤40 token, kỹ năng số chứng minh bằng E-Graph + oracle + MFOTL trước khi mint, GENESIS-AMBIENT tự khóa `money_*`/`msg_*` và tự dọn khi idle.
- **OMNI-ACTUATOR**: SoM+TOON, OS-CATALYST, Macro 8.9xx (miền 8) và vòng cloud ≤15 token + vòng 60 Hz SEAL/SAD 0-ptrace với builder HID (miền 9).
- **OMNI-NARRATIVE**: KG hai thời điểm, sổ foreshadowing, cổng chống hồi sinh MFOTL+SMT (nhân vật DEAD ở chương 500 bị chặn ở 501), Voice DNA, lọc AI-slop; sinh **domain 11..255** động từ đồ thị trạng thái (kiểm đạt + DL ranking + `.vn` tổng hợp).
- **GENESIS-IMMUNE-HARVEST**: 3 đường GWP-SEED (auto/WebMCP/Issue) với alpha-renaming, Local DP, chứng thực ký SLH, thay thế elitist; 2 tầng phân quyền qua `BachDaThan/TRUSTED_PEERS.txt`; `no-egress`.
- Số đo: bench token mọi kịch bản ≥15% (SoM −75,7%, frame −99,2%, query −99,3%); test v10.0: wire **15/0**, hermes **23/0**, narrative **35/0**, actuator **17/0**, seed **20/0**, forge **600/0**.

