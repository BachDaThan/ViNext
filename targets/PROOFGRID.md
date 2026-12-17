# ProofGrid — Giao thức Phân mảnh Tính toán P2P Tự nguyện (Opt-In)

`ProofGrid` (`targets/proofgrid_proto.h`, `proofgrid_shards.c`, `proofgrid_node.c`) chia các tác vụ tính toán thành **Stateless Micro-Shards** (lát cắt không trạng thái, nút tham gia không nhìn thấy toàn bộ mô hình hay dữ liệu bí mật) và xác thực kết quả **trước khi hợp nhất** theo đúng `AGENTS.md`.

## Tuân thủ chính sách GitHub & An toàn mạng
- **Bắt buộc `--opt-in`:** Mọi lệnh tính toán (`solve-shard`, `worker`, `coordinator`, `selftest`) đều từ chối chạy nếu không truyền cờ `--opt-in` tường minh.
- **Không quét mạng / không tự dò IP:** Mặc định `coordinator` chỉ lắng nghe trên `127.0.0.1`; `worker` chỉ kết nối tới địa chỉ `--connect <ip> --port <p>` do người dùng tự nhập.
- **Không lạm dụng GitHub Actions:** GitHub Actions chỉ chạy `selftest --opt-in` cục bộ (vài mili-giây), **không** chạy daemon P2P nền hay khai thác tài nguyên CI của GitHub. Nút cộng đồng chạy trên máy riêng của chính họ và có thể trao đổi file `.shard` / `.receipt` qua kênh ngoại tuyến (HTTP, artifact, hoặc PR tự nguyện).

## 4 loại Micro-Shard & cơ chế xác thực
Mọi `pg_receipt_t` (~4,3 KB, `< 100 KB`) đều mang cam kết `SHA3-256` (`commit = SHA3(kind || job_id || shard_id || output_len || input_hash || output)`) và chữ ký hậu lượng tử **XMSS/WOTS+** đối chiếu với danh sách `trustlist` (từ chối nút lạ). Ngoài ra, từng loại tác vụ có lớp kiểm chứng toán học riêng:

| Loại shard | Nội dung | Kiểm chứng phía coordinator |
|---|---|---|
| `matmul_mod` | $A_{4\times 4} \times B_{4\times 4} \bmod (10^9+7)$ | **Freivalds** 64 vòng (sai số lọt $ \le 2^{-64}$), seed sinh bằng Fiat-Shamir từ `commit`. |
| `ai_mezo_slice` | Micro-batch MeZO: $Y_+, Y_- = X W_\pm \bmod p$ + loss 2 điểm | **Freivalds** 64 vòng cho cả $Y_+$ và $Y_-$ + tính lại 2 giá trị loss. |
| `compress_chunk` | Khối byte thô (≤ 1024 B) nén bằng `LZ77 + rANS` | Giải nén lại và kiểm tra khớp **lossless từng bit** với dữ liệu gốc. |
| `sdf_tile` | Ô ảnh 3D SDF (`tw × th ≤ 256` px, 0 đa giác) | **Spot-check Fiat-Shamir** $k = 32$ pixel ngẫu nhiên (nếu nút gian lận tỉ lệ pixel $f$, xác suất bị bắt là $1 - (1-f)^k$). |

> **Giới hạn trung thực:** Khóa XMSS hiện dùng chiều cao `XMSS_H = 3` (8 chữ ký/khóa cho bản tham khảo; triển khai rộng cần tăng chiều cao hoặc chuyển sang chữ ký phi trạng thái SLH-DSA/ML-DSA). `sdf_tile` dùng spot-check xác suất, chưa phải ZK-SNARK tổng quát.

## Chạy nhanh (Luồng ngoại tuyến / cộng đồng)
```bash
# 1. Tạo khóa XMSS cho nút cộng đồng và thêm vào trustlist
./build/proofgrid_node keygen --seed "volunteer-1" --out-key build/w1.key --append-trust build/trust.txt

# 2. Coordinator xuất 4 lát cắt mẫu (matmul, mezo, compress, sdf_tile)
./build/proofgrid_node emit-demo --out-dir build/shards

# 3. Nút cộng đồng giải 1 lát cắt độc lập trên máy riêng
./build/proofgrid_node solve-shard --opt-in --key build/w1.key \
  --in build/shards/shard_1_mezo.shard --out build/shards/shard_1_mezo.receipt

# 4. Coordinator xác thực chữ ký XMSS + SHA3 + Freivalds trước khi hợp nhất
./build/proofgrid_node verify --trust build/trust.txt \
  --shard build/shards/shard_1_mezo.shard --receipt build/shards/shard_1_mezo.receipt
```

## Chạy qua TCP cục bộ / LAN tự nguyện
```bash
# Terminal 1 (Coordinator)
./build/proofgrid_node coordinator --opt-in --bind 127.0.0.1 --port 4891 \
  --trust build/trust.txt --shard build/shards/shard_0_matmul.shard --out build/r0.receipt

# Terminal 2 (Worker tự nguyện)
./build/proofgrid_node worker --opt-in --connect 127.0.0.1 --port 4891 --key build/w1.key
```
