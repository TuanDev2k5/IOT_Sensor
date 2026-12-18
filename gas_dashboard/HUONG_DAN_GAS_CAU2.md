# Câu 2: GAS đọc ba cảm biến và RSSI từ Supabase

> **App Android + nhận tọa độ qua GAS:** làm theo [cau2_android/README.md](../cau2_android/README.md). Bản mới dùng thêm `MobileReceiver.gs`, `SUPABASE_WRITE_KEY`, `MOBILE_UPLOAD_TOKEN` và migration `supabase_mobile_ingest.sql`. Android tính vị trí; GAS hiển thị tọa độ Android gửi. Phần WKNN trên GAS bên dưới vẫn hỗ trợ dữ liệu RSSI cũ.

## Phần đã chuẩn bị và luồng dữ liệu

Trang mới ở **URL GAS hiện có + `?view=cau2`**, ví dụ `https://script.google.com/macros/s/.../exec?view=cau2`. Trang Câu 1 vẫn ở `/exec`.

```text
Ba kit phát BLE → bộ quét ở vị trí cần định vị → bên ghi Cloud
                                                   ↓
                         Supabase: cau2_node_readings + cau2_rssi_frames
                                                   ↓
                                GAS → ba cảm biến + bản đồ 3 × 1 m
```

GAS thực hiện phần **đọc Cloud và tính/hiển thị vị trí**. PC Monitor C/backend nay đã hỗ trợ ba COM và chuyển `$NODE` vào `cau2_node_readings`; chạy theo [HUONG_DAN_PC_3_NODE.md](../HUONG_DAN_PC_3_NODE.md). Bảng RSSI vẫn cần bộ quét BLE riêng gửi dữ liệu; UART không có RSSI. CSV đã đo dùng tạo dữ liệu tham chiếu, không phải nguồn dữ liệu trực tiếp.

## 1. Tạo thêm hai bảng trên Supabase

1. Mở đúng project Supabase đang dùng cho Câu 1 → **SQL Editor → New query**.
2. Copy toàn bộ `backend_db/supabase_cau2_schema.sql` → **Run**.
3. Kiểm tra **Table Editor** có `cau2_node_readings` và `cau2_rssi_frames`. Bảng `sensor_readings` Câu 1 được giữ nguyên.

Hai bảng mới cho phép `anon` đọc và không cho `anon` ghi. Bên ghi cần một dịch vụ tin cậy có quyền ghi; không đặt `service_role` trong HTML, ứng dụng điện thoại hoặc firmware. Chưa cần đổi key GAS nếu key hiện tại đọc được hai bảng mới. Chính sách RLS và quyền SQL cùng quyết định quyền truy cập. [Tài liệu Supabase](https://supabase.com/docs/guides/database/postgres/row-level-security).

## 2. Cập nhật đúng dự án Apps Script của nhóm

Nhờ người đã tạo Web App mở **dự án Apps Script gốc**. Có URL `/exec` chỉ đủ mở web, chưa cấp quyền sửa dự án. Trước khi thay nội dung, lưu bản sao code đang deploy nếu bạn của bạn có sửa khác với thư mục trên máy.

| File trong GAS | Nội dung lấy từ máy |
|---|---|
| `Code.gs` | `gas_dashboard/Code.gs` bản mới |
| `index.html` | `gas_dashboard/index.html` bản mới |
| `Cau2.gs` **(mới)** | `gas_dashboard/Cau2.gs` |
| `cau2.html` **(mới)** | `gas_dashboard/cau2.html` |

Khi tạo file Script mới, nhập `Cau2`; khi tạo HTML mới, nhập `cau2` (chữ thường). Không dán `Cau2.gs` vào `Code.gs` lần nữa nếu đã tạo file riêng. GAS nạp chung các file `.gs` trong dự án.

Giữ **Script Properties**:

| Tên | Giá trị |
|---|---|
| `SUPABASE_URL` | URL project Supabase hiện tại |
| `SUPABASE_KEY` | Key đang dùng để đọc Cloud, lưu ở server GAS |
| `SUPABASE_TABLE` | `sensor_readings` nếu đã cấu hình; chỉ áp dụng trang Câu 1 |

Không đổi `SUPABASE_TABLE` sang bảng Câu 2: trang mới tự đọc hai bảng riêng.

## 3. Kiểm tra rồi deploy phiên bản mới

1. Lưu tất cả file → chọn hàm **`checkCau2Setup` → Run** trong GAS Editor.
2. Xem Execution log:
   - `html_ok: true`: đọc được đúng `cau2.html`.
   - `cloud_ok: true`: đọc được hai bảng Supabase.
   - `nodes_with_data: 0`, `has_rssi_frame: false`: hợp lệ khi bảng mới còn trống; **chưa có luồng dữ liệu trực tiếp**.
   - `ok: true` xác nhận kiểm tra cấu hình, không xác nhận cảm biến/định vị trực tiếp.
3. **Deploy → Manage deployments → chọn Web App đang dùng → Edit → Version: New version → Deploy** để giữ URL hiện tại. Quyền truy cập public dùng cấu hình nhóm đã chọn. [Tài liệu deployments](https://developers.google.com/apps-script/concepts/deployments).
4. Mở `/exec?view=cau2`. Có thể bấm liên kết **Mở Câu 2** từ trang Câu 1. Link `/dev` chỉ dành cho người có quyền chỉnh sửa dự án. [Tài liệu Web Apps](https://developers.google.com/apps-script/guides/web).
5. Thử bằng cửa sổ ẩn danh và điện thoại dùng 4G. Bảng trống phải hiện `CHƯA CÓ DỮ LIỆU` và ẩn chấm định vị.

JSON đọc Cloud: `/exec?action=cau2`; theo dõi một bộ quét: `/exec?action=cau2&scanner_id=phone_01`. Key Supabase không nằm trong phản hồi.

## 4. Hợp đồng dữ liệu để nối bộ thu sau đó

### `cau2_node_readings`: một số đo của một cảm biến

Ví dụ **cấu trúc** JSON (các giá trị minh họa, không phải số đo vừa thu):

```json
{
  "node_id": 3,
  "device_name": "I26_03",
  "sensor_type": "soil",
  "client_event_id": "<capture-session-uuid>:3:42",
  "recorded_at": "<UTC ISO timestamp of actual observation>",
  "seq": 42,
  "sensor_ok": true,
  "value": 2400,
  "aux": 1934,
  "soil_do": 1,
  "sample_period_ms": 1000,
  "adv_period_ms": 200
}
```

| Kit | `sensor_type` | `value` lưu Cloud | `aux` lưu Cloud |
|---|---|---|---|
| 1 `I26_01` | `lux` | Lux | `null` hoặc 0 |
| 2 `I26_02` | `temperature` | Nhiệt độ °C, **chia giá trị BLE cho 100** | CJ °C, giải mã int16 có dấu rồi chia 100 |
| 3 `I26_03` | `soil` | ADC raw 0–4095 | Điện áp mV; `soil_do` là 0/1 |

`sensor_ok` là boolean. Khi cảm biến báo lỗi, vẫn ghi một dòng mới với `sensor_ok=false`, `value=null`, để web không giữ giá trị cũ thành số đo hợp lệ. `recorded_at` là thời gian đo/nhận thật, không thay bằng giờ upload khi gửi bù. Nếu replay dữ liệu cũ, trạng thái phải là OFFLINE.

Khóa `(node_id, client_event_id)` chống trùng. Không chỉ dùng `seq` làm event ID vì sequence có thể quay vòng/reset khi khởi động lại. Một phiên thu phải có mã riêng. Không ghi lại cùng một sequence ở mọi gói quảng bá nếu nó vẫn là cùng số đo.

LM393 được quy đổi ở GAS theo `100*(3102-raw)/(3102-2250)`, chặn 0–100%. Đây là độ ẩm tương đối. DO chỉ hiển thị mức điện thô, chưa coi 0/1 tương ứng ướt/khô.

### `cau2_rssi_frames`: ba RSSI cùng một bộ quét, cùng cửa sổ đo

```json
{
  "scanner_id": "phone_01",
  "client_event_id": "<capture-session-uuid>:window:12",
  "recorded_at": "<UTC ISO timestamp at actual window end>",
  "window_ms": 5000,
  "rssi_1_dbm": -56,
  "rssi_2_dbm": -64,
  "rssi_3_dbm": -62,
  "samples_1": 16,
  "samples_2": 17,
  "samples_3": 15
}
```

Đây là ví dụ cấu trúc, không tự upload vào Cloud. Mỗi RSSI là **trung vị** các gói nhận trong cửa sổ 5 giây đó, `samples_*` là số gói thực đã dùng. Loại bản ghi trùng nếu file xuất lặp lại cùng một quan sát; không loại hai gói khác thời điểm chỉ vì RSSI giống nhau. Chỉ đưa gói đã nhận dạng đúng kit vào cửa sổ.

Nếu không thấy Kit 3 trong cửa sổ: `rssi_3_dbm=null`, `samples_3=0`. Vẫn gửi khung thiếu để web ẩn vị trí ngay; không sao chép RSSI Kit 3 từ cửa sổ trước. Không ghép số đo từ nhiều điện thoại thành một khung. Khuyến nghị gửi một khung mỗi 5 giây; đồng bộ đồng hồ bộ quét.

GAS chỉ định vị khi khung ≤15 giây, cửa sổ 1–10 giây, đủ ≥3 mẫu cho mỗi kit và RSSI hợp lệ. Không đủ điều kiện thì ẩn chấm. Dữ liệu cảm biến và khung RSSI độc lập: có ba cảm biến trên Cloud không đồng nghĩa đã có RSSI định vị.

## 5. Phương pháp và giới hạn demo

Kit 1=(0;0), Kit 2=(3;0), Kit 3=(0;1). Bốn mẫu tham chiếu, thứ tự RSSI là Kit 1/2/3:

| Điểm | Tọa độ m | RSSI trung vị dBm |
|---|---|---|
| P1 | (0,5;0,25) | [-52; -65; -45] |
| P2 | (2,5;0,25) | [-60,5; -43; -67] |
| P3 | (0,5;0,75) | [-35; -61; -51] |
| P4 | (2,5;0,75) | [-66; -43; -73] |

WKNN chọn ba mẫu có khoảng cách Euclid RSSI nhỏ nhất, dùng trọng số nghịch đảo khoảng cách. Nếu trùng hoàn toàn một vector tham chiếu, trả tọa độ điểm đó. Trung tâm P0 không tham gia tạo tham chiếu.

Đây là prototype từ dữ liệu hiện có. Nội suy chỉ trong hình chữ nhật x=0,5–2,5; y=0,25–0,75 m. Chưa có kiểm chứng sai số cho toàn bàn hoặc các phiên đo mới. Trái/phải là hai nửa của bàn demo, chưa phải định vị nhiều phòng. Đổi vị trí/hướng kit hoặc bộ quét có thể cần đo lại tham chiếu.

## 6. Kiểm tra hoàn tất sau khi có bên ghi Cloud

1. Che BH1750, làm ấm Type-K, đổi độ ẩm đất → đúng ô trên web đổi, kèm timestamp mới.
2. Dùng cùng một điện thoại/bộ quét đặt tại các điểm đã đánh dấu → vị trí và nửa trái/phải đổi theo dữ liệu thực. Ghi kết quả ở phiên đo độc lập để đánh giá sai số.
3. Tắt một kit → khung mới có RSSI null/số mẫu 0 → chấm vị trí ẩn. Tắt bộ quét → chấm ẩn sau 15 giây.
4. Tắt mạng bộ thu rồi gửi bù → bản ghi cũ không được gắn thời gian mới để tạo ONLINE giả.
5. Mở lại `/exec` kiểm tra Câu 1, và `/exec?view=cau2` trên 4G kiểm tra Câu 2.

Kiểm thử offline trong máy: `node gas_dashboard/test_gas.cjs` và `node gas_dashboard/test_cau2.cjs`. Các kiểm thử dùng dịch vụ Google/Supabase giả lập; không xác nhận deployment thật hay dữ liệu cảm biến thật.
