# Firmware Phicomm R1 (Linux ARM — `vinext-r1`)

Daemon trợ lý giọng nói & cấu hình Wi-Fi/Gemini hoàn chỉnh cho loa Phicomm R1 chạy Linux ARM (hoặc Armbian/Debian).

## Tính năng
- **Trang cấu hình nội bộ (`http://<ip-loa>:8080`):** nhập Wi-Fi SSID/mật khẩu (tự xuất `wpa_supplicant.conf` quyền `0600`), Gemini API Key (lưu `0600`, không bao giờ in lại ra HTML/JSON), chọn model, chỉnh giọng F0/tốc độ đọc, hỏi Gemini và thử TTS offline.
- **Mạng TLS 1.2/1.3 thật:** nạp động `libssl.so.3` / `libssl.so.1.1` qua `dlopen()` (hỗ trợ SNI + kiểm tra chứng chỉ CA), gọi thẳng Gemini `streamGenerateContent?alt=sse`.
- **Âm thanh ALSA + giải mã đa định dạng:** nạp động `libasound.so.2`, phát WAV (8/16/24/32f), IMA ADPCM, G.711 µ-law/A-law, Sun AU nguyên bản (và tự gọi `ffmpeg` nếu có cho MP3/AAC/Opus), cộng thêm **TTS Formant offline tiếng Việt 6 thanh + tiếng Anh**.
- **Ký ức dài hạn HDC FlashDB v2:** lưu tại `/var/lib/vinext/memory.fdb` (an toàn mất điện nhờ CRC32 nối đuôi).

## Biên dịch & cài đặt
```bash
# Biên dịch chéo cho ARMv7 (Phicomm R1 RK3229 32-bit):
sudo apt-get install -y gcc-arm-linux-gnueabihf
make -C targets/firmware/phicomm_r1 ARCH=armhf

# Hoặc biên dịch thẳng trên loa:
sudo bash targets/firmware/phicomm_r1/install.sh
```
