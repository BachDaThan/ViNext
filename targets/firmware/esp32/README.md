# Firmware ESP32 (ESP-IDF v5.x — `vinext_esp32`)

Mã nguồn firmware hoàn chỉnh cho ESP32 / ESP32-S3 sử dụng ESP-IDF v5.x, chia sẻ trực tiếp cùng lõi `json_gemini.c`, `audio_codec.c`, `tts_formant.c`, `hdc_memory.c` và `portal_html.h`.

## Sơ đồ chân mặc định (DAC I2S MAX98357A / PCM5102A)
| Tín hiệu | GPIO |
|---|---|
| I2S BCLK | GPIO 26 |
| I2S LRCK / WS | GPIO 25 |
| I2S DOUT | GPIO 22 |
| LED trạng thái | GPIO 2 |

## Tính năng
- **Tự phát Wi-Fi cấu hình:** nếu chưa có SSID hoặc kết nối STA thất bại, ESP32 tự mở điểm phát `ViNext-Setup` (mở trình duyệt tới `http://192.168.4.1`).
- **Lưu trữ NVS + SPIFFS:** lưu Wi-Fi SSID/password và Gemini API key trong NVS (không bao giờ trả ngược ra giao diện), lưu ký ức HDC FlashDB v2 trên phân vùng SPIFFS `/spiffs/memory.fdb`.
- **Gemini SSE qua HTTPS/mbedTLS:** dùng `esp_http_client` + `esp_crt_bundle_attach` và bộ phân tích JSON streaming không `malloc` (`sjson_t`).
- **TTS Formant offline qua I2S DMA:** phát thẳng tiếng Việt 6 thanh / tiếng Anh ở 16 kHz mono ra loa.

## Biên dịch & nạp mạch (yêu cầu ESP-IDF v5.x)
```bash
cd targets/firmware/esp32
idf.py set-target esp32
idf.py build flash monitor
```
