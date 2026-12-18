# HƯỚNG DẪN CÀI ĐẶT CLOUD SUPABASE + GOOGLE APPS SCRIPT (GAS) DASHBOARD

> **Câu 2 — ba cảm biến + vị trí:** dùng [HUONG_DAN_GAS_CAU2.md](HUONG_DAN_GAS_CAU2.md). Trang mới ở cùng URL `/exec?view=cau2`, dùng thêm `Cau2.gs`, `cau2.html` và hai bảng Cloud riêng. Hướng dẫn bên dưới dành cho luồng Câu 1.

Kiến trúc hệ thống:
```text
Cảm biến (BH1750 + MAX31855K) → EFR32MG21 → UART → pc_iot_monitor.exe (C)
  → server.py (SQLite WAL local) → [Worker đồng bộ theo cấu hình, hiện dùng 3s + Retry] → Supabase (PostgreSQL Cloud)
                                                                        ↕
                                                     Google Apps Script Web App (Internet)
```

---

## Bước 1: Tạo Cloud Database PostgreSQL miễn phí trên Supabase (5 phút)
1. Vào [supabase.com](https://supabase.com/) → bấm **Start your project** → đăng nhập bằng GitHub hoặc Google *(100% miễn phí, không cần thẻ ngân hàng)*.
2. Bấm **New Project**:
   - **Name:** `iot-doan-2026`
   - **Database Password:** tự đặt và lưu lại
   - **Region:** chọn **Southeast Asia (Singapore)** để tốc độ về Việt Nam nhanh nhất.
   - Chờ ~1–2 phút cho project khởi tạo xong.
3. Ở menu bên trái, vào **SQL Editor** → bấm **New query**:
   - Mở file `backend_db/supabase_schema.sql` trong máy bạn, copy toàn bộ dán vào rồi bấm **Run** (góc phải dưới) → hiện `Success. No rows returned` là tạo xong bảng `public.sensor_readings`, 2 index thời gian và khóa chống trùng `uq_device_client_event`.
4. Vào **Project Settings (bánh răng góc trái dưới) → Data API / API Keys** và copy 2 giá trị:
   - **Project URL:** dạng `https://xxxxxxxxxxxx.supabase.co`
   - **`anon` / `publishable` key:** chuỗi key công khai để đọc/ghi REST API.

---

## Bước 2: Bật đồng bộ từ máy trạm lên Supabase (2 phút)
1. Mở file `backend_db/backend_config.json` và điền thông tin Supabase vào:
   ```json
   {
     "host": "0.0.0.0",
     "port": 8080,
     "api_key": "CHANGE_ME_LOCAL_API_KEY",
     "db_path": "iot_doan2026.db",
     "supabase": {
       "enabled": true,
       "url": "https://xxxxxxxxxxxx.supabase.co",
       "anon_key": "DAN_ANON_KEY_CUA_BAN_VAO_DAY",
       "table": "sensor_readings",
       "sync_interval_sec": 3
     }
   }
   ```
   > ⚠️ **Lưu ý GitHub:** Nếu bạn push code lên GitHub công khai, nhớ thêm dòng `backend_db/backend_config.json` vào file `.gitignore` trước khi `git push` để tránh lộ key!
2. Chạy `backend_db/start_server.bat` *(nếu đang mở cửa sổ cũ thì tắt bật lại)*:
   - Terminal sẽ in: `[IoT Backend] Supabase Cloud Sync: ENABLED`.
3. Chạy `pc_app_c/pc_iot_monitor.exe` kết nối cổng COM của kit EFR32MG21.
4. Kiểm tra nhanh:
   - Mở trình duyệt vào `http://127.0.0.1:8080/api/v1/health` → thấy `"cloud_worker_status": "online_synced"` và `"cloud_pending_rows": 0`.
   - Mở mục **Table Editor → sensor_readings** trên web Supabase → thấy dữ liệu thật (`lux`, `temp_c`, `amb_temp_c`, `recorded_at`) đã nhảy lên Cloud!

---

## Bước 3: Deploy Web Dashboard lên Google Apps Script (GAS) (10 phút)
1. Vào [script.google.com](https://script.google.com/) (đăng nhập tài khoản Google) → bấm **New project** (Dự án mới) → đặt tên `IoT 2026 Cloud Dashboard`.
2. Ở file **`Code.gs`** mặc định: xóa hết code mẫu, copy toàn bộ nội dung file `gas_dashboard/Code.gs` dán vào và lưu (`Ctrl + S`).
3. Bấm dấu **`+`** cạnh mục **Files** → chọn **HTML** → đặt tên chính xác là **`index`** *(tạo thành `index.html`)* → xóa hết nội dung mẫu, copy toàn bộ file `gas_dashboard/index.html` dán vào và lưu (`Ctrl + S`).
4. **Cấu hình khóa Supabase bảo mật trong Script Properties** *(không lộ key ra trình duyệt)*:
   - Bấm biểu tượng **Project Settings** (bánh răng bên trái) → kéo xuống cuối cùng mục **Script Properties** → bấm **Add script property** 2 lần để thêm:
     - Property 1: `SUPABASE_URL` = `https://xxxxxxxxxxxx.supabase.co` *(không có dấu `/` ở cuối)*
     - Property 2: `SUPABASE_KEY` = `<anon key của bạn ở Bước 1>`
   - Bấm **Save script properties**.
5. **Test kết nối trước khi Deploy:**
   - Quay lại tab **Editor (`<>`)** → mở file `Code.gs` → trên thanh công cụ trên cùng, chọn hàm **`testSupabaseConnection`** → bấm **Run**.
   - Lần đầu Google hỏi quyền truy cập mạng ngoài (`UrlFetchApp`) → bấm **Review permissions → Advanced → Go to ... (unsafe) → Allow**.
   - Xem ở **Execution Log**: nếu hiện `ok: true`, `has_data: true` là GAS đã đọc thông suốt Supabase!
6. **Xuất bản thành Web App công khai qua Internet:**
   - Bấm nút **Deploy (Triển khai) → New deployment** (góc trên bên phải).
   - Bấm bánh răng chọn loại **Web app**:
     - **Description:** `v1 IoT 2026 Dashboard`
     - **Execute as (Thực thi dưới tư cách):** `Me` (Tôi)
     - **Who has access (Ai có quyền truy cập):** **`Anyone`** (Bất kỳ ai — để điện thoại / thầy giáo mở qua Internet không cần đăng nhập Google).
   - Bấm **Deploy** → Copy đường dẫn **Web app URL** (`https://script.google.com/macros/s/.../exec`).

---

## Bước 4: Checklist kiểm thử khi bảo vệ (Lab Mục F4 + Môn Lý thuyết IoT)
1. **Truy cập qua Internet:** Mở link GAS trên **điện thoại dùng 4G** (hoặc gửi cho bạn bè mở từ máy khác) → thấy KPI Lux / Đầu dò / Môi trường, trạng thái **`ONLINE`**, và 2 đồ thị cập nhật tự động mỗi 3–5 giây.
2. **Truy xuất lịch sử & thống kê:** Bấm thử `15 phút` / `1 giờ` / chọn ngày giờ → bấm `Truy vấn lịch sử`, xem bảng + thống kê `Min/Mean/Max/Med` + mục `Nhất quán DB` (`Trùng ID: 0`, `Sai dải: 0`) + thử bấm `Xuất CSV`.
3. **Test mất mạng & tự phục hồi:**
   - Tắt Wi-Fi trên laptop (máy trạm) ~20–60 giây: kit & `pc_iot_monitor.exe` vẫn ghi bình thường vào `iot_doan2026.db` (`cloud_synced = 0`), trên điện thoại 4G thấy Dashboard GAS chuyển sang **`DELAY`** rồi **`OFFLINE`** nhưng vẫn xem lại được toàn bộ dữ liệu cũ.
   - Bật lại Wi-Fi trên laptop: sau vài giây `CloudSyncWorker` tự đẩy bù toàn bộ mẫu tồn đọng lên Supabase (chống trùng tự động qua `UNIQUE(device_id, client_event_id)`), điện thoại chuyển lại **`ONLINE`** và các điểm đồ thị bị thiếu lập tức lấp đầy không mất 1 mẫu nào!

---

## Tiếp tục dự án đã có: kiểm tra và cập nhật cùng URL

1. Mở đúng dự án Apps Script mà nhóm đã tạo. File HTML phải tên **`index.html`**, chữ `i` thường; khi tạo file HTML chỉ nhập **`index`**. Trong `Code.gs`, entry point gọi `createTemplateFromFile('index')`.
2. Kiểm tra Script Properties: `SUPABASE_URL` là URL project, `SUPABASE_KEY` là key đang dùng để đọc bảng; không cần gửi key qua tin nhắn hay đưa vào HTML.
3. Chép bản `Code.gs` mới, lưu, chọn hàm **`checkDeploymentSetup` → Run**. Trong Execution log, kiểm tra `index_ok: true`, `supabase.ok: true`, `supabase.has_data: true`. `ok: true` nhưng `has_data: false` nghĩa là đọc được bảng nhưng chưa thấy dòng nào. Hàm này không xác nhận quyền truy cập public của deployment.
4. **Deploy → Manage deployments → chọn Web app đang dùng → Edit (bút chì) → Version: New version → Deploy.** Đây là cập nhật deployment hiện có để giữ URL của nhóm. Chỉ dùng **New deployment** khi muốn tạo một deployment khác. [Tài liệu Google](https://developers.google.com/apps-script/concepts/deployments).
5. Copy **Web app URL** tại Manage deployments, dạng `https://script.google.com/macros/s/.../exec`. Link `/dev` chỉ dùng thử cho người có quyền chỉnh sửa. [Tài liệu Web Apps](https://developers.google.com/apps-script/guides/web).
6. Mở link `/exec` trong cửa sổ ẩn danh và trên điện thoại dùng 4G. Thêm `?action=health`: cần `ok: true`, `has_data: true`; kiểm tra `latest_recorded_at` thực sự tăng khi kit đang đo. HTTP 200 hoặc còn dữ liệu cũ chưa đủ chứng minh cập nhật trực tiếp.
7. Với Câu 1, kiểm tra cổng UART thực tế là **COM3** ở máy hiện tại. Làm ấm đầu dò Type-K: nhiệt độ phải tăng; nếu giảm, tắt nguồn rồi đảo hai dây ở domino và thử lại. Giữ nguồn MAX31855K ở **3.3V**.

Lần rà soát local ngày 13/12/2026: có file `index.html` đúng tên và mã đọc Script Properties; chưa có URL `/exec` để kiểm tra deployment. Backend không phản hồi tại `127.0.0.1:8080` lúc kiểm tra. Các kết quả PASS trước đó là lịch sử kiểm thử do nhóm cung cấp.
