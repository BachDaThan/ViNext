# AGENTS.md — Hiến Pháp Chỉ Huy Dự Án INFINITE-GENESIS

## 1. Quy tắc bất di dịch
- Bắt buộc đọc toàn bộ `ARCHITECTURE_MASTER.md` trước khi viết mã. Tuyệt đối không lược bỏ bất kỳ trụ cột nào trong 23 trụ cột công nghệ.
- **Quy tắc Độc Lập Tuyệt Đối (Self-Hosting):** Chỉ dùng Rust ở Stage 0 làm công cụ khởi tạo ban đầu. Ngay sau khi lõi hoạt động, bắt buộc xây dựng Bộ sinh mã máy trực tiếp (`Omni-LIR` Two-Pass Emitter không dùng LLVM/GCC) và thực hiện Self-Hosting (viết lại trình biên dịch bằng chính cú pháp ngôn ngữ mới) để xóa bỏ hoàn toàn sự phụ thuộc vào Rust.
- **Quy tắc Tuân Thủ Chính Sách GitHub:** Chỉ kết nối tới các bể tài nguyên tính toán công cộng mở hợp pháp hoặc nút cộng đồng tự nguyện (Opt-in); tuyệt đối không quét trái phép mạng bên ngoài hay chạy tác vụ gây quá tải máy chủ GitHub Actions.
- Không dùng giải pháp giả lập sơ sài (mock/placeholder) cho các thuật toán lõi.

## 2. Cấu trúc thư mục chuẩn của hệ thống
- `/core`: Lõi trình biên dịch tự chủ (Self-Hosted) + Two-Pass Native Emitter (`Omni-LIR`) + Versioned E-Graph (`egglog`) + Differential Dataflow + Bộ chứng minh toán học Z3/SMT + `evolve_engine`.
- `/compression`: Động cơ nén Holographic Sub-1-Bit, BitNet 1.58-bit, Kolmogorov Seed, Tensor Network Contraction và Rút trích chống phình to (Anti-Bloat).
- `/grammar`: Bộ phân tích ngữ nghĩa đa quốc gia phi-LLM (Tiếng Việt, Anh, Nhật, Hàn...) + Bidirectional UI binding.
- `/graphics_physics`: Động cơ đồ họa phương trình Neural SDF, Neural Texture Compression và Toán tử vật lý PINO.
- `/ai_train`: Bộ huấn luyện AI không lan truyền ngược (Forward-Forward + MeZO + One-Shot Distillation) và lõi ký ức HDC Vector.
- `/security`: Lá chắn Zero-Trust Capabilities, Polymorphic MTD (xáo trộn RAM 10ms), Mật mã hậu lượng tử ML-KEM/ML-DSA, MFOTL Agent Guardrails và Time-Travel Debugger.
- `/targets`: Bộ xuất mã đa thiết bị (WebAssembly 3.0/WAMR, APE Fat Binary, Bare-Metal 36KB, Firmware độc lập cho Phicomm R1 & ESP32, FPGA/Photonic Co-Synthesis) + Headless `wgpu` & `ProofGrid` P2P Worker.
- `/mcp`: Server chuẩn Model Context Protocol + `llms.txt` + `agent-card.json` để kết nối mọi AI toàn cầu.
- `/.github/workflows`: Quy trình tự tiến hóa toán học 24/7 (`pure-evolution.yml`).

## 3. Tiêu chuẩn kiểm chứng bắt buộc
1. Mọi thay đổi mã nguồn phải vượt qua kiểm chứng toán học và kiểm tra kích thước nhị phân (đảm bảo thiết bị RAM < 1MB chạy được).
2. Mọi gói dữ liệu nhận từ mạng lưới tính toán bên ngoài bắt buộc phải kèm bằng chứng xác thực ZK-Proof / SMT hợp lệ trước khi hợp nhất.
