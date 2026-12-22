# AGENTS.md — Hiến Pháp Chỉ Huy Dự Án INFINITE-GENESIS (ViNext v9.0 OMNI-SYNTHESIS)

## 1. Quy tắc bất di dịch
- Bắt buộc đọc toàn bộ `ARCHITECTURE_MASTER.md` trước khi viết mã. Tuyệt đối không lược bỏ bất kỳ trụ cột nào trong 23 trụ cột công nghệ.
- **Quy tắc Độc Lập Tuyệt Đối (Self-Hosting):** Chỉ dùng Rust ở Stage 0 làm công cụ khởi tạo ban đầu. Ngay sau khi lõi hoạt động, bắt buộc xây dựng Bộ sinh mã máy trực tiếp (`Omni-LIR` Two-Pass Emitter không dùng LLVM/GCC) và thực hiện Self-Hosting (viết lại trình biên dịch bằng chính cú pháp ngôn ngữ mới) để xóa bỏ hoàn toàn sự phụ thuộc vào Rust.
- **Quy tắc Tuân Thủ Chính Sách GitHub:** Chỉ kết nối tới các bể tài nguyên tính toán công cộng mở hợp pháp hoặc nút cộng đồng tự nguyện (Opt-in); tuyệt đối không quét trái phép mạng bên ngoài hay chạy tác vụ gây quá tải máy chủ GitHub Actions.
- Không dùng giải pháp giả lập sơ sài (mock/placeholder) cho các thuật toán lõi.
- **Quy tắc Bảy Trụ Cột v9.0 (OMNI-SYNTHESIS):** Không được lược bỏ bất kỳ trụ cột nào trong 7 trụ cột v9.0 — (1) skill bundle zero-server `.agents/skills/vinext-omni/`, (2) NUM-3 + hyper_router `core/omni_num.*`, (3) OMNI-LEXICON 5 lớp `ai_train/omni_lexicon.*`, (4) DEI/QD + `ERR_LAZY_SOLUTION` `core/dgm_archive.*`, (5) SOMA-PULSE + synesthesia SNN, (6) OMNI-BRIDGE (MCP 2026-07-28 + A2A v1.0 + WebMCP + clipboard mobile), (7) workflow quarantine ingest `.github/workflows/ingest-omni-lexicon.yml`. Mỗi module mới phải so sánh ≥3 phương án thuật toán (chu kỳ CPU, phủ cạnh sáng tạo, phòng vệ đối kháng) rồi chọn/ghép theo tư duy Darwin Gödel Machine.
- **Quy tắc Số Đo Thật:** mọi số trong `STATUS.md`/`README.md`/`llms.txt` phải là số đo được trong worktree; phần không chạy được ghi `skipped_unavailable` — không bao giờ ghi skip thành pass. Benchmark token (`scripts/bench_omni_tokens.mjs`) chỉ ghi `real` khi dùng BPE thật; Gemini/Qwen là heuristic phải gắn `estimated:true`.
- **Quy tắc Bốn Hạng Mục Đóng Gói v9.1 (VINEXT-OMNI-CAPSULE):** không được lược bỏ bất kỳ hạng mục nào — (1) `targets/omni_wasm_capsule.c` → `vinext_omni.component.wasm` (<150 KB,0 import, NUM-3/SOMA/lexicon/SLH-DSA), (2) `./vinext pack --capsule` → `vinext-omni-capsule.com` (<450 KB, APE + ZIP tail Kolmogorov-HDC lexicon + `root_pk` + wasm×2 + preview SDF `.ppm`/TTS `.wav` offline), (3) `offline_delta_box.vndelta` (<16 KB, Verhoeff + SHA-256) + `./vinext sync-offline` → `repository_dispatch` vào gate `.github/workflows/ingest-omni-lexicon.yml`, (4) nâng cấp `.agents/skills/vinext-omni/SKILL.md` + dispatcher `run.sh` (native trước, fallback wasm im lặng) và `release-omega.yml` (PE32+ MinGW thật + `vinext-skill-pack.zip` + SLH ký + `SHA256SUMS.txt`). Mỗi hạng mục phải so sánh ≥3 phương án (tỷ lệ nén Kolmogorov-HDC, tương thích sandbox rootless, tốc độ verify offline) rồi chọn/ghép theo DGM — số đo phải ghi **sandbox-measured tách khỏi CI-Release real-PE**.
- **Quy tắc Kiểm Chứng v9.0:** mọi thay đổi phải qua `make test && make asan`, `make bootstrap` (giữ `Stage 1==2==3`, `<= 150 KB`, `MemSiz < 1 MB`), `bash scripts/digital_twin.sh` và cổng `scripts/conformal_gate.mjs` (`hard_failures = 0`, `R_hat_CRC <= 0.01`, `CP_99 <= 0.01`).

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
