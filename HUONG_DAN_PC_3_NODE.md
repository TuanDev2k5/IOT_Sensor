# PC Monitor C: Câu 1 và ba node Câu 2

## Nguyên nhân BAD FRAME đã xác nhận

EXE Câu 1 chỉ hiểu `$DATA,...*CRC`. Ba image Câu 2 đang phát `$NODE,id=1/2/3,...*CRC` nên app cũ báo BAD FRAME, dù UART nhận đúng. Khung Kit 2 trong ảnh (`seq=351`, CRC `31D9`) đã được đưa vào kiểm thử và xác nhận hợp lệ.

Ngày 13/12/2026 đã mở trực tiếp ba VCOM bằng bộ nhận C mới, không gửi lệnh cấu hình hay flash firmware:

| COM trong lượt kiểm tra | Kit | Khung hợp lệ trong khoảng 5 giây | Lỗi CRC/frame |
|---|---|---|---|
| COM5 | I26_01 — BH1750 | 5 | 0 |
| COM9 | I26_02 — MAX31855K | 6 | 0 |
| COM4 | I26_03 — LM393 | 5 | 0 |

COM có thể đổi khi cắm lại USB. App nhận dạng kit bằng `id` trong khung UART, không gán cố định ID theo số COM.

## 1. Chuẩn bị Cloud cho luồng ba cảm biến

1. Supabase → **SQL Editor** → chạy toàn bộ bản mới của `backend_db/supabase_cau2_schema.sql`. Có thể chạy lại trên hai bảng đã tạo; script nâng trường `seq` từ uint16 lên uint32 để nhận bộ đếm UART chạy lâu. Không xóa dữ liệu cũ.
2. Backend đang dùng `anon_key` cho Câu 1. Hai bảng Câu 2 có quyền đọc public; phần ghi cần **Secret key** hoặc legacy `service_role`, đặt riêng tại backend.
3. Trong Supabase **Settings → API Keys**, copy **Secret key** (dạng `sb_secret_...`) hoặc legacy `service_role`. Đây không phải Database Password và không phải anon/publishable key. Chỉ dùng khóa này ở backend mình quản lý. [Tài liệu API keys](https://supabase.com/docs/guides/getting-started/api-keys).
4. Mở PowerShell tại `DoAn2026_Cau1`, chạy:

   ```powershell
   powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\backend_db\configure_cloud_write_key.ps1
   ```

   Dán key vào ô nhập ẩn rồi Enter. Script lưu `backend_db/cloud_write_key.local.txt`, file được bỏ qua bởi Git. Không gửi key qua chat hoặc đưa vào HTML/EXE/firmware. Backend nạp file khi khởi động. Cũng hỗ trợ biến môi trường `IOT_SUPABASE_WRITE_KEY`; biến môi trường được ưu tiên hơn file.

Giữ `anon_key`, URL và bảng `sensor_readings` cũ trong `backend_config.json` để tiếp tục đồng bộ Câu 1. Bản sửa không mở quyền ghi công khai cho hai bảng Câu 2.

## 2. Khởi động backend bản mới

1. Nếu backend cũ đang chiếm cổng 8080, đóng bằng `Ctrl+C` trong cửa sổ đang chạy server.
2. Chạy **`backend_db/start_server.bat`**. File này ưu tiên Python tại `C:\ProgramData\miniconda3\python.exe` có sẵn trên máy, tránh alias WindowsApps.
3. Mở `http://127.0.0.1:8080/api/v1/health`. Bản mới phải có `total_node_readings`, `cloud_node_pending_rows` và `cloud_node_worker_status`. Nếu không có, đang chạy backend cũ.

SQLite tự thêm bảng `cau2_node_readings` khi khởi động; dữ liệu Câu 1 vẫn ở `sensor_readings`.

## 3. Mở EXE mới và nối ba COM trong cùng cửa sổ

1. Mở **`pc_app_c/pc_iot_monitor.exe`** bản đã build lại. Tiêu đề phải có **Cau 1 + Cau 2**, **LM393**, **3 UART**.
2. Bỏ chọn **Mo phong Cau 1**. Đóng Simplicity Console/terminal khác đang chiếm các VCOM.
3. Với sơ đồ COM đã kiểm tra trên máy:
   - Chọn **UART 1 → COM5 → Ket noi**.
   - Chọn **UART 2 → COM9 → Ket noi**.
   - Chọn **UART 3 → COM4 → Ket noi**.
4. Đổi mục **Kenh** chỉ đổi kênh đang điều khiển; hai kết nối khác tiếp tục nhận dữ liệu. App không cho mở cùng một COM ở hai kênh.
5. Sau khoảng 1–3 giây, ba ô phải có Lux, nhiệt độ đầu dò/CJ và độ ẩm đất tương đối + ADC/mV/DO. Log lần đầu nhận mỗi kit có `NODE ... CRC OK`; RX hợp lệ tăng.
6. `Gui ($CFG)` và `Doc ($GETCFG)` gửi vào **kênh UART đang chọn**. App giữ ACK/retry theo đúng kênh đã gửi. S1 là BH1750; S2 là MAX31855K hoặc LM393 tùy kit.

Mỗi kit một cảm biến nên cần ba cáp VCOM để nhận đồng thời cả ba bằng UART. Chỉ nối Kit 3 thì chỉ ô LM393 cập nhật; không cần ba cảm biến gắn chung một kit.

LM393 dùng mốc tương đối khô=3102, ướt=2250. Nếu firmware có `soil_pct`, app hiển thị số đó; nếu chưa hiệu chuẩn trên firmware, app quy đổi raw theo hai mốc ban đầu. Raw 2249 vào khoảng 100% theo hai mốc này, không phải độ ẩm thể tích.

## 4. Kiểm tra từng chặng

```text
$NODE từ ba COM
  → PC Monitor: nhận dạng ID + kiểm CRC + hiển thị
  → offline_queue.jsonl: hàng đợi trên đĩa, giữ timestamp/event ID qua retry
  → POST /api/v1/cau2/readings (X-API-Key)
  → SQLite: cau2_node_readings
  → Cloud worker: Supabase cau2_node_readings
  → GAS /exec?view=cau2: ba ô cảm biến
```

**DB ONLINE trong app** nghĩa là backend đã nhận dữ liệu, chưa khẳng định Cloud đã đồng bộ xong. Bấm **Truy van DB** khi đang nhận NODE hoặc xem `/api/v1/health`:

| Trường / trạng thái | Ý nghĩa |
|---|---|
| `total_node_readings` tăng | Đã vào SQLite |
| `cloud_node_pending_rows: 0` sau khi có số đo | Không còn dòng node chờ đồng bộ |
| `cloud_node_worker_status: online_synced` | Worker đã gửi thành công lên Supabase |
| `write_key_required_http_401/403` | Thiếu/sai khóa ghi hoặc chưa có quyền ghi; cấu hình ở bước 1 rồi restart backend |
| `schema_missing` | Chưa chạy SQL Câu 2 trên đúng project |
| App báo HTTP 404 cho NODE | Backend cũ đang chạy; restart đúng `server.py` mới |
| App DB OFFLINE, Pending tăng | Kit vẫn được đọc; kiểm tra backend/cổng/API key. Hàng đợi được giữ để gửi lại |

Dữ liệu local Câu 2: `http://127.0.0.1:8080/api/v1/cau2/readings?limit=20` hoặc thêm `&node_id=3` để chỉ xem LM393.

Sau khi Cloud đồng bộ, mở URL GAS hiện tại thêm `?view=cau2`. Trang Câu 1 ở `/exec` tiếp tục đọc dữ liệu Câu 1; khung NODE không bị nhét vào cột nhiệt độ Câu 1. Nếu trang Câu 2 đã deploy đủ các file, sửa PC/backend lần này không yêu cầu dán lại code GAS.

## 5. Phần định vị

UART `$NODE` chỉ có cảm biến/ID/chu kỳ, **không có RSSI**. Nối ba COM sẽ đưa ba cảm biến lên Cloud; chưa làm chấm vị trí chạy. Định vị cần một bộ quét BLE tại vị trí cần đo gửi trung vị RSSI của ba kit trong cùng cửa sổ lên `cau2_rssi_frames`. Không lấy số COM hoặc giá trị cảm biến làm RSSI.

## 6. Build và kiểm thử

`pc_app_c/build.bat` build bằng `D:\W64\w64devkit\bin\gcc.exe` với `-Wall -Wextra -Werror`. Đóng EXE trước khi build vì Windows khóa file đang chạy.

```powershell
cd pc_app_c
.\build.bat
.\test_protocol.exe
```

Kiểm thử đường đi C → HTTP → SQLite và retry dùng server/DB tạm, không ghi dữ liệu giả lên Cloud thật:

```powershell
cd pc_app_c
D:\W64\w64devkit\bin\gcc.exe -Wall -Wextra -Werror -O2 test_pc_pipeline.c protocol.c node_json.c sync_client.c -o test_pc_pipeline.exe -lwinhttp
cd ..\backend_db
C:\ProgramData\miniconda3\python.exe -X utf8 test_cau2_backend.py
```

Kiểm thử bao gồm ba node, khung Câu 1, nhiệt độ/CJ âm, ADC và DO, cảm biến lỗi, sequence uint32, chống trùng, HTTP 404/400 giữ hàng đợi, gửi bù giữ thời gian gốc và quyền ghi Cloud. Cloud được giả lập cho kiểm thử; cần số đo thật để xác nhận Supabase/GAS sau khi cấu hình khóa ghi.
