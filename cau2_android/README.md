# IoT26 Indoor — Android tính vị trí, GAS quan sát Cloud

App cho Câu 2: quét BLE ba kit, đọc cảm biến, tính tọa độ trên điện thoại, hiển thị bản đồ và tự gửi kết quả qua Internet tới GAS. GAS lưu Supabase rồi hiển thị tọa độ Android gửi. PC Monitor Câu 1 tiếp tục dùng độc lập.

## Bản 1.3 – mũi tên khoảng cách, trilateration theo baseline và chống nhảy

1. **Mũi tên gần nhất + khoảng cách:** mũi tên trên bản đồ chỉ từ vị trí điện thoại tới kit gần nhất và ghi luôn khoảng cách (`≈ x.xx m`) ngay trên mũi tên; dòng trạng thái cũng báo "Gần nhất → Kit N · cách điện thoại ≈ d m". Khi chưa đủ ba kit để định vị, app vẫn báo kit gần nhất theo khoảng cách RSSI đo trực tiếp (để tham khảo).
2. **Baseline tự động:** khoảng cách giữa ba board (1–2, 1–3, 2–3) được engine tự tính từ tọa độ anten của bản đồ đang dùng (`FingerprintEngine.baselines`) và hiển thị trên giao diện.
3. **Thuật toán phòng 4 × 4 m:** thay tìm kiếm lưới toàn cục (hay bị lật điểm giữa các vùng khi RSSI nhiễu → vị trí nhảy lung tung) bằng **trilateration đóng kín**: từ ba khoảng cách RSSI đo được và baseline tự tính, giải nghiệm đại số duy nhất, liên tục theo phép đo, rồi chặn trong bản đồ. Cửa sổ đo **không nhất quán hình học** (ba đường tròn không giao nhau) bị từ chối tối đa 3 lần liên tiếp trước khi chấp nhận lại để môi trường thay đổi thật vẫn kéo được chấm. Chuỗi `position_method` gửi GAS vẫn là `RSSI least squares + EMA` để không phải nâng cấp GAS/SQL.
4. **Bàn 3 × 1 m:** giữ WKNN k=4 (khoảng cách RSSI tuyệt đối của Kit 2 bị bơm phồng do hệ số suy hao 1,66 đo được, nên "kit gần nhất" dùng khoảng cách từ vị trí đã lọc thay vì khoảng cách RSSI thô).
5. **Firmware kit:** khi đổi máy cắm USB (power cycle) mà stack BLE không boot được do vùng NVM3 hỏng (BLE:NOBT, `sl_bt_init` → 0x0496), kit sẽ tự xóa vùng NVM3 một lần và reset trong khoảng 4–5 giây rồi quay lại quảng bá — không cần Commander xóa tay nữa. Xem [HUONG_DAN_FIRMWARE_3_NODE.md](../HUONG_DAN_FIRMWARE_3_NODE.md).
6. Build và chạy test trên máy có JDK 17 + SDK 35: `.\gradlew.bat :app:assembleDebug :app:testDebugUnitTest :app:lintDebug`. Test mới trong `PositionStabilityTest` kiểm tra baseline, trilateration chính xác, liên tục dưới nhiễu ±1 dB, từ chối cửa sổ không nhất quán, cửa sổ nhiễu dịch ít hơn cửa sổ sạch và chặn khoảng cách xa.

## Bản 1.3b – chống nhảy khi đứng GẦN/XA cảm biến (phân tích dữ liệu thật 19/12)

Phân tích dữ liệu đo thật (`rssi_calibration.csv`, `P1..P4.csv` — chạy `python analyze_near_far.py`, `python compare_filters_real_data.py` và xem hình `analysis_outputs/minh_hoa_vi_tri_va_khoang_cach.png` do `draw_position_illustration.py` vẽ) cho thấy:

- **Đứng yên mà RSSI trôi dữ dội:** trung vị 5 giây của mỗi kit trôi **6–30 dB** trong 60 giây (đa đường fading + hướng điện thoại/cơ thể). Công thức khoảng cách `10^(ΔRSSI/10n)` khuếch đại theo cấp số nhân: ở xa, 1 dB nhiễu = ~10–25% khoảng cách; dữ liệu P1 có lúc Kit 2 trôi −54→−92 dB làm khoảng cách ước lượng nhảy 0.6→20 m.
- **Gần board (<1 m) RSSI không còn đơn điệu:** Kit 1 ở 0.9 m đo được −35 dBm (mạnh hơn cả mốc 1 m −47.5); càng gần càng loạn → mô hình khoảng cách sai gần trường.
- **Khuếch đại hình học:** đứng gần một board, 1 dB nhiễu trên board xa làm tọa độ dịch ~0.3 m (hiệu hai bình phương trong trilateration).

Các sửa đổi trong bản 1.3b (kiểm chứng trên dữ liệu thật P1–P4: bước nhảy lớn nhất mỗi 5 s khi đứng yên — thô tới 1.47 m, EMA cũ tới 0.77 m ở P4, bộ lọc mới ≤ 0.086 m; mô phỏng di chuyển 30 seed vẫn bám tốt hơn `confidence`-only: 13/30 lần chưa vào 0.6 m trong 165 s, so với EMA cũ 17/30 và `confidence`-only 19/30):

1. **Chặn khoảng cách RSSI trong dải vật lý:** sàn 0.15 m, trần 1.25 × đường chéo bản đồ (phòng 7.07 m, bàn 3.95 m) — loại bỏ bùng nổ trường xa.
2. **Confidence theo độ trải cửa sổ:** mỗi cửa sổ 5 giây tính IQR RSSI của từng kit; cửa sổ càng trải rộng thì median càng kém tin → hệ số EMA `alpha = min(0.35, 0.35/(1+(IQR/4)²) + 0.08)` giảm mạnh, chấm đứng yên khi radio ồn.
3. **Boost chỉ khi cửa sổ đủ tin cậy + có dấu hiệu di chuyển thật:** chỉ khi `conf > 0.55` (cửa sổ sạch, IQR nhỏ) **và** (hai raw liên tiếp xác nhận cùng chỗ < 0.25 m, hoặc raw cùng hướng lặp lại ≥ 2 bước liên tiếp) mới nâng alpha lên 0.3–0.5; mọi trường hợp khác mỗi bước bị giới hạn 8 cm. Dữ liệu thật đứng yên có IQR cửa sổ 4–13 dB → `conf ≤ 0.5` nên **không bao giờ được boost**. (Bản nháp đầu bật boost theo `sameDir` không gate đã bị drift RSSI cùng chiều kích hoạt → P1 nhảy tới 0.94 m; đã sửa bằng gate confidence.)
4. Các test mới trong `PositionStabilityTest`: `noisyRssiWindowMovesLessThanCleanWindow`, `farRssiDistanceIsCappedToMapScale`, `noisySameDirectionDriftIsNeverBoosted`, `cleanSameDirectionMovementIsBoostedAfterTwoSteps`; test EMA cập nhật alpha 0.35 cho cửa sổ sạch.

## Bản 1.2 – thử phòng 4 × 4 m

1. Từ bản 1.1, chạy lại toàn bộ backend_db/supabase_mobile_ingest.sql rồi cập nhật Cau2.gs, MobileReceiver.gs và cau2.html. Triển khai phiên bản mới trên URL cũ. Kiểm tra /exec?action=mobile_health có RSSI least squares + EMA. Giữ nguyên khóa và token.
2. Cài đè releases/IoT26_Indoor_1.2_debug.apk. App mặc định dùng phòng 4 × 4 m. Kit 1 ở góc dưới trái (0,0), Kit 2 dưới phải (4,0), Kit 3 trên trái (0,4). Khoảng cách 1–2 và 1–3 đều 4 m, 2–3 khoảng 5,66 m, tính theo tọa độ anten. Các kit không đo sóng của nhau. Mũi tên trên bản đồ chỉ từ vị trí ước lượng đến anten gần nhất, tính theo mặt bằng. Khi bằng nhau chọn ID nhỏ hơn.
3. Bật quét. Đứng cách anten từng kit 1 m ở cùng độ cao, giữ máy ổn định 10 giây và bấm nút 1 m tương ứng. Thực hiện riêng cho từng kit. Mỗi nút lưu trung vị của cửa sổ hiện tại, tối thiểu 3 mẫu. Mặc định tạm dùng −59 dBm, hệ số suy hao 2,5. Chưa xác nhận sai số tại phòng thật. Khi đổi vị trí anten phải kiểm tra lại bố trí và hiệu chuẩn.
4. Điện thoại tìm điểm trên lưới 5 cm có tổng bình phương sai lệch log khoảng cách thấp nhất. Độ chia lưới không thể hiện độ chính xác. Lọc EMA thích ứng, hạn chế dịch chuyển đột ngột khi chỉ một khung thay đổi mạnh. Cứ 5 giây cập nhật một lần. Nếu ít mẫu, gom tối đa 10 giây và vẫn yêu cầu mỗi kit phát trong 5 giây gần nhất. Mất kit 15 giây thì thử quét lại một lần trong phiên.
5. Giữ app mở. Đứng yên ở tâm 60 giây, sau đó tới gần từng kit trong 30 giây. Chuyển USB một kit, giữ nguyên vị trí anten. Kiểm tra số thứ tự LCD tăng và BLE:OK. COM thuộc máy cắm dây, chỉ chạy PC Monitor trên máy đó nếu cần UART. Dùng Python chạy firmware_tools/watch_position.py --seconds 60 để đọc số mẫu và tọa độ qua Supabase từ máy đã cấu hình khóa. Khung cũ được đánh dấu STALE.
6. Còn chế độ bàn 3 × 1 m dùng P1–P4. Các mục 1.1 dưới đây mô tả phiên bản cũ. Script phát lại CSV nay ghi position_stability_1_2, chỉ đánh giá dữ liệu bàn.

## Nâng cấp từ bản 1.0 lên 1.1 — giảm rung vị trí

1. Trong tab SQL thứ hai trên Supabase, thay bằng toàn bộ bản mới [supabase_mobile_ingest.sql](../backend_db/supabase_mobile_ingest.sql) rồi **Run**. Script cho phép phương pháp mới `Fingerprint WKNN k=4 + EMA` và vẫn giữ dữ liệu/phương pháp k=3 cũ. Nếu đã có hai bảng Câu 2 thì không cần chạy lại script tạo bảng.
2. Trên GAS, thay toàn bộ nội dung ba file **`Cau2.gs`**, **`MobileReceiver.gs`**, **`cau2.html`** bằng bản mới. Giữ URL/key/token hiện có, chạy `checkMobileReceiverSetup`, rồi **Triển khai → Quản lý các bản triển khai → Chỉnh sửa → Phiên bản mới**. URL `?action=mobile_health` phải có `supported_position_methods` chứa `Fingerprint WKNN k=4 + EMA`.
3. Cài đè **`releases/IoT26_Indoor_debug.apk`** bản **1.1 / versionCode 3** lên app cũ; giữ cùng application ID và chữ ký debug để bảo toàn cấu hình/hàng đợi. Bấm Bắt đầu quét lại và mở GAS `?view=cau2`. Dòng phương pháp phải hiện `Fingerprint WKNN k=4 + EMA` khi nhận mẫu mới.

Bản mới tiếp tục dùng dữ liệu và bản đồ bàn **3 × 1 m**. Cửa sổ RSSI vẫn là trung vị 5 giây. Tọa độ dùng cả bốn điểm P1–P4 với trọng số nghịch đảo bình phương khoảng cách RSSI, loại bước nhảy do đổi điểm thứ ba/thứ tư và giữ ưu tiên cho điểm gần nhất trong không gian RSSI. Sau lần xác định đầu tiên, tọa độ được lọc mỗi 5 giây theo EMA (70% tọa độ cũ + 30% ước lượng mới khi đúng nhịp 5 giây). Đọc giao diện nhiều lần không làm lọc mạnh thêm; khi nhịp bị trễ nhẹ, hệ số tính theo thời gian thực đã trôi qua.

Lần tính vị trí đầu tiên ở nhịp 5 giây sau khi bấm quét, khi đủ mẫu của ba kit. UI hiển thị tọa độ của cùng lần tính đã đưa vào hàng đợi gửi GAS; việc vẽ lại màn hình không tính thêm tọa độ. RSSI/cảm biến vẫn được đọc để kiểm tra mất tín hiệu mỗi giây.

Vị trí có độ trễ khi người dùng di chuyển. Thiếu một kit/không đủ mẫu sẽ ẩn vị trí và xóa lịch sử lọc; nhận đủ tín hiệu trở lại bắt đầu từ ước lượng mới. Giảm rung không chứng minh tăng độ chính xác; cần đo lại tại các điểm thật và kiểm tra cả lúc đứng yên lẫn di chuyển. Gần ranh giới x=1,5 m, nhãn trái/phải vẫn dựa trên tọa độ đã lọc. Bản cập nhật này chưa chuyển sang phòng 4 × 4 m.

```text
I26_01 BH1750 ─┐
I26_02 Type-K ─┼─ BLE → Android: RSSI + 3 cảm biến → tính vị trí + bản đồ
I26_03 LM393 ──┘                            ↓ HTTPS POST, khoảng 5 giây/lần
                                        GAS doPost
                                            ↓
                             Supabase (device/scanner + timestamp)
                                            ↓
                               GAS /exec?view=cau2
```

App gửi cả vị trí/RSSI và bản chụp ba cảm biến, nên luồng Câu 2 có thể chạy bằng BLE + Internet mà không cần laptop nhận ba COM. Dữ liệu PC đang gửi vào `cau2_node_readings` vẫn được hỗ trợ; timestamp mới nhất được dùng trên dashboard.

## Những gì đã làm

- Nhận Manufacturer Data `0x02FF`, payload v3 16 byte, nhận dạng ID 1/2/3 và loại cảm biến, kiểm tra chiều dài/giá trị/chu kỳ. Quét quảng bá, không cần pairing hoặc GATT connection.
- Quét khi app đang mở, hiện Lux, nhiệt độ đầu dò/CJ, đất raw/mV/DO và phần trăm tương đối. Quét và bản đồ hoạt động ngay cả khi chưa cấu hình Cloud.
- Gom RSSI vào cửa sổ trượt 5 giây, dùng trung vị, ít nhất 3 quan sát/kit. Một sequence cảm biến lặp lại vẫn có thể là một quan sát sóng mới; callback trùng thời điểm/RSSI không làm tăng số mẫu.
- Tính tọa độ trên Android bằng WKNN k=4 với P1–P4 đã đo và lọc tọa độ EMA mỗi 5 giây. `model_id` vẫn là `desk_3x1_p1234_v1` vì bộ dữ liệu tham chiếu giữ nguyên; `position_method` phân biệt thuật toán mới với k=3 cũ. Đồng thời ước lượng khoảng cách RSSI từ bộ số 1 m/2 m của từng kit để tham khảo.
- HTTPS POST tới GAS, xử lý chuyển hướng ContentService an toàn, xác nhận đúng event ID trước khi bỏ mẫu khỏi hàng đợi.
- Hàng đợi riêng của app lưu bền vững bằng AtomicFile; tối đa 720 gói (~1 giờ với nhịp 5 giây). Khi đầy, bỏ mẫu cũ nhất và báo số mẫu đã bỏ. Khi nối lại mạng, gửi nhóm mẫu mới nhất trước để bản đồ sớm có vị trí hiện tại, rồi gửi bù lịch sử. Giữ nguyên thời gian đo/event ID.
- App dừng quét khi rời ứng dụng, gửi trạng thái chưa có vị trí; khi đang quét giữ màn hình sáng. Mở lại app cần bấm Bắt đầu quét. Chưa có chế độ quét nền/khóa màn hình.

Đã build APK debug và chạy kiểm tra Java/JSON, Lint, GAS và SQL trên PostgreSQL nhúng. Bản 1.1 cần được kiểm tra BLE/độ trễ thực tế trên Samsung S24; các kiểm thử máy tính không phải minh chứng độ chính xác định vị.

## 1. Chuẩn bị Supabase

Dùng đúng project đang có dữ liệu Câu 1/Câu 2; không tạo lại database.

1. Trong **SQL Editor**, chạy bản mới `backend_db/supabase_cau2_schema.sql` nếu chưa có hai bảng Câu 2.
2. Chạy toàn bộ **`backend_db/supabase_mobile_ingest.sql`**. Script thêm cột tọa độ vào `cau2_rssi_frames` và hàm `ingest_cau2_mobile_batch`.
3. Hai script có thể chạy lại; không xóa số đo hiện có. Hàm ghi được cấp riêng cho `service_role`. Khóa anon tiếp tục chỉ đọc hai bảng.

Hàm SQL lưu vị trí và cảm biến của một batch trong cùng giao dịch. Retry cùng `(scanner_id, client_event_id)` không tạo vị trí trùng. Cảm biến có khóa `(node_id, client_event_id)` riêng. Dữ liệu gửi bù giữ `recorded_at` gốc để không tạo ONLINE giả.

## 2. Cập nhật GAS — đủ năm file

Mở đúng dự án Apps Script của nhóm → biểu tượng **`<>` Trình chỉnh sửa**. Lấy nội dung từ `gas_dashboard/` trên máy và thay toàn bộ nội dung từng file:

| File GAS | Nguồn trên máy |
|---|---|
| `Code.gs` | `gas_dashboard/Code.gs` |
| `index.html` | `gas_dashboard/index.html` |
| `Cau2.gs` | `gas_dashboard/Cau2.gs` |
| `cau2.html` | `gas_dashboard/cau2.html` |
| **`MobileReceiver.gs` — tạo mới** | `gas_dashboard/MobileReceiver.gs` |

Mỗi hàm chỉ giữ một bản, không dán nối code mới sau bản cũ. `Code.gs` có `doGet`; `MobileReceiver.gs` có `doPost`. Giữ nguyên `appsscript.json`.

Trong **Cài đặt dự án → Thuộc tính tập lệnh**, chuẩn bị:

| Thuộc tính | Giá trị / công dụng |
|---|---|
| `SUPABASE_URL` | URL project hiện tại |
| `SUPABASE_KEY` | anon/public key để đọc Cloud, như đang dùng |
| **`SUPABASE_WRITE_KEY`** | Secret key `sb_secret_...` hoặc legacy `service_role` của cùng project, chỉ ở GAS |
| **`MOBILE_UPLOAD_TOKEN`** | Mã gửi riêng của app; tạo ở bước dưới |

Khóa ghi có thể lấy từ file riêng `backend_db/cloud_write_key.local.txt` đã cấu hình trên máy. Copy đúng một lần toàn bộ chuỗi vào `SUPABASE_WRITE_KEY`. Không đưa khóa này vào Android, HTML, source công khai hoặc chat. Không đổi `SUPABASE_KEY` đang đọc Cloud. `SUPABASE_TABLE` tiếp tục là tùy chọn cho Câu 1.

### Tạo mã gửi và kiểm tra

1. Trong Editor chọn **`generateMobileUploadToken` → Chạy**. Hàm tạo token nếu chưa có token hợp lệ; không in token vào log.
2. Mở Script Properties, copy giá trị **`MOBILE_UPLOAD_TOKEN`**. Đây là giá trị sẽ nhập trong app, khác với khóa Supabase.
3. Chạy **`checkMobileReceiverSetup`**. Cần `configured: true`, `ok: true`, `cloud.ok: true`. Phép kiểm tra dùng batch rỗng để kiểm tra quyền/hàm SQL, không tạo số đo giả.
4. Chạy **`checkCau2Setup`** để kiểm tra HTML và quyền đọc dữ liệu. `nodes_with_data: 3` nếu đã có số đo ba kit. Có thể chưa có RSSI trước khi dùng Android.

### Deploy

**Triển khai → Quản lý các bản triển khai → chọn Web App → Chỉnh sửa → Phiên bản mới → Triển khai**. Dùng cấu hình thực thi dưới tài khoản chủ dự án và truy cập **Bất kỳ ai/Anyone** cho app native gọi API. Copy URL Web App kết thúc `/exec` ngay tại deployment đó.

Thử URL vừa copy thêm `?action=mobile_health`: cần JSON có `ok: true`, `api_version: 1`. Nếu hiện giao diện Câu 1, đang dùng sai URL/phiên bản chưa cập nhật `Code.gs`.

Mở dashboard bằng URL đó thêm **`?view=cau2`**. `/exec` không có tham số vẫn là trang Câu 1.

## 3. Cài trên Samsung S24 / One UI 9

1. Lấy APK **`cau2_android/releases/IoT26_Indoor_debug.apk`**, chuyển sang điện thoại qua USB hoặc Drive rồi mở để cài. Đây là APK debug cài thử, tên app **IoT26 Indoor**.
2. Khi Android hỏi, cấp quyền cài cho nguồn bạn vừa mở APK. Nếu điện thoại đang chặn cài ngoài, xử lý theo thông báo của One UI; chưa cần đổi bất kỳ cấu hình BLE nào của kit.
3. Mở **IoT26 Indoor**, bật Bluetooth và dịch vụ Vị trí nếu hệ điều hành yêu cầu.
4. Bấm **Bắt đầu quét**, cấp **Thiết bị ở gần** và **Vị trí chính xác** khi được hỏi. Dù không dùng GPS để tính tọa độ bàn, app vẫn cần quyền vị trí vì dùng RSSI để suy ra vị trí vật lý.
5. Không cần ghép đôi kit trong Cài đặt Bluetooth. Ba kit phát quảng bá `I26_01`, `I26_02`, `I26_03` là đủ.
6. Sau khi nhận đủ mẫu, app phải hiện ba cảm biến và chấm điện thoại. Phần này chạy trên điện thoại dù chưa gửi GAS.

## 4. Điền cấu hình gửi trên điện thoại

Trong app bấm **Cấu hình gửi GAS**:

| Ô nhập | Điền gì |
|---|---|
| URL Web App GAS | URL vừa copy ở bước deploy, kết thúc `/exec`; app tự bỏ query `?view=...` nếu bạn dán kèm |
| Mã gửi | Giá trị **`MOBILE_UPLOAD_TOKEN`** trong Script Properties |
| Mã điện thoại | Giữ mã `phone_...` hoặc đổi thành `Samsung_S24`; chữ/số và `_ . : -` |

Bấm **Lưu & gửi dữ liệu đang chờ**, rồi **Bắt đầu quét** lại. Điện thoại dùng Wi-Fi hoặc 4G để gửi trực tiếp tới GAS; không cần cùng mạng Wi-Fi với laptop và không nhập `127.0.0.1:8080` vào ô URL này.

Sau khoảng 10–15 giây, app phải báo **Đã gửi GAS**, số đang chờ giảm; dashboard `/exec?view=cau2` hiện **Vị trí do Android tính**. Nếu chọn riêng bộ quét trên dashboard, dùng đúng mã điện thoại trong app.

Không dán `anon`, `service_role` hoặc `sb_secret` vào ô Mã gửi. Khóa Supabase ở phía server; app chỉ giữ mã gửi dành cho endpoint đã kiểm tra cấu trúc dữ liệu.

## 5. Bố trí và kiểm tra thực tế

Giữ nguyên vị trí anten và hướng đã dùng khi đo:

- Kit 1 BH1750=(0;0), Kit 2 MAX31855K=(3;0), Kit 3 LM393=(0;1), đơn vị mét.
- Điện thoại ở độ cao gần mặt phẳng anten, hướng nhất quán.
- P1=(0,5;0,25), P2=(2,5;0,25), P3=(0,5;0,75), P4=(2,5;0,75).

App dùng đúng bốn vector RSSI tham chiếu đã phân tích. Điểm trung tâm P0 không dùng tạo tham chiếu. Nội suy WKNN hiện chỉ trong vùng x=0,5–2,5; y=0,25–0,75 m; chưa thể dùng các điểm đó để khẳng định độ chính xác toàn bàn/nhà. Khoảng cách RSSI chỉ tham khảo; vị trí dùng WKNN vì bộ số hiện tại cho thấy mô hình khoảng cách có sai lệch.

Kiểm tra theo thứ tự:

1. Che BH1750, làm ấm Type-K và thay đổi độ ẩm đất: đúng ô trên Android và GAS thay đổi.
2. Giữ điện thoại ở tâm bàn, rồi các điểm đánh dấu, lưu tọa độ thật/ước lượng trong một phiên độc lập để đánh giá.
3. Tắt một kit: app ẩn vị trí khi không đủ mẫu trong 5 giây; GAS nhận trạng thái thiếu và ẩn chấm. Nếu không nhận được cập nhật, GAS tự ẩn khi mẫu quá 15 giây.
4. Tắt mạng điện thoại: app vẫn quét/tính, hàng đợi tăng; GAS dừng ở dữ liệu cũ rồi ẩn vị trí. Bật mạng: mẫu mới nhất được gửi trước, sau đó lịch sử được gửi bù với thời gian cũ.
5. Rời app hoặc dừng quét: gửi trạng thái chưa có vị trí. Giữ app đang mở trên điện thoại và quan sát GAS từ laptop để demo trực tiếp.

Phát lại các CSV P1–P4/P0 bằng đúng Java `FingerprintEngine` qua `python firmware_tools/analyze_position_stability.py`. Kết quả ở `analysis_outputs/position_stability_1_1.json`, bản đọc nhanh `position_stability_1_1.md` và tọa độ từng cửa sổ `position_stability_1_1_replay.csv`. Hai bộ RSSI trong ảnh báo lỗi cho bước nhảy cũ 0,665 m; bản mới trước EMA 0,189 m, bước đầu sau EMA 0,057 m. Đây là phát lại hai bộ số cách nhau 5 giây theo nhịp bộ lọc, không phải đo độ chính xác thực tế mới. P1–P4 cũng là dữ liệu tạo tham chiếu, P0 đã được xem trong quá trình phát triển; cần một phiên đo khác để đánh giá độc lập.

## 6. Các lỗi thường gặp

| Hiện tượng | Kiểm tra |
|---|---|
| Không thấy kit nào | BLE:OK trên LCD; cho phép Nearby devices và vị trí chính xác; bật Bluetooth/Vị trí; đang dùng firmware v3 ID 1/2/3 |
| Có cảm biến nhưng chưa có vị trí | Cần ≥3 quan sát của mỗi kit trong cửa sổ 5 giây; kiểm tra RSSI/số mẫu trên từng ô |
| GAS trả HTML thay vì JSON | Đúng URL `/exec`, đủ năm file, deployment phiên bản mới, truy cập Anyone |
| Mã gửi không đúng | Token Android phải trùng `MOBILE_UPLOAD_TOKEN`, đủ ≥24 ký tự; dùng token riêng, không dùng khóa Supabase |
| Supabase ghi HTTP 401/403 | Kiểm tra `SUPABASE_WRITE_KEY` cùng project, copy đúng một chuỗi |
| Supabase ghi HTTP 404/400 | Chạy `supabase_mobile_ingest.sql`; chạy `checkMobileReceiverSetup` đọc lỗi cấu hình |
| Đồng hồ chạy trước | Bật ngày giờ tự động trên điện thoại; không gắn thời gian mới cho mẫu cũ |
| GAS vẫn là Lux/Type-K cũ #54 | Đang mở `/exec` Câu 1; mở đúng `/exec?view=cau2` |

## 7. Build và kiểm thử

Project: Java, min SDK 26, compile/target SDK 35, AGP 8.7.3, Gradle 8.9, JDK 17. Có thể mở bằng Android Studio với cấu hình tương ứng. [Tương thích AGP](https://developer.android.com/build/releases/agp-8-7-0-release-notes).

Trên máy hiện tại, bộ build riêng nằm ở `.codex-tools/android` trong workspace. Chạy từ `cau2_android`:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build_debug.ps1
```

Script build APK, chạy Android Lint và JUnit. APK gốc: `app/build/outputs/apk/debug/app-debug.apk`. Nếu chuẩn bị máy khác, script `tools/setup_build_tools.py` tải công cụ chính thức, kiểm checksum và chấp nhận giấy phép SDK; đọc các điều khoản trước khi chạy. Không cần SDK cho firmware bị thay đổi trong công việc này.

Kiểm thử GAS từ thư mục `DoAn2026_Cau1`:

```powershell
node gas_dashboard/test_gas.cjs
node gas_dashboard/test_cau2.cjs
node gas_dashboard/test_mobile.cjs
```

Kiểm thử `test_mobile.cjs` dùng PostgreSQL nhúng nếu đã cài tại `.codex-tools/pgtest`; kiểm tra cú pháp migration thật, giao dịch rollback, chống trùng và quyền ghi. Kiểm thử Java tạo JSON thật để GAS kiểm tra hợp đồng liên thông. Các bài test dùng dữ liệu giả lập, không gửi mẫu giả lên Cloud thật.

Tài liệu: [quyền BLE Android](https://developer.android.com/develop/connectivity/bluetooth/bt-permissions), [GAS Web Apps](https://developers.google.com/apps-script/guides/web), [GAS ContentService redirects](https://developers.google.com/apps-script/guides/content#redirects).
