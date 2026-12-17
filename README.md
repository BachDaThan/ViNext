# INFINITE-GENESIS (ViNext)

Bản triển khai thực nghiệm gọn nhẹ, tự biên dịch chính mình (self-hosted) của dự án **INFINITE-GENESIS** trên đủ **9 thư mục chức năng** theo `AGENTS.md` và `ARCHITECTURE_MASTER.md` (chi tiết đối chiếu trung thực từng trụ cột xem tại **[STATUS.md](STATUS.md)**).

## Cấu trúc 9 thư mục
- `/core` — Trình biên dịch Stage 0 (`core/stage0/genesis0.c`, C11 thuần) và bản tự biên dịch (`core/selfhost/genesis.vn`) sinh trực tiếp `Omni-LIR` → mã máy **ELF64 x86-64 (W^X)** không dùng LLVM/GCC/libc; cùng BLAKE3-256 + zero-alloc cache, Versioned E-Graph, SAT + Difference Logic solver, Differential Dataflow + Algebraic Lenses, Gradual Typing + Effects + Partial Evaluator, CLI thống nhất và `evolve_engine` (E-Graph + STOKE + Anti-Bloat + MAP-Elites).
- `/compression` — BitNet b1.58 (5 trit/byte, GEMV không phép nhân), VQ block 0.5 bpw, nén lossless LZ77 + rANS (tự fallback raw theo giới hạn Shannon), Truncated SVD, tối ưu chuỗi tensor và checkpoint time-folding $O(\sqrt{T})$.
- `/grammar` — Parser đa ngôn ngữ phi-LLM (EN/VI/JA/KO) → AST chuẩn + Anchor round-trip verifier, cùng Bidirectional Live UI (`grammar/bidi_ui_server.mjs`, `ui_studio.html`).
- `/graphics_physics` — Raymarcher 3D SDF (0 đa giác) + Radiance Cache (xuất PPM), SIREN Neural SDF, Neural Texture Compression và bộ giải phổ PINO 1D (FFT radix-2).
- `/ai_train` — Forward-Forward (0 backprop), MeZO (bộ nhớ gradient O(1)), One-Shot Distillation, HDC 2048-bit và FlashDB nối đuôi có CRC32.
- `/security` — SHA3-256/SHAKE (FIPS 202), ML-KEM-512 tham khảo (FIPS 203), chữ ký hậu lượng tử XMSS/WOTS+, Zero-Trust Capabilities + Honey-Tokens, userspace Polymorphic MTD (`mmap` + XOR + `volatile` scrub), MFOTL monitor và Time-Travel Debugger.
- `/targets` — Bộ xuất `.wasm` thật (chạy trên Node.js), C11, mã hóa lệnh gốc RV64I/AArch64 + ELF64 stub, Verilog-2001 RTL, codec G.711 µ-law, template firmware ESP32/Phicomm R1, ring buffer SPSC lock-free (10 kHz PID) và ProofGrid TCP cục bộ (`127.0.0.1`, xác thực Freivalds + XMSS trước khi hợp nhất).
- `/mcp` — MCP JSON-RPC 2.0 server (`mcp/server.mjs`, 0 thư viện ngoài), `agent-card.json` và `llms.txt`.
- `/.github/workflows` — **Genesis Guardian Bot** (`ci.yml`: build `-Werror`, bootstrap Stage 0→1→2→3 khớp SHA-256, test 9 thư mục, ASan+UBSan, tự comment báo cáo lên PR) và **Pure Evolution Bot** (`pure-evolution.yml`: tự chạy E-Graph + STOKE mỗi 6 tiếng và kiểm tra hồi quy trước khi commit).

## Chạy nhanh (Linux x86-64, GCC + Node.js 22)
```bash
# Biên dịch Stage 0, bootstrap tự chủ Stage 1 == Stage 2 == Stage 3, và build toàn bộ test
make all

# Chạy toàn bộ bộ kiểm thử cho cả 9 thư mục + kiểm tra kích thước nhị phân & MemSiz < 1 MB
make test

# Kiểm toán bộ nhớ với AddressSanitizer & UndefinedBehaviorSanitizer
make asan

# Biên dịch & chạy ví dụ tiếng Việt bằng trình biên dịch tự chủ
./build/genesis_compiler examples/hello_vi.vn -o build/hello_vi --tiny
./build/hello_vi

# Chạy động cơ tiến hóa Zero-API (E-Graph + STOKE + Anti-Bloat)
make evolve

# Mở Bidirectional Live UI (http://localhost:4173)
make ui

# Chạy MCP server qua stdio
make mcp
```

## Ghi chú trung thực
- Toàn bộ thuật toán lõi đều chạy thật, không dùng mock/stub; các giới hạn so với bản thiết kế lý tưởng (chẳng hạn giới hạn nén Shannon, bản ML-KEM-512 chưa kiểm toán constant-time, thiếu phần cứng ESP32/Phicomm R1/GPU/quang tử, Stage 0 dùng C11 thay Rust do môi trường thiếu `rustc`) được ghi rõ trong **[STATUS.md](STATUS.md)**.
