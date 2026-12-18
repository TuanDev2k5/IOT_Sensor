# Câu 2 — ba mốc BLE, Android, BH1750 + MAX31855K + LM393

> **Để đấu dây, flash và chạy từ đầu, đọc [HUONG_DAN_FIRMWARE_3_NODE.md](HUONG_DAN_FIRMWARE_3_NODE.md).** File này dùng tham khảo kiến trúc/giao thức. Cấu hình mới nhất: chỉ EXP1–20, mỗi kit một cảm biến; Kit 3 LM393 AO=EXP7/PB00, DO=EXP9/PB01. Sơ đồ pad P25/P27 trước đây được thay thế.

## Căn cứ và trạng thái

Theo `Lab/Đồ án 2026.pdf` trang 3–4, hệ thống cần ít nhất ba mốc cố định, mỗi mốc quảng bá ID + dữ liệu cảm biến; app sinh viên viết phải ước lượng vị trí, hiển thị bản đồ và suy ra phòng/khu vực. Phiếu đánh giá có mục điểm cộng câu bổ sung tối đa 2 điểm. Không suy ra điểm thực tế chỉ từ việc có ba kit.

Nhóm đã chọn **Android**, cảm biến thứ ba **độ ẩm đất LM393 AO/DO**, thử trên bàn **1 × 3 m**. Firmware có bốn cấu hình ID 0/1/2/3; ba node đã đọc được qua UART và người dùng đã kiểm tra BLE. ID 0 giữ chế độ Câu 1. [App Android](cau2_android/README.md) nay đã build APK: quét ba kit, tính WKNN bằng P1–P4 đã đo, hiển thị ba cảm biến/vị trí và gửi GAS. GAS nhận, lưu Supabase và hiển thị tọa độ Android gửi. Kiểm thử build/Java/GAS/SQL đã chạy; còn cần cài app trên điện thoại thật, cập nhật deployment GAS và đánh giá định vị thực tế.

## Bố trí bàn

Đặt trục x theo chiều dài 3 m, y theo chiều rộng 1 m. Chọn góc trái phía trước làm gốc; nhìn từ trên xuống:

```text
y=1 m   #3 LM393 (0,1) +------------------------------+
                      |      vùng trái | vùng phải   |
                      |                | x=1.5 m     |
y=0 m   #1 BH1750 (0,0)+------------------------------+ #2 MAX31855K (3,0)
                      x=0                            x=3 m
```

Đặt điện thoại ở độ cao gần mặt phẳng ba anten, giữ hướng tương đối nhất quán. Không xếp ba kit trên một đường thẳng. Bàn hẹp làm việc suy ra tọa độ theo chiều 1 m kém ổn định; chấm theo khả năng demo thực tế, không hứa độ chính xác centimet. Nếu cần trình bày nhiều phòng như đề minh họa, mở rộng sang không gian lớn hơn và đổi bản đồ.

| Mốc | Cảm biến chính | Giao tiếp | Tọa độ mẫu |
|---|---|---|---|
| 1 | BH1750 | I2C0 PB00/PB01, EXP7/EXP9 | (0,0) m |
| 2 | MAX31855K + Type-K | USART2 SPI PC01/PD02/PD03, EXP6/11/13 | (3,0) m |
| 3 | Độ ẩm đất: đầu dò + board so sánh LM393 | AO → IADC0; DO → GPIO | (0,1) m |

LM393 là IC so sánh trên module, giá trị AO phải được hiệu chuẩn theo đầu dò/đất. Ban đầu hiển thị ADC raw, điện áp và mức DO. Chỉ hiển thị phần trăm tương đối sau khi đo `raw_dry`, `raw_wet`; dùng `100*(raw_dry-raw)/(raw_dry-raw_wet)`, chặn 0..100, từ chối khi hai mốc bằng nhau. Đây không phải độ ẩm thể tích chuẩn phòng thí nghiệm.

## Đấu dây Kit 3 đã chốt — EXP1–20

| Module đất | Kit 3 BRD4180B + BRD4001A | Cấu hình cần có |
|---|---|---|
| VCC | 3.3V EXP20 | Cấp 3.3V |
| GND | EXP1 | Mass chung |
| AO / A0 | PB00, EXP7 trên Kit 3 | IADC input PB0; cấp analog bus B-even cho ADC0 |
| DO / D0 | PB01, EXP9 trên Kit 3 | GPIO input, đọc mức raw 0/1 |

Nhóm đã chốt **mỗi kit một cảm biến** và **chỉ dùng EXP1–20**. Kit 1 có MCU riêng dùng PB00/PB01 cho BH1750; Kit 3 có MCU riêng dùng hai chân tương ứng cho LM393. Node3 tắt I2C0/route I2C trên chính Kit 3, không gắn BH1750 vào Kit 3. Không nhấn nút PB00/PB01 khi đo. PTI giữ UART cho tất cả các node, không dùng pad breakout. Chưa xác nhận mức DO ứng với ướt/khô; quan sát thực tế và chỉnh biến trở, không hardcode active-low trước khi đo. Nếu muốn gắn cả ba cảm biến trên cùng kit thì cần thiết kế lại việc chia sẻ chân hoặc thêm phần cứng.

Ánh xạ PB00=EXP7 và PB01=EXP9 được đối chiếu [UG427, bảng EXP trang 12](https://www.silabs.com/documents/public/user-guides/ug427-brd4180b-user-guide.pdf). Driver LM393 đã có trong nhánh mode 4 của `sensor2_driver.c`: VDDX/gain 1, ADC 12 bit, trung bình 16 mẫu, timeout và hiệu chuẩn hai mốc tùy chọn. Kiểm tra độ phân giải, analog bus và điện áp tham chiếu theo [AN1189](https://www.silabs.com/documents/public/application-notes/an1189-efr32-iadc.pdf).

## Nhận dạng và gói BLE

**Bước đầu:** app Android đã đọc gói Câu 1 `version=0x02`, 11 byte sau Company ID. Đăng ký từng MAC vào cấu hình để biết kit ở đâu. Một kit có thể kiểm tra parser/UI; cần ba kit nhận dạng được để định vị. Thay đổi địa chỉ BLE của kit sẽ cần đăng ký lại MAC.

**Gói v3 đã triển khai trong firmware Câu 2:** số nhiều byte Big-Endian; Company ID vẫn `0x02FF` (trên sóng `FF 02`). Android trả manufacturer payload đã bỏ Company ID.

| Byte sau Company ID | Nội dung |
|---|---|
| 0 | `0x03` — version |
| 1 | `anchor_id` 1/2/3 |
| 2 | `sensor_type`: 1=BH1750; 2=MAX31855K; 3=soil AO/DO |
| 3 | flags: bit0=sensor valid; bit1=mức DO raw của soil; các bit còn lại để dành |
| 4..5 | seq uint16 |
| 6..9 | value int32: lux / nhiệt độ ×100 / ADC raw |
| 10..11 | auxiliary: với MAX31855K là int16 CJ ×100; soil là uint16 mV; BH1750 để 0 |
| 12..13 | sample period uint16 ms |
| 14..15 | advertising period uint16 ms |

Tên đề xuất `I26_01`, `I26_02`, `I26_03` (6 ký tự). Tổng ADV legacy: Flags 3 byte + Manufacturer AD 20 byte + Name AD 8 byte = **31 byte**. Không giữ tên 10 ký tự của Câu 1 trong cùng ADV v3; nếu cần tên dài phải chuyển sang scan response.

Nhiệt độ chính dùng int32 để bao phủ dải MAX31855K. Gói v2 hiện clamp nhiệt độ `°C ×100` vào int16, nên trên BLE không biểu diễn được nhiệt độ >327.67°C dù UART dùng int32. Không thay đổi âm thầm giao thức v2. App chỉ nhận gói v3 khi đủ 16 byte, ID hợp lệ và type hỗ trợ.

## Thứ tự triển khai tiếp theo và tiêu chí hoàn tất

1. **Chốt Câu 1:** chạy `checkDeploymentSetup` trong GAS, cập nhật deployment New version, lấy URL `/exec`, thử 4G và thay đổi Lux/nhiệt độ. Kiểm tra cực đầu dò bằng làm ấm. Lưu ảnh/video và timestamp; chưa đánh dấu PASS khi chưa thử lại.
2. **Ứng dụng định vị:** cài APK và cấu hình GAS theo [hướng dẫn Android](cau2_android/README.md). Cấp quyền BLE/vị trí chính xác, giữ app mở và kiểm tra ba cảm biến, bản đồ, upload và mất/tìm lại một mốc. P1–P4 là tham chiếu; cần phiên đo mới để đánh giá sai số thực.
3. **Firmware Câu 2:** bốn cấu hình trong cùng bộ nguồn đã build; dùng image riêng ở `firmware_images/node1`, `node2`, `node3`. Flash đúng kit theo hướng dẫn chi tiết, kiểm tra LCD/BLE/cảm biến thật. Image `node0` dành cho demo Câu 1.
4. **Đồng bộ firmware:** nếu sửa `firmware_efr32/` của Câu 1, bắt buộc đồng bộ cùng file sang `C:\Users\admin\SimplicityStudio\v5_workspace\do_an_ck\`, chạm `LastWriteTime` và build lại. Với project Câu 2 riêng, xác định rõ thư mục nguồn đối ứng trước khi sửa; không chép firmware Câu 2 đè Câu 1 rồi flash nhầm kit.
5. **Hiệu chuẩn RSSI:** từng kit tại 1 m; đo thêm vài khoảng cách, chỉnh `n`; cố định công suất phát, chu kỳ ADV khoảng 100–200 ms để khởi đầu. Đo lại nếu đổi công suất/antena/cách đặt. Ghi từng phép đo theo kit/thời gian/vị trí, không chỉ chụp vị trí đẹp nhất.
6. **Đánh giá:** ít nhất năm vị trí đánh dấu trên bàn; mỗi vị trí giữ 20–30 s, ghi tọa độ thật/ước lượng và tỷ lệ nhận đúng vùng. Thử che anten/vật cản, mất một kit → app ẩn vị trí; bật lại → chờ đủ mẫu mới. Ghi median và p90 sai số tọa độ từ dữ liệu thực.

Cloud Câu 1 dùng `sensor_readings`; ba cảm biến Câu 2 dùng `cau2_node_readings`. Android gửi vị trí/RSSI vào `cau2_rssi_frames` qua GAS `doPost` và RPC `ingest_cau2_mobile_batch`; cần chạy migration `backend_db/supabase_mobile_ingest.sql`. ADC đất được lưu riêng theo loại cảm biến, không đưa vào cột nhiệt độ Câu 1. PC ba COM vẫn được hỗ trợ song song.
