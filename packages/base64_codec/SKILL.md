# base64_codec
Strict RFC 4648 Base64 (0-libc).
- `b64_encode(src,n,dst,cap)->len|-1`
- `b64_decode(src,n,dst,cap)->len|-1` (rejects bad chars, padding, non-zero pad bits).
