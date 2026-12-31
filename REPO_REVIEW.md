# ViNext — đánh giá kỹ thuật độc lập theo bằng chứng

**Phạm vi:** `BachDaThan/ViNext`, mã nguồn tại `7e7bfd9` (merge PR #27). Báo cáo này tổng hợp đọc mã nguồn có chọn lọc, cấu hình CI và các lượt kiểm chứng đã thực hiện. Không phải audit đầy đủ mọi dòng, kiểm định mật mã độc lập, benchmark từ phòng thí nghiệm, hay xác nhận mọi đích phần cứng. Không chấm điểm tối đa cho tính năng chưa chạy thật.

## Phụ lục cập nhật 2026-12-30 — v14.0 OMEGA SOVEREIGN (branch `arena/44e67537-vinext`)

Đánh giá lại trên branch làm việc v14.0 (base `main` @ `de22000`). Ba trụ cột mới
(`security/secret_shield.{h,c}`, `core/approval_gate.{h,c}`,
`targets/browser_actuator.{h,c}`) đã được **đọc mã và chạy thật** trong sandbox
Arena, khác với các tuyên bố chưa nghiệm thu nêu trên:

- **Bằng chứng có thể tái lập:** `make test` toàn cây PASS (gồm `V14-CORE 101/0`
  với 4 ca Black-Swan: key API nửa vắt, replay nonce sau commit, trang 100
  prompt-injection ẩn, tràn buffer tĩnh), `make asan` PASS (toàn cây, gồm
  `test_v14_core_asan`), `make bootstrap` PASS (Stage1==2==3 SHA-256, compiler
  119.456 B ≤150 KB, PT_LOAD 1.034.976 B ≤1,2 MB), conformal gate PASS
  (n=2442, hard=0, crc_ub=0,000409, cp_ub=0,001884).
- **Cross-language thật:** mirror JS `security/secret_shield.mjs` đối chiếu
  byte-đồng nhất với lõi C trên 22 dòng corpus đối kháng trong
  `tests/test_v14_suite.mjs` — giảm rủi ro "hai Implementation không đồng nhất"
  vốn là điểm yếu của các bản trước.
- **Tuyên bố đo được, tách bạch:** squeeze DOM 91,1% chỉ áp cho snapshot UI
  nhiều attribute (trang prose nặng 58,3% — ghi nguyên trạng); throughput
  shield ≈21,5 MB/s đo trên buffer 65.286 B; route scan v14 2.045–2.673 ns
  (không gộp tuyên bố <1 µs của bảng v13). `qemu-user` trong sandbox:
  `skipped_unavailable`, không tính pass.
- **Khoảng trống còn lại (không đổi so với review gốc):** chưa có run CI thực
  trên branch này (số CI để trống trong `OMEGA_V14_AUDIT.md` mục 4 cho đến khi
  Genesis Guardian chạy), chưa có kiểm định mật mã độc lập cho SLH-DSA re-sign,
  và approval gate vẫn là biện pháp phần mềm — không thay thế authn/authz của
  hệ thống bên ngoài.
- **Điểm số không tự động thay đổi** vì bảng điểm gốc phản ánh repo tại
  `7e7bfd9`; các bằng chứng v14 nằm trong phụ lục này để người quyết định
  đối chiếu trực tiếp.

## Tóm tắt cho người quyết định

ViNext có một **lõi compiler tự host có thể tái lập** và một tầng thử nghiệm tiến hóa rộng, từ tổng hợp chương trình, biên lai ký sau lượng tử, đến mô phỏng phần cứng. Điểm khác biệt đáng đánh giá nhất không phải số lượng tính năng: đó là khả năng kiểm tra bootstrap byte-for-byte và áp dụng oracle thực thi cho các chương trình sinh ra. Điểm yếu chính là khoảng cách giữa **tính năng có triển khai**, **tính năng qua test trong môi trường kiểm soát** và **tính năng được vận hành, nâng cấp, đo độ tin cậy trên thiết bị thật**.

**Khuyến nghị:** dùng làm nền tảng nghiên cứu và chạy Space thử nghiệm có giám sát. Không dùng làm cơ sở cho tuyên bố mật mã mới, điều khiển phần cứng an toàn trọng yếu, hoặc SLA 24/7. Có thể triển khai Docker Space ngay để nghiệm thu; chưa có bằng chứng Space của chủ repo hiện đang hoạt động.

| Hạng mục | Điểm review / 5 | Nhận định |
| --- | ---: | --- |
| Bootstrap và khả năng tái lập | 4,5 | Kiểm chứng nhị phân Stage 1–3; quickstart thật; phạm vi chủ yếu Linux x86-64. |
| Thiết kế compiler và runtime | 4 | Tự host, stdlib và DCE có test; không đồng nghĩa mọi tiện ích đi kèm đều freestanding. |
| Tiến hóa, kiểm chứng và tái phát | 4 | Oracle hữu hạn, test ký/tamper và CRC; chưa có benchmark độc lập cho lợi ích học qua nhiều epoch. |
| Bảo mật và nguồn gốc artifact | 3,5 | Trust list và pin APK có cơ chế rõ; cần diễn tập phục hồi khóa và nghiệm thu bản phát hành thật. |
| CI, kiểm thử và chứng cứ | 4 | Sanitizer, bootstrap, CRC, APK và Digital Twin; test skip và test trên thiết bị là hai lớp khác nhau. |
| Trải nghiệm đóng góp, tài liệu | 3,5 | Quickstart hữu ích; tài liệu nhiều thế hệ, có nguy cơ nhầm nhãn phiên bản và trạng thái. |
| Triển khai, vận hành dài hạn | 3 | Container CI chạy một chu kỳ và thử build standalone; chưa có soak test hoặc số đo Uptime thực tế. |
| HIL và ứng dụng trên thiết bị | 2,5 | Có giao thức, mô phỏng và các test thật ở host; triển khai vật lý và nâng cấp điện thoại chưa xác nhận. |

Điểm là đánh giá của người review, không phải điểm đo tự động hay chứng nhận. Không gộp thành một điểm phần trăm vì phạm vi của các hạng mục không ngang nhau.

## Bằng chứng có thể tra cứu

| Bằng chứng | Kết quả | Giới hạn |
| --- | --- | --- |
| [CI PR #27](https://github.com/BachDaThan/ViNext/actions/runs/50461902510) | Build/bootstrap, ASan/UBSan, Android APK bốn ABI đều thành công. Bước Docker Space build/smoke và CRC của job build thành công. | Build APK kiểm thử không phải phát hành bằng signer lâu dài; Docker CI không xác nhận endpoint Hugging Face đang online. |
| [PR #26 / CI](https://github.com/BachDaThan/ViNext/actions/runs/50460095740) | Tạo `genesis-ci-artifacts`; ghi commit, hash, kích thước bootstrap và chạy CRC. | Sandbox xác nhận metadata upload, không tải được ZIP để đọc lại nội dung. |
| Kiểm chứng bootstrap cục bộ | Stage 1–3 cùng SHA-256 `19b339cbbb4deafe39e0ac402f48d6abe328cc89a04ecb0e3c971c53d7b17def`, mỗi stage 100.264 byte. Quickstart đã thử từ source archive sạch. | Một bộ nguồn/toolchain/môi trường được quan sát; không phải thống kê xuyên mọi OS. |
| CRC cục bộ | 1.512 mẫu, 0 hard failure, `R_hat_CRC=0,000661`, cận CP 99% `0,003041`. | Bằng chứng theo corpus và giả định exchangeability; không suy rộng thành xác suất tuyệt đối ngoài phân phối. |
| Digital Twin | Native x86-64 và 25/25 ESP32 translation units đạt trong sandbox. Các emulator/toolchain/image thiếu được báo `skipped_unavailable`. | Compilation/syntax, emulation và thiết bị vật lý là ba mức bằng chứng khác nhau. |
| [PR #25](https://github.com/BachDaThan/ViNext/pull/25) | SOPH, AEON, checkpoint, HIL thụ động, đa Space đã merge với các test cục bộ và CI. | Không triển khai tác nhân Wallbreaker tấn công tự động, không chứng nhận độ mạnh mật mã, không xác nhận thiết bị/Space thật. |

## Review theo hệ thống

### Compiler, ngôn ngữ và đóng gói

`core/stage0/` là điểm bootstrap bằng C; `core/selfhost/` chứa trình biên dịch tự host, `core/std.vn` là thư viện chuẩn. `tests/verify_bootstrap.sh` kiểm tra tính đồng nhất, chương trình mẫu đa ngôn ngữ, contract trap, DCE và ELF. Đây là một cổng chất lượng mạnh: thay đổi logic emitter có thể lộ ra trực tiếp thành sai khác nhị phân. Quickstart Linux không cần tài khoản hay API. Khi quảng bá “zero libc”, cần nói rõ đó là **lõi tự host/freestanding**, không bao gồm Stage 0, daemon Node.js, JNI, trình đóng gói và công cụ host. Một mục tiêu nên làm tiếp là gom ngữ pháp và ABI ổn định theo phiên bản, gắn ví dụ đối chiếu và tiêu chí tương thích cho từng thay đổi.

`targets/vinext_pack.c` đóng gói nhiều đích. Gói APE kiểm chứng được nhiều chế độ thực thi trên POSIX; PE Windows thật trong release là một yêu cầu khác với header stub trên host. Những đích như Web/Wasm và ESP32 có contract riêng; không suy luận hỗ trợ một đích từ thành công của đích khác. Chứng cứ cần có trên từng release: commit, toolchain, danh sách ABI, hash artifact, kết quả smoke và các đích bị bỏ qua.

### Tiến hóa, HDC và nền kinh tế guild

`core/evolve_engine.c` giữ SOAR cũ và thêm curriculum động. ZPD chấm các lượt với ngân sách ngang nhau; chương trình được giữ cần vượt oracle thay vì chỉ khớp vài mẫu. `ai_train/hdc_memory.*` lưu macro có kiểm tra và đọc theo trang; dữ liệu HDC phù hợp truy hồi gần đúng nhưng **không thay thế định danh, hash hay chữ ký**. CIVITAS là ledger bảo toàn 65.536 credit trong **mỗi epoch**, kiểm tra được qua replay; không phải số dư dùng chung hoặc hệ thống tài chính phân tán. `--aeon` bổ sung trajectory descriptor, kiểm lại chuỗi kế thừa và giới hạn 32 giai đoạn để giữ chi phí kiểm chứng hữu hạn. Để đánh giá giá trị học, nên đo có/không paging, có/không MSPD, nhiều seed ghép cặp; báo cả tỷ lệ giữ, lần gọi oracle, thời gian và độ sâu đạt được, không chỉ số lần sinh chương trình.

### Bảo mật, phân phối và niềm tin

ProofGrid ký biên lai SLH-DSA-SHAKE-128f và replay các workload có hỗ trợ; key tin cậy phải đến từ kênh độc lập. Chữ ký xác nhận người ký và byte đã ký, **không tự chứng minh mức an toàn của transform, độ đúng của oracle hay quyền cấp phép cho một hành động**. DYN2 có phạm vi khác VNM1 và VNDT. Android verifier offline xác minh `.vn` với key người dùng cung cấp; với OTA chỉ xác thực envelope gồm header và payload đã nén, chưa đối chiếu base/target hoặc áp dụng delta. Không nên gọi đây là trình cài OTA hoàn chỉnh.

PR #27 buộc release dùng bốn signing secret và `ANDROID_RELEASE_CERT_SHA256`; ký kiểm thử có thể tạm. Kiểm tra chứng thư lấy từ APK đã qua `apksigner` giúp tránh vô tình đổi signer, nhưng **không phục hồi được danh tính** của một APK cũ đã ký bằng khóa dùng một lần. Cần chọn signer phân phối có quản trị, pin từ nguồn tin cậy, kiểm thử nâng cấp A → B, và có kế hoạch backup/khôi phục trước khi công bố kênh cập nhật. Không đưa khóa, mật khẩu hay seed vào repo, log hoặc chat. MIT cho phép tái sử dụng mã; không thay thế rà soát license và provenance riêng cho model, dữ liệu, dependency và binary bổ sung.

### SOPH, checkpoint và HIL

SOPH có 32 neuron fixed-point và điều tiết **giữa chu kỳ**, không phải scheduler ngắt nóng. Test daemon đã chứng minh tín hiệu nguồn thấp khóa chu kỳ và nguồn trở lại làm tiếp. HFS1 kiểm tra CRC/SHA3 để chống hỏng dữ liệu, không xác thực nguồn ghi. Khôi phục catom mô phỏng đã tái lập PID và shard; các số đã đo với 128 catom trong RAM khoảng 0,195 ms encode / 0,199 ms verify+restore trung bình, chưa tính điện/flash/fsync. `targets/hil_*` có framing, deadline, đối chiếu sequence và adapter telemetry sáu tuyến. TCP loopback và số đo từ kernel mô phỏng không xác nhận độ chính xác thiết bị và không cho phép điều khiển phần cứng. Quy trình nghiệm thu: [PHASE3_ACCEPTANCE.md](PHASE3_ACCEPTANCE.md).

### Vận hành Space và dữ liệu

`hf_space/Dockerfile` có hai chế độ: nhận đầy đủ source, hoặc clone GitHub theo `VINEXT_REF` ở build. Với deploy tái lập, ghi lại commit đã build; dùng nhánh `main` động thì rebuild ở hai thời điểm có thể khác. Daemon phục vụ HTTP read-only, trạng thái nằm dưới `STATE_DIR` (mặc định `/tmp/vinext_state`), không nên giả định sống qua rebuild/restart. Biên lai gom được qua Git và có retry có giới hạn; signed receipt cũng không bảo đảm remote hiện cấp quyền push. `WORKER_ID` mặc định 0, nên đặt ID riêng cho từng Space để phân vùng seed. Không mặc định free tier chạy 24/7; sleep, quota, tốc độ build và ổ đĩa cần đo thật. Giới hạn dọn shard ở daemon chủ yếu áp dụng cho cặp `.shard`/`.receipt` top-level; không nên suy luận các thư mục DYN2 và artifact khác cũng có cùng giới hạn. Nên đo mức tăng dung lượng trước khi chạy lâu dài và thiết lập retention theo loại với test bảo toàn dữ liệu chưa xử lý.

## Chạy trên một Hugging Face Space: checklist tối thiểu

1. Tạo một **Docker Space**, cổng `7860`. Dùng `hf_space/Dockerfile` và front matter `hf_space/README.md` ở root của Space, theo chế độ standalone được CI kiểm tra; hoặc để workflow sync đầy đủ source. Để chạy đúng revision đã review, có thể đặt `ARG VINEXT_REF` thành commit/ref đã xác nhận phù hợp với cách Dockerfile clone (Dockerfile hiện dùng `git clone --branch`, nên dùng nhánh hoặc tag có thật, không dùng SHA trần với cơ chế này).
2. Bật thử một Space không có `GH_TOKEN`: nó vẫn chạy và lưu receipt cục bộ. Đặt `WORKER_ID=0`, `WORKER_ROLE=fast`; nếu có Space thứ hai dùng `WORKER_ID=1` và vai trò phù hợp. Không bật quyền ghi GitHub trước khi cần. `PROOFGRID_SEED` và token chỉ cấu hình ở secret store; không cần để khởi động thử.
3. Có thể chạy smoke một chu kỳ bằng `MAX_CYCLES=1`, không đặt `EXIT_AFTER_MAX=1` trên Space nếu muốn UI còn chạy sau test. Mở `/health` và `/api/status`, xác nhận `cycle=1`, trạng thái `done`, `worker.id` đúng, không có hard failure, và có các summary cần thiết. HTTP 200 lúc khởi động chưa phải bằng chứng đã chạy xong chu kỳ. Để chạy nền, gỡ `MAX_CYCLES` sau khi test. Khi chạy lâu, chọn `CYCLE_REST_MS` vừa tài nguyên và lưu ý image đặt mặc định riêng.
4. Muốn GitHub tự sync/wake hai Space: đặt `HF_SPACE_REPO=owner/space-one,owner/space-two` trong Variables/Secrets của **GitHub repo** và cấp `HF_TOKEN` phù hợp ở đó. Token của daemon trong **Space Settings** là cấu hình khác. Chạy **Pure Symbolic & Genetic Self-Evolution** trên `main` hoặc chờ lịch. Kiểm tra kết quả riêng từng Space theo checklist, không chỉ nhìn tổng trạng thái workflow.
5. Nếu Space báo build fail, lấy tên stage lỗi, build revision, và log đã che bí mật. Nếu build thành công mà không có chu kỳ, xem `/api/status`, resource limits, quyền ghi `STATE_DIR` và biến cấu hình cảm biến SOPH. Nếu có chu kỳ mà không push, kiểm tra chính sách branch, repo đích, quyền token và allowlist ProofGrid trước khi thử lại. Không dùng force push để chữa tranh chấp receipt.

## Backlog có tiêu chí hoàn thành

| Mức | Việc | Điều kiện đóng |
| --- | --- | --- |
| P0 trước phân phối | Khóa signer release và nghiệm thu nâng cấp | Hai APK liên tiếp cùng signer, versionCode tăng, test A → B giữ dữ liệu trên điện thoại, xác minh sai signer bị từ chối. |
| P1 vận hành | Nghiệm thu Space 1/2 và persistence | Hai worker ID khác nhau; mỗi Space có log một chu kỳ, chuyển sleep → healthy, thống kê bộ nhớ/CPU/disk và thử khôi phục có kiểm soát. |
| P1 phần cứng | HIL và catom trên thiết bị đích | Báo từng route thiết bị, đo p50/p95/max `fsync`/restore, cả lỗi transport và file hỏng; liệt kê route không hỗ trợ. |
| P1 kiểm chứng | Bằng chứng CI dễ đối chiếu theo commit | Ghi commit, trạng thái pass/fail/skip, quy trình tải và xác minh artifact. Không biến emulator thiếu thành pass. |
| P2 bảo trì | Rút gọn thông điệp phiên bản và tài liệu deploy | Một bảng supported/experimental/historical; Space README đồng bộ hướng dẫn với daemon và Dockerfile. |
| P2 nghiên cứu | Benchmark tác động của MSPD và macro paging | Tập seed cố định; baseline + ablation, báo sai số, thời gian và kết quả bất lợi, chạy lại được. |

**Kết luận của reviewer:** phần đáng tự tin nhất để giới thiệu là compiler tự host có bootstrap tái lập, suite kiểm chứng và receipt có replay. Phần đáng đầu tư tiếp nhất không phải thêm một tên tính năng mà là bằng chứng vận hành dài hạn, nâng cấp Android thật và đối chiếu với phần cứng. Một lần triển khai có log đầy đủ có giá trị hơn nhiều tuyên bố “hoàn tất” không kèm điều kiện.
