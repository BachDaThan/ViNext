# AGENTS.md — Hiến Pháp Chỉ Huy Dự Án INFINITE-GENESIS (ViNext v10.5 OMNI-SYNTHESIS — HLM-DAG & INFINITE CONTEXT ENGINE)

## 1. Quy tắc bất di dịch
- Bắt buộc đọc toàn bộ `ARCHITECTURE_MASTER.md` trước khi viết mã. Tuyệt đối không lược bỏ bất kỳ trụ cột nào trong 23 trụ cột công nghệ.
- **Quy tắc Độc Lập Tuyệt Đối (Self-Hosting):** Chỉ dùng Rust ở Stage 0 làm công cụ khởi tạo ban đầu. Ngay sau khi lõi hoạt động, bắt buộc xây dựng Bộ sinh mã máy trực tiếp (`Omni-LIR` Two-Pass Emitter không dùng LLVM/GCC) và thực hiện Self-Hosting (viết lại trình biên dịch bằng chính cú pháp ngôn ngữ mới) để xóa bỏ hoàn toàn sự phụ thuộc vào Rust.
- **Quy tắc Tuân Thủ Chính Sách GitHub:** Chỉ kết nối tới các bể tài nguyên tính toán công cộng mở hợp pháp hoặc nút cộng đồng tự nguyện (Opt-in); tuyệt đối không quét trái phép mạng bên ngoài hay chạy tác vụ gây quá tải máy chủ GitHub Actions.
- Không dùng giải pháp giả lập sơ sài (mock/placeholder) cho các thuật toán lõi.
- **Quy tắc Bảy Trụ Cột v9.0 (OMNI-SYNTHESIS):** Không được lược bỏ bất kỳ trụ cột nào trong 7 trụ cột v9.0 — (1) skill bundle zero-server `.agents/skills/vinext-omni/`, (2) NUM-3 + hyper_router `core/omni_num.*`, (3) OMNI-LEXICON 5 lớp `ai_train/omni_lexicon.*`, (4) DEI/QD + `ERR_LAZY_SOLUTION` `core/dgm_archive.*`, (5) SOMA-PULSE + synesthesia SNN, (6) OMNI-BRIDGE (MCP 2026-07-28 + A2A v1.0 + WebMCP + clipboard mobile), (7) workflow quarantine ingest `.github/workflows/ingest-omni-lexicon.yml`. Mỗi module mới phải so sánh ≥3 phương án thuật toán (chu kỳ CPU, phủ cạnh sáng tạo, phòng vệ đối kháng) rồi chọn/ghép theo tư duy Darwin Gödel Machine.
- **Quy tắc Số Đo Thật:** mọi số trong `STATUS.md`/`README.md`/`llms.txt` phải là số đo được trong worktree; phần không chạy được ghi `skipped_unavailable` — không bao giờ ghi skip thành pass. Benchmark token (`scripts/bench_omni_tokens.mjs`) chỉ ghi `real` khi dùng BPE thật; Gemini/Qwen là heuristic phải gắn `estimated:true`.
- **Quy tắc Bốn Hạng Mục Đóng Gói v9.1 (VINEXT-OMNI-CAPSULE):** không được lược bỏ bất kỳ hạng mục nào — (1) `targets/omni_wasm_capsule.c` → `vinext_omni.component.wasm` (<150 KB,0 import, NUM-3/SOMA/lexicon/SLH-DSA), (2) `./vinext pack --capsule` → `vinext-omni-capsule.com` (<450 KB, APE + ZIP tail Kolmogorov-HDC lexicon + `root_pk` + wasm×2 + preview SDF `.ppm`/TTS `.wav` offline), (3) `offline_delta_box.vndelta` (<16 KB, Verhoeff + SHA-256) + `./vinext sync-offline` → `repository_dispatch` vào gate `.github/workflows/ingest-omni-lexicon.yml`, (4) nâng cấp `.agents/skills/vinext-omni/SKILL.md` + dispatcher `run.sh` (native trước, fallback wasm im lặng) và `release-omega.yml` (PE32+ MinGW thật + `vinext-skill-pack.zip` + SLH ký + `SHA256SUMS.txt`). Mỗi hạng mục phải so sánh ≥3 phương án (tỷ lệ nén Kolmogorov-HDC, tương thích sandbox rootless, tốc độ verify offline) rồi chọn/ghép theo DGM — số đo phải ghi **sandbox-measured tách khỏi CI-Release real-PE**.
- **Quy tắc Bảy Hạng Mục v10.5 (HLM-DAG & INFINITE CONTEXT ENGINE):** không được lược bỏ — (1) `core/hlm_dag.{h,c}` C11 thuần, **0 malloc hot path**, dùng chung `scratch_arena`64 KB, **RAM làm việc HLM ≤8.192 B** (đo thực tế7.960 B),3 tầng Hot (5 lượt cuối + hiến pháp MFOTL nguyên văn) / Warm (mỗi8 lượt cũ ->1 `hlm_node_t` RPN+HDC-2048+page_id) / Cold (mọi byte gốc -> LZ77+rANS+CRC32+SLH-DSA, không xóa gì), `hlm_expand(page_id)` **khớp từng byte <1 ms trên5.000+ sự kiện** và **fail-closed** khi xâm hại; (2) tích hợp `core/genesis_cosmos.c` phase5c (5.003 sự kiện tất định) + `core/omni_narrative.*` (feed triples + `nrt_bitemporal_audit`); (3) `core/seed_atlas.*` trailer **HLM1** (root sha256 descriptor hai phía tự tái tính) sau FAR1, crystal ≤4.096 B, ký lại SLH-DSA; `scripts/seed_atlas.mjs` đọc `build/hlm_session_stats.json` và **chốt B1-B4** (không tin engine tự chốt); (4) tab **HLM-DAG Memory Tree** trong `grammar/ui_studio.html` (`HLM_DATA` +4 panel); (5) **BPE thật ≥92,0% cả o200k lẫn cl100k** trên cặp `build/hlm_session_{verbose,wire}.txt` với hot-5 + MFOTL nguyên văn, giữ xanh toàn bộ cổng v10.4; (6) meta-harness: `scripts/omega_multiverse.mjs` **cổng (f)** + `tests/test_v105_hlm.c` + `tests/test_v105_suite.mjs` nối vào `make test` và `make asan`, `process.exit(1)` trừ khi đủ (a) hard_failures=0, CRC_ub≤0,01, CP_99≤0,01, compiler≤131.072, MemSiz<1 MB, Stage1==2==3, CIVITAS65.536, **HLM RAM≤8.192**, (b) BPE ≥92 cả hai encoder + hot5/MFOTL nguyên văn, (c) **≥64 lá ngẫu nhiên từ sự kiện1..5000 expand khớp SHA-256**, tamper fail-closed, bi-temporal không drift, (d) mọi cổng v10.4 + crystal ≤4.096 + tab mới; (7) tài liệu trung thực: tách số sandbox vs CI-Release, `skipped_unavailable` không bao giờ tính pass, commit sạch, PR mở rồi **chờ lệnh merge**. Mỗi module so sánh ≥3 phương án thuật toán (chu kỳ, phủ cạnh, phòng vệ đối kháng) rồi chọn/ghép theo DGM + Open-Ended Stepping Stones.

- **Quy tắc Kiểm Chứng v9.0:** mọi thay đổi phải qua `make test && make asan`, `make bootstrap` (giữ `Stage 1==2==3`, `<= 150 KB`, `MemSiz < 1 MB`), `bash scripts/digital_twin.sh` và cổng `scripts/conformal_gate.mjs` (`hard_failures = 0`, `R_hat_CRC <= 0.01`, `CP_99 <= 0.01`).

- **Quy tắc Sáu Hạng Mục OMEGA v10.4 (RED QUEEN FACTIONS & AUTOPOIETIC CIVILIZATION):** không được lược bỏ — (1) `core/genesis_cosmos.{h,c}` multiverse ≥4 worldline + Wormhole Bridge (HDC FlashDB v2), (2) thang Kardashev-Ω5 cấp, (3) `core/society.*` xã hội tự tạo12 archetype + Role Mitosis + CIVITAS-2.0 + Hiến pháp MFOTL8 luật, (4) `core/seed_atlas.*` + `scripts/seed_atlas.mjs` (crystal ≤4.096 B,144 seed, ký SLH-DSA, trailer FAR1 territory24 byte) + tab **Multiverse & Seed Map** + tab **Red Queen** trong `grammar/ui_studio.html`, (5) cổng sáng tạo (a)-(d) qua `scripts/omega_multiverse.mjs` → `build/v10_omega_multiverse_report.json` (BPE thật ≥85%, `process.exit(1)` khi hỏng), (6) `core/factions.{h,c}` 4 phe HDC + Red Queen >=12 war + Synthesis >=16 (e-graph + AND-OR proof-DAG) + stratification4 tầng + social elevator/duty >=4 vòng + Black Swan >=4 + hiệp ước MFOTL >=3 + Underdog Coalition, cổng (a)-(e) qua `scripts/omega_multiverse.mjs` (BPE >=88%, `process.exit(1)` khi hỏng). Mỗi module so sánh ≥3 phương án thuật toán; tách số sandbox vs CI-Release; `skipped_unavailable` không bao giờ tính pass

## 2. Cấu trúc thư mục chuẩn của hệ thống
- `/core`: Lõi trình biên dịch tự chủ (Self-Hosted) + Two-Pass Native Emitter (`Omni-LIR`) + Versioned E-Graph (`egglog`) + Differential Dataflow + Bộ chứng minh toán học Z3/SMT + `evolve_engine`.
- `/compression`: Động cơ nén Holographic Sub-1-Bit, BitNet 1.58-bit, Kolmogorov Seed, Tensor Network Contraction và Rút trích chống phình to (Anti-Bloat).
- `/grammar`: Bộ phân tích ngữ nghĩa đa quốc gia phi-LLM (Tiếng Việt, Anh, Nhật, Hàn...) + Bidirectional UI binding.
- `/graphics_physics`: Động cơ đồ họa phương trình Neural SDF, Neural Texture Compression và Toán tử vật lý PINO.
- `/ai_train`: Bộ huấn luyện AI không lan truyền ngược (Forward-Forward + MeZO + One-Shot Distillation) và lõi ký ức HDC Vector.
- `/security`: Lá chắn Zero-Trust Capabilities, Polymorphic MTD (xáo trộn RAM 10ms), Mật mã hậu lượng tử ML-KEM/ML-DSA, MFOTL Agent Guardrails và Time-Travel Debugger.
- `/targets`: Bộ xuất mã đa thiết bị (WebAssembly 3.0/WAMR, APE Fat Binary, Bare-Metal 36KB, Firmware độc lập cho Phicomm R1 & ESP32, FPGA/Photonic Co-Synthesis) + Headless `wgpu` & `ProofGrid` P2P Worker.
- `/mcp`: Server chuẩn Model Context Protocol + `llms.txt` + `agent-card.json` để kết nối mọi AI toàn cầu.
- `/.github/workflows`: Quy trình tự tiến hóa toán học 24/7 (`pure-evolution.yml`) + quarantine ingest 2 tầng (`ingest-omni-lexicon.yml`).
- `/.agents/skills/vinext-omni`: Skill bundle zero-server (YAML progressive disclosure ~100 token) — liên kết `.claude/skills/`, `.gemini/skills/`, `.github/skills/`, đóng gói `bundle/vinext.com` + `bundle/sdf_engine.wasm`.
- `/scripts`: CRC gate, digital twin, benchmark token v9.0 (`bench_omni_tokens.mjs`) và T1 quarantine (`quarantine_lexicon.mjs`).
- `/targets`: v9.1 capsule — `omni_wasm_capsule.c` (wasm), `omni_capsule_tool.c` (payload ELF), `offline_delta.c` (box + sign-file), `gen_capsule_data.c`, `wasm_shim.c` + `freestanding/` (libc subset cho wasm), `vinext_pack --capsule`.
- `.agents/skills/vinext-omni/`: SKILL.md v9.1.0 + `run.sh` (native→wasm dispatcher) + `capsule_wasm.mjs` + capsule `.com`/wasm/tail artifacts (committed).

## 3. Tiêu chuẩn kiểm chứng bắt buộc
1. Mọi thay đổi mã nguồn phải vượt qua kiểm chứng toán học và kiểm tra kích thước nhị phân (đảm bảo thiết bị RAM < 1MB chạy được).
2. Mọi gói dữ liệu nhận từ mạng lưới tính toán bên ngoài bắt buộc phải kèm bằng chứng xác thực ZK-Proof / SMT hợp lệ trước khi hợp nhất.

## Mở rộng trong ViNext v10.1 — GENESIS-COSMOS (4 hạng mục, anti-laziness)

1. **Kỷ luật bộ nhớ + sandbox tự cấp**: một scratch arena tĩnh **64 KB**
   (`core/scratch_arena.{h,c}`, canary + scope) dùng chung cho E-Graph,
   Bi-Temporal KG, Category Functor, GWP-1.0, GENESIS-COSMOS; dữ liệu lớn
   (truyện 1.000 chương, trang 4 KB) đẩy ra FlashDB v2 (`hdcmem_*`) +
   Kolmogorov Pager cửa sổ payload **≤8 KB** (`tests/test_v10_ooc.c`).
   `/tmp/tools` tự cấp qua `scripts/provision_tools.sh`: **zig 0.17.1**
   (PyPI) → PE32+ thật `native_pe:1`; **wasmtime-py 51** chạy WASM thật;
   qemu-user bị chặn redirect GitHub → `skipped_unavailable` (không tính pass).
2. **Bốn hợp chất late-2026**: Meta-Harness **EVOLVE-BLOCK** (2 marker
   `<!-- EVOLVE-BLOCK -->` trong SKILL.md + bandit `hyper_router_block_*`
   + `scripts/evolve_block.mjs`); **AND-OR Proof-DAG**
   (`core/proof_dag.{h,c}` → mint `pd_*` band 940..949); **Session TokCom
   + C-GRiD** (`core/tokcom.{h,c}`); **EvoPathBench** (`core/evopath.{h,c}`
   audit từng bước EG+SMT+MFOTL, digest `chain_sha8`).
3. **GENESIS-COSMOS** (`core/genesis_cosmos.{h,c}`,
   `scripts/genesis_cosmos.mjs`): 5 vai (Proposer/Solver/Toolsmith/
   Adversary/Judge) trên CIVITAS 65.536 credit; 14 lĩnh vực (13 đặt tên +
   carrier zero-shot 40 tình huống → miền 11..255), ≥10 ngôn ngữ + slang;
   **240 public + 80 hidden holdout** (holdout chỉ sinh ra SAU khi 4 gate
   xanh, ≤3 vòng, `process.exit(1)` nếu hụt): (a) conformal hard=0
   & R̂_CRC≤0.01 & CP₉₉≤0.01, (b) MemSiz<1.048.576 B & genesis_compiler
   ≤131.072 B, (c) BPE thật o200k/cl100k ≥80%, (d) ≥12 skill + ≥10 miền
   + QD-Score +20% so với vòng khởi tạo.
4. **Báo cáo**: bảng 3 cột Before(v10.0)-vs-After(v10.1) trong
   `build/v10_cosmos_benchmark.json`; tests: `tests/test_v101_core.c`
   (41 checks, gồm regression “poison tự biện” 14/14),
   `tests/test_v10_ooc.c` (19), `tests/test_v101_suite.mjs` (12).

## Mở rộng trong ViNext v10.0 — OMNI-SYNTHESIS GWP-1.0 (6 trụ cột, số đo sandbox)

1. **Pillar 1 — Capsule+WASI**: `targets/vinext_omni.component.wasm` **48,673 B < 150 KB, 0 import**; `vinext-omni-capsule.com` **174,468 B < 450 KB**; `vinext-skill-pack.zip` (`llms.txt` **v2.2**, `grammar/num_wire.gbnf`, capsule).
2. **Pillar 2 — GENESIS-WIRE GWP-1.0** (`core/genesis_wire.{h,c}`): frame `GWP1|<KIND>|<seq>|<body>|S:<pk>:<sig>` — SHA3-256 preimage, seal Verhoeff nối chuỗi, cửa sổ replay `(last, last+64]`; store tĩnh `lexicon_pages/page_000..page_004.bin` (**5 trang, 18,805 B**) + `manifest.json` ký SLH-DSA (**`pk=771fd145…725`**, `manifest_sha256=e525bbed…38e`, `manifest.gwp` đóng khung `GWP1|MANI|…`); JS↔C interop rc=0. Test **15 PASS / 0 FAIL**.
3. **Pillar 3 — GENESIS-HERMES** (`core/genesis_hermes.{h,c}`): mô hình người dùng biện chứng (HDC 2048 + FlashDB, bơm ngữ cảnh ≤40 token), kỹ năng số đã chứng minh (E-Graph affine + oracle hữu hạn + hậu kiện MFOTL → mint NUM-3), GENESIS-AMBIENT (lối tắt ZTA, MFOTL khóa `money_*`/`msg_*`, tự dọn khi idle). Test **23 PASS / 0 FAIL**.
4. **Pillar 4 — OMNI-ACTUATOR** (`targets/omni_actuator.{h,c}`): domain 8 — Set-of-Mark + TOON (4.505→1.095 B, DGM 3 cách: JSON/CSV/role-dict), OS-CATALYST run-length (606→499 B), Macro 8.9xx fingerprint đẳng cấu + replay 0-token; domain 9 — vòng tactical cloud ≤15 token (`t9|hp74|e-19|…`) + vòng phản xạ 60 Hz SEAL-BitNet 1.58-bit + SAD tìm dịch chuyển exhaustive (khôi phục (3,−2)), `ptrace_calls=0`, builders báo HID boot-protocol trong `core/drivers/usb_hid.vn` (forge **600 ca, 0 diffs**). Test **17 PASS / 0 FAIL**.
5. **Pillar 5 — OMNI-NARRATIVE** (`core/omni_narrative.{h,c}`): KG hai thời điểm `[chapter_start, chapter_end)`, Sổ Foreshadowing (trồng/trả/audit), cổng MFOTL+SMT chống hồi sinh (**nhân vật DEAD ở ch.500 bị chặn ở ch.501**; comeback chỉ qua `nrt_resurrect` one-shot), Voice DNA (HDC bundle, ngưỡng ≤400 hamming), bộ lọc AI-slop (ngưỡng 50), `story_state.hfdb` SHA3-tag fail-closed; **domain 11..255** sinh động qua `core/domain_functor.{h,c}` (kiểm đạt + DL ranking + tổng hợp `.vn` đã audit). Test **35 PASS / 0 FAIL**.
6. **Pillar 6 — GENESIS-IMMUNE-HARVEST** (`scripts/gwp_seed.mjs`): 3 đường GWP-SEED — auto zero-prompt (inbox opt-in) / WebMCP 0-touch / Issue GitHub 1-touch; alpha-renaming + chứng minh affine + oracle exact + **Local DP** (clip 20, Laplace) + **tế bào chứng thực ZK-SMT ký SLH** (`zkslith`); thay thế elitist (hòa → giữ incumbent); **2 tầng phân quyền** `BachDaThan/TRUSTED_PEERS.txt` → auto-merge, người lạ → PR dán nhãn `verified-community-seed`; **`no-egress`** (0 primitive mạng trong source, test tự kiểm). Test **20 PASS / 0 FAIL**.
7. **Bench** `scripts/bench_omni_tokens.mjs` (đo encoder C thật, `on_est_tokens=ceil(B/4)`): SoM 1.127→274 token (−75.7%), action-run −17.8%, cloud pulse −71.4%, frame delta −99.2%, story_state −16.4%, chapter query −99.3% — **mọi kịch bản ≥15%**.

