# INFINITE-GENESIS — ViNext v3.1 (Adversarial World Simulation & Conformal Self-Validation)

Ngôn ngữ lập trình **tự biên dịch chính mình (self-hosted, 0 LLVM/libc)** kèm thư viện chuẩn `std.vn`, ngăn xếp mạng TCP/TLS/HTTPS + Gemini SSE streaming, giải mã âm thanh & TTS offline (tiếng Việt 6 thanh + tiếng Anh), ký ức HDC FlashDB v2, firmware hoàn chỉnh cho **ESP32 (ESP-IDF v5.x)** & **Phicomm R1 (Linux ARM)**, và **Bidirectional Live UI + 3D SDF Studio 60 FPS** (WebGL + WebAssembly 1.0).

Chi tiết đối chiếu trung thực từng trụ cột và giới hạn thực tế xem tại **[STATUS.md](STATUS.md)**.

## Bắt đầu nhanh bằng 1 lệnh duy nhất

```bash
# Cài đặt, biên dịch toàn bộ ViNext v2.0 (Stage 0→1→2→3 khớp SHA-256) và chạy đủ bộ test:
./vinext setup
```

### Các lệnh sử dụng hằng ngày (`./vinext`)
| Nhu cầu | 1 lệnh duy nhất |
|---|---|
| Chạy chương trình tiếng Việt v2.0 (`std.vn`, `cấu_trúc`, `lặp`, `Vec`, `Map`) | `./vinext run examples/v2_showcase_vi.vn` |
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

## Mới trong ViNext v3.1 — Mô phỏng Thế giới Đối kháng & Tự kiểm chứng Conformal
1. **Đóng gói Đa nền tảng (`./vinext pack`, `targets/ape_packer.{h,c}`, `targets/vinext_pack.c`):** Xuất đồng bộ **PC APE Polyglot** (`vinext.com`: `MZ` + `PE32+` di dời tại `0x400` + PKZIP CRC32 + chạy trực tiếp trên POSIX `sh`/`bash`/`./vinext.com`), **Mobile** (Android JNI/Kotlin/CMake + iOS SwiftPM/C-ABI + Wasm 1.0), **Smart TV / Web** (PWA 60 FPS WebAssembly 1.0 kèm điều khiển D-pad/remote webOS/Tizen/Android TV), và **Embedded/Robotics** (RV64I/AArch64 ELF64, Verilog-2001 ALU, `renode_esp32.resc`, Phicomm R1 ARMv7) cùng `build-manifest.json` SHA3-256.
2. **Crash Telemetry Ẩn danh (Opt-in, `security/crash_telemetry.{h,c}`, `.github/workflows/crash-triage.yml`):** Mặc định **tắt**; khi bật `--opt-in`, bắt lỗi tín hiệu bằng handler async-signal-safe, đóng gói trace Time-Travel Debugger, tự động tẩy PII/token/đường dẫn/IP/email, gửi lên GitHub Issues qua `net_tls.c` (bỏ qua êm nếu thiếu `GH_TOKEN`), và được `crash-triage.yml` tự động lọc trùng & replay an toàn.
3. **Adversarial World Architect & Autonomous Metamorphic Testing (`core/world_sim.{h,c}`, `hf_space/`):** Đột biến tiến hóa kịch bản thảm họa (Robotics PID/SPSC, FlashDB mất điện/lật bit, Network SSE/JSON chia mảnh + fuzz, Audio header hỏng) kết hợp kiểm thử biến chất tự động (3D SDF, TTS Formant, LZ77/rANS/BitNet). Tích hợp thẳng vào vòng lặp 24/7 của Hugging Face Space.
4. **Hardware Digital Twins & Conformal Risk Control Gate (`scripts/digital_twin.sh`, `scripts/conformal_gate.mjs`):** Mô phỏng ARMv7 & x86-64 thật bằng QEMU trên GitHub Actions `ubuntu-latest` (kèm script Renode ESP32), và chặn merge vào `main` trong `pure-evolution.yml` nếu không đạt cận rủi ro **Conformal Risk Control** hữu hạn mẫu ($\hat{R}^+_{\text{CRC}} \le 0.01$, $\text{CP}_{99} \le 0.01$, `hard_failures = 0`). *(Lưu ý: CRC là bảo chứng xác suất hữu hạn mẫu dưới giả định khả hoán, không phải 0% lỗi tuyệt đối dưới dịch chuyển phân phối bất kỳ.)*

## Mới trong ViNext v3.0 — Tiến hóa Đám mây Tự động 100% (GitHub ↔ Hugging Face Space)
1. **DCE ở cấp linker (`0.3.0-vinext`):** Loại bỏ hàm không gọi tới từ `main` và helper `print_str`/`print_int` thừa trong cả Stage 0 & Stage 2 (giữ `Stage 1 == Stage 2 == Stage 3` khớp SHA-256). Ví dụ: `import "std.vn"` + `abs_i64(-42)` chỉ còn **472 byte** (giảm ~98% so với ~23 KB); `v2_showcase_vi.vn` giảm `23,920 B` → **12,472 byte**.
2. **Sáng tạo mở & Chưng cất chống phình (`core/evolve_engine.c`, `core/evolve_isa.h`):** Tích hợp **Open-Ended Novelty Search (Multi-Scale Path Divergence 3 tầng, k-NN)** tự động khám phá micro-kernel đại số/băm/bitset (tự tìm bộ trộn băm song ánh `x ^ ((x ^ y) << 3)` đạt 0% va chạm trên 64 khóa thử 2D, lọc bit `x & ~1`, và phép đối hợp `x ^ (1 & ~y)`), mở rộng SOAR lên **14 tác vụ** (13/14 kiểm chứng), và **Recursive Anti-Bloat Distillation** kiểm chứng giải nén ngược lossless (`roundtrip_verified: true`).
3. **Chữ ký hậu lượng tử phi trạng thái (`SLH-DSA-SHAKE-128f`, NIST FIPS 205):** Nâng cấp `ProofGrid` v2 (`19,256 B` / biên lai `< 100 KB`, khóa bí mật `const` ký không giới hạn) và thêm loại shard `evolve_discovery` kiểm chứng lại bytecode tất định.
4. **Bộ não chạy nền 24/7 (`/hf_space/`):** `Dockerfile` multi-stage nhẹ tối ưu cho 2 vCPU / 16 GB RAM (non-root UID 1000), `daemon.mjs` chạy fuzz + E-Graph + novelty search kèm khoảng nghỉ `25s`, đẩy biên lai về `/receipts_inbox` qua `GH_TOKEN`, và trang trạng thái tối giản chỉ đọc trên cổng `7860`.

### Kích hoạt tự động 2 chiều (chỉ cần dán 3 biến bí mật)
1. Tạo 1 **Hugging Face Space** mới chọn SDK **Docker (Blank)** (ví dụ `ten-cua-ban/vinext-brain`).
2. Vào **GitHub Repo → Settings → Secrets and variables → Actions → New repository secret**:
   - `HF_TOKEN`: Hugging Face Access Token có quyền **Write**.
   - `HF_SPACE_REPO`: tên Space dạng `ten-cua-ban/vinext-brain`.
3. Vào **HF Space → Settings → Variables and secrets → New secret**:
   - `GH_TOKEN`: GitHub Fine-grained PAT có quyền **Contents: Read and write** trên repo này.
   - *(Tùy chọn)* `PROOFGRID_SEED`: chuỗi bí mật bất kỳ để cố định khóa công khai `SLH-DSA-SHAKE-128f` của Space; sau khi Space khởi động, bạn có thể dán khóa công khai hiện trên trang `:7860` vào `receipts_inbox/TRUSTED_PEERS.txt`.

## Ghi chú trung thực về giới hạn
- **ESP32:** Mã nguồn ESP-IDF v5.x đã qua kiểm tra cú pháp/kiểu nghiêm ngặt (7/7 file, 0 lỗi, 0 cảnh báo), nhưng môi trường CI/sandbox không cài sẵn bộ `idf.py` / Xtensa GCC nên chưa nạp thử lên bo mạch ESP32 hay Phicomm R1 vật lý.
- **Gemini API:** Do sandbox giới hạn tên miền ra ngoài, luồng TLS 1.2/1.3 + SSE + `x-goog-api-key` + kiểm tra CA được kiểm chứng tự động với server HTTPS cục bộ tạo bằng `openssl`.
- **Âm thanh & TTS:** Định dạng MP3/AAC/Opus dùng `ffmpeg` tùy chọn trên Linux (native C11 giải mã trực tiếp WAV/ADPCM/µ-law/A-law/AU); TTS Formant là bộ tổng hợp siêu nhẹ (~12 KB RAM), giọng mang chất tổng hợp cơ học hơn so với mô hình neural nặng.
