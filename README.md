# INFINITE-GENESIS — ViNext v2.0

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
| Chạy lại toàn bộ kiểm thử (9 thư mục + v2.0 + TLS + R1 + ESP32 + Wasm) | `./vinext test` |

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
   - `pure-evolution.yml` — **Pure Evolution Bot**: tự chạy Differential Fuzzing 3 chiều (EN/VI/JA/KO), E-Graph + STOKE + ProofGrid mỗi 6 tiếng.

## Ghi chú trung thực về giới hạn
- **ESP32:** Mã nguồn ESP-IDF v5.x đã qua kiểm tra cú pháp/kiểu nghiêm ngặt (7/7 file, 0 lỗi, 0 cảnh báo), nhưng môi trường CI/sandbox không cài sẵn bộ `idf.py` / Xtensa GCC nên chưa nạp thử lên bo mạch ESP32 hay Phicomm R1 vật lý.
- **Gemini API:** Do sandbox giới hạn tên miền ra ngoài, luồng TLS 1.2/1.3 + SSE + `x-goog-api-key` + kiểm tra CA được kiểm chứng tự động với server HTTPS cục bộ tạo bằng `openssl`.
- **Âm thanh & TTS:** Định dạng MP3/AAC/Opus dùng `ffmpeg` tùy chọn trên Linux (native C11 giải mã trực tiếp WAV/ADPCM/µ-law/A-law/AU); TTS Formant là bộ tổng hợp siêu nhẹ (~12 KB RAM), giọng mang chất tổng hợp cơ học hơn so với mô hình neural nặng.
