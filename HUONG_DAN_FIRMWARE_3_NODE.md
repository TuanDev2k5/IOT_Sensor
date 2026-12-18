# Chạy Câu 2 từ đầu — ba kit, chỉ dùng EXP1–20

**Đây là file hướng dẫn chính để đấu dây, flash và chạy.** `CAU2_TRIEN_KHAI.md` dùng để tham khảo kiến trúc, định dạng BLE và kế hoạch định vị.

**Sơ đồ đã chốt:** mỗi kit một cảm biến, tất cả dây cắm vào EXP1–20. Không dùng pad P25/P27. Các sơ đồ breakout hoặc cách đấu LM393 khác đã nêu trước đây được thay thế bằng bảng trong file này.

## 1. Chuẩn bị và hiểu đúng ba kit

- Dán nhãn **Kit 1 — ánh sáng**, **Kit 2 — nhiệt độ**, **Kit 3 — đất** lên ba bộ BRD4180B + BRD4001A.
- Chuẩn bị BH1750, MAX31855K + đầu dò Type-K, module đất LM393 + đầu dò, dây và nguồn USB cho ba kit.
- Mỗi module lấy VCC/GND từ chính kit gắn module đó. Cấp 3.3V từ EXP20 và GND từ EXP1.
- Trong lúc flash, mỗi lần chỉ cắm một kit vào máy tính để tránh chọn nhầm adapter.

**Vì sao dùng EXP7/EXP9 ở cả Kit 1 và Kit 3 vẫn đúng?** Hai kit có hai MCU riêng. Kit 1 dùng PB00/PB01 của nó cho I2C; Kit 3 dùng PB00/PB01 của nó cho ADC/GPIO và tắt I2C tại Kit 3. Không nối cả BH1750 và LM393 vào hai chân đó trên cùng một kit.

Nếu muốn sau này đọc đồng thời cả ba cảm biến trên một kit mà vẫn giữ LCD/UART, phải thiết kế lại việc chia sẻ chân hoặc thêm phần cứng; bản này thực hiện đúng mô hình **mỗi kit một cảm biến**.

Các chân EXP3/5/15/16 là NC trên BRD4180B; EXP17/19 dành cho board ID, nên không dùng chúng để đo AO/DO. Đối chiếu [UG427, bảng EXP trang 12](https://www.silabs.com/documents/public/user-guides/ug427-brd4180b-user-guide.pdf).

## 2. Các file firmware đã chuẩn bị

Các đường dẫn dưới tính từ thư mục `DoAn2026_Cau1`:

| Kit | Cảm biến | File để flash | Tên LCD/BLE |
|---|---|---|---|
| 1 | BH1750 | `firmware_images/node1/node1.s37` | `I26_01` |
| 2 | MAX31855K | `firmware_images/node2/node2.s37` | `I26_02` |
| 3 | LM393 | `firmware_images/node3/node3.s37` | `I26_03` |
| Dùng lại Câu 1 | BH1750 + MAX31855K | `firmware_images/node0/node0.s37` | `IoT26_LUXT` |

Dùng **node3.s37 của lần build EXP-only mới nhất**: image node3 cũ dùng PC04/PC05 không phù hợp bảng dây này. Kiểm tra `firmware_images/manifest.json` và `firmware_images/node3/build.log` nếu cần đối chiếu.

Nếu file trên đã có từ lần build thành công mới nhất, bạn có thể flash ngay. Chỉ cần build lại khi sửa mã hoặc hiệu chuẩn (xem mục 7).

## 3. Cách flash bằng Simplicity Commander

Thực hiện lần lượt cho Kit 1, 2, 3:

1. Chưa nối các chân tín hiệu của cảm biến trong lần flash đầu. Cắm USB của đúng một kit, bảo đảm kit được cấp nguồn như khi chạy Câu 1.
2. Mở **Simplicity Studio → Tools → Simplicity Commander**.
3. Chọn adapter của kit đang cắm (đối chiếu serial nếu danh sách có nhiều adapter), mở mục **Flash**.
4. Chọn đúng file `.s37` theo bảng mục 2, bấm **Flash**, đợi báo thành công, rồi **Reset/Run**.
5. LCD phải có đúng tên node. Sau đó **rút nguồn USB trước khi đấu cảm biến** theo mục 4.

Không cần build trong IDE để dùng những image đã chuẩn bị. Project `do_an_ck` đang được trả về `IOT_NODE_ID=0` sau script build; bấm nút Run của project đó có thể nạp bản Câu 1. Để thử Câu 2, chọn rõ image node1/2/3 trong Commander.

Nếu kết nối debugger hoặc flash lỗi, ghi lại thông báo lỗi trước khi thay đổi bootloader hay erase chip. Không tự mass erase để xử lý một lỗi chưa rõ nguyên nhân.

## 4. Đấu dây và thử từng kit

Luôn rút nguồn kit trước khi đổi dây. Sau khi đấu đúng, cấp nguồn lại và quan sát LCD.

### Kit 1 — BH1750

| Chân BH1750 | Chân EXP trên Kit 1 | GPIO |
|---|---|---|
| VCC | **EXP20** | 3.3V |
| GND | **EXP1** | GND |
| SCL | **EXP7** | PB00 / I2C0 SCL |
| SDA | **EXP9** | PB01 / I2C0 SDA |
| ADDR nếu có | **EXP1** | GND, địa chỉ 0x23 |

LCD: `I26_01`, S1 có số Lux. Dòng S2 OFF là đúng vì node này chỉ đọc BH1750. Che mắt cảm biến → Lux giảm; chiếu đèn → Lux tăng. Driver có fallback địa chỉ 0x5C.

### Kit 2 — MAX31855K

| Chân MAX31855K | Chân EXP trên Kit 2 | GPIO |
|---|---|---|
| VCC | **EXP20** | **3.3V**, không cấp 5V |
| GND | **EXP1** | GND |
| SO / DO / MISO | **EXP6** | PC01 |
| CS | **EXP11** | PD02 |
| CLK / SCK | **EXP13** | PD03 |

Nối đầu dò Type-K vào domino của module. LCD: `I26_02`, có nhiệt độ đầu dò và CJ; S1 OFF là đúng. Làm ấm đầu dò → nhiệt độ tăng. Nếu giảm thì rút nguồn, đảo hai dây đầu dò ở domino rồi thử lại.

Giữ driver USART2 chia sẻ route với LCD như Câu 1. Không bật simple LED ở PD02/PD03.

### Kit 3 — LM393

Nối đầu dò đất vào cổng hai chân trên board LM393. Nối bốn chân còn lại như sau:

| Chân LM393 | Chân EXP trên Kit 3 | GPIO/chức năng |
|---|---|---|
| VCC | **EXP20** | **3.3V** |
| GND | **EXP1** | GND |
| AO / A0 | **EXP7** | **PB00 → IADC0** |
| DO / D0 | **EXP9** | **PB01 → GPIO input** |

Kit 3 chỉ gắn LM393. Không gắn thêm BH1750 trên EXP7/EXP9 của Kit 3. Firmware node3 tắt I2C0 và route I2C trước khi lấy hai chân này làm ADC/GPIO; cấu hình Kit 1/2 và dây UART/LCD không đổi.

PB00/PB01 còn nối với hai nút nhấn của kit: **không nhấn hai nút khi đo đất**. Cấu hình PTI được giữ UART như bình thường; không cần pad breakout, tắt PTI hay hàn thêm dây.

Giữ nguồn VMCU/IOVDD/AVDD của target ở 3.3V cho sơ đồ này. Điện áp AO không được vượt nguồn MCU. ADC dùng VDDX/gain 1, kênh PB0, analog bus B-even, kết quả 12 bit. `SOIL_ADC_REFERENCE_MV=3300` là giá trị tham chiếu giả định để tính mV, có thể sửa theo điện áp AVDD thực đo. Tham khảo [AN1189](https://www.silabs.com/documents/public/application-notes/an1189-efr32-iadc.pdf).

Sau khi cấp nguồn, LCD dự kiến:

```text
I26_03
Soil AO: ... /4095
~... mV  DO:0 hoặc 1
IADC:OK
Moist: ... % rel
```

Image mới đã bật hiệu chuẩn tương đối ban đầu: khô=3102, ướt=2250 (điểm giữa khoảng 2100–2400 người dùng báo). Bản cũ chưa bật hiệu chuẩn hiện `NOT CALIB`; cần flash image mới để có phần trăm. Thử đất khô rồi đất ẩm: raw cần thay đổi. Xoay biến trở để kiểm tra DO chuyển mức; firmware chưa mặc định mức 0 hay 1 là ướt.

## 5. Cấp nguồn cả ba và kiểm tra BLE

1. Sau khi từng kit hoạt động, cấp nguồn cả ba kit, mỗi module nối với kit của nó.
2. Trên điện thoại mở ứng dụng quét BLE đang có, ví dụ **Simplicity Connect → Scan**.
3. Cần thấy đủ **`I26_01`**, **`I26_02`**, **`I26_03`**. Quét và xem gói, không cần kết nối GATT; các node Câu 2 phát non-connectable advertising.
4. Company ID: **0x02FF**. Payload sau Company ID có 16 byte: version 03, anchor ID 1/2/3, sensor type 1/2/3, flags, seq, value, auxiliary, sample period, ADV period. Xem chi tiết trong `CAU2_TRIEN_KHAI.md`.
5. Đối chiếu thay đổi cảm biến giữa LCD và dữ liệu BLE. Mỗi node mặc định lấy mẫu **1000 ms**, ADV **200 ms**, công suất ADV giới hạn **0 dBm**.

Để thử bố trí bàn 3 × 1 m, đặt Kit 1 tại (0,0), Kit 2 tại (3,0), Kit 3 tại (0,1), tránh xếp thẳng hàng. Bước này kiểm tra các mốc/cảm biến; phần điện thoại quét RSSI và tính vị trí vẫn cần tích hợp.

## 6. Thử ADC và hiệu chuẩn đất

**Thử ADC độc lập nếu raw không đổi:**

1. Bảo đảm đang chạy firmware node3 EXP-only. Tắt nguồn, tháo AO module khỏi EXP7; nối riêng EXP7 xuống GND. Bật nguồn → raw gần 0.
2. Tắt nguồn, chuyển dây thử EXP7 sang 3.3V khi VMCU cũng là 3.3V. Bật nguồn → raw gần 4095.
3. Tắt nguồn, tháo dây thử rồi nối lại AO module. Không nối GND/3.3V vào AO trong khi AO vẫn nối module.

**Hiệu chuẩn phần trăm tương đối:**

1. Đo raw ổn định trong điều kiện **đầu dò cắm trong đất khô** và **đầu dò cắm trong đất ướt ở mức chọn làm mốc**, giữ cách cắm/độ sâu đầu dò nhất quán. Raw=4095 khi đầu dò ở ngoài không khí chưa phải mốc đất khô. Sau khi tưới, chờ nước phân bố và ghi nhiều lần đọc; nếu còn trôi thì chưa chốt mốc. Không ngâm board LM393 hay kit vào nước.
2. Trong `firmware_efr32/project_config.h`, điền giá trị thực vào `SOIL_RAW_DRY` và `SOIL_RAW_WET`, rồi đổi `SOIL_CALIBRATED` thành 1. Hai mốc phải nằm trong 0..4095 và cách nhau ít nhất 100 counts.
3. Chạy lại script ở mục 7; flash `node3.s37` mới vào Kit 3.

Driver hỗ trợ cả hai chiều tăng/giảm raw, chặn kết quả 0..100%. Đây là độ ẩm tương đối theo hai mốc thực nghiệm, không phải độ ẩm thể tích chuẩn. Hiệu chuẩn ban đầu của module hiện tại dùng khô=3102 và ướt=2250. Mốc ướt là điểm giữa khoảng 2100–2400, chưa phải trung bình/trung vị của tập mẫu. Cần đo lại khi đổi đất, vị trí/độ sâu cắm hoặc đầu dò.

Ví dụ với hai mốc hiện tại: raw 3102 → 0%; 2676 → 50%; 2250 → 100%; khoảng 2100–2400 → khoảng 82–100% sau khi chặn. Phần trăm mới hiện trên LCD/UART; payload BLE vẫn gửi ADC raw, mV, DO theo giao thức v3, để ứng dụng tính phần trăm với cùng hai mốc.

Mỗi lần đọc dùng trung bình 16 chuyển đổi; mỗi chuyển đổi chờ tối đa 2 ms. Timeout làm `ok=0`, tăng bộ đếm lỗi. ADC thành công không tự phát hiện được dây AO/đầu dò bị hở; cần thử thay đổi độ ẩm và đối chứng phép đo.

## 7. Build lại, đồng bộ và khôi phục Câu 1

Chỉ cần mục này khi sửa mã hoặc hiệu chuẩn. Đóng các phiên build đang chạy trong Studio. Mở PowerShell tại `D:\Docs\Fourth-year\IoT-and-Data\DoAn2026_Cau1`, chạy:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\firmware_tools\build_nodes.ps1
```

Script sao lưu nguồn/cấu hình và image cũ của Studio vào `firmware_backups/`, đồng bộ `.c/.h` kể cả `config/` theo đúng đường dẫn tương đối sang `C:\Users\admin\SimplicityStudio\v5_workspace\do_an_ck`, chạm `LastWriteTime`, rồi build ID 1, 2, 3, 0. Nguồn mặc định `node_selection.h` ở ID 0; khi dùng script bình thường hãy giữ mặc định này.

Mỗi `firmware_images/nodeN/` có `.s37`, `.axf`, `.hex`, `.bin`, `build.log` và bản `node_selection.h` đã build. `manifest.json` ghi hash từng image. Nếu build báo lỗi, dừng và xem log; không dùng image còn sót từ lần cũ.

Driver LM393 nằm ở nhánh mode 4 của `sensor2_driver.c`, API/quy đổi ở `lm393_driver.h`. Không cần thêm `.c` vào makefile tự sinh. PTI giữ cấu hình UART cho cả bốn variant.

Quay về Câu 1: flash `firmware_images/node0/node0.s37`, nối lại BH1750 và MAX31855K vào cùng kit theo README rồi chạy PC Monitor như trước.

## 8. UART, web và tiêu chí xong phần firmware

UART vẫn 115200 8N1, FlowControl=None; chọn COM thực tế của kit đang cắm, không mặc định cả ba đều COM3. Câu 2 phát `$NODE,...*CRC16`, gồm ID, type, seq, value, auxiliary, ok/err, DO và soil_pct. `soil_pct=-1` là chưa hiệu chuẩn/không hợp lệ; số hợp lệ là phần trăm ×100.

PC Monitor/backend/GAS Câu 1 hiện đọc `$DATA` và schema hai cảm biến; chưa thu khung `$NODE` để hiển thị đất hoặc vị trí. Bạn chưa cần bật backend để kiểm tra LCD/BLE của ba node. Cloud ba node và định vị là bước tích hợp tiếp theo.

- [ ] Ba LCD hiện đúng tên và giữ vai trò sau khi tắt/bật nguồn.
- [ ] Kit 1: Lux đổi khi che/chiếu sáng.
- [ ] Kit 2: nhiệt độ tăng khi làm ấm; tháo đầu dò báo OPEN TC, BLE valid=0.
- [ ] Kit 3: raw đổi khi đất khô/ẩm, DO đổi khi chỉnh ngưỡng; chưa hiệu chuẩn thì NOT CALIB.
- [ ] Điện thoại thấy đủ ba tên và ID/cảm biến đúng.
- [ ] Lưu ảnh LCD, gói BLE và các mốc hiệu chuẩn thật.

Các image đã build và test đóng gói/quy đổi bằng dữ liệu mẫu; các ô phần cứng chỉ đánh dấu sau khi bạn thử thật trên từng kit.

## 9. Kết quả kiểm tra thực tế Kit 3 ngày 13/12/2026

- Người dùng quan sát ngoài không khí raw=4095; khi cắm đất và thêm nước, raw giảm dần xuống khoảng 2200. Ảnh LCD có AO=2118/4095, khoảng 1707 mV, IADC:OK, Err:0, NOT CALIB. Đây là phản ứng phù hợp của đầu dò điện trở, chưa phải phép đo phần trăm độ ẩm đã hiệu chuẩn.
- Trong lần đọc bộ nhớ sau đó, raw khoảng 1940 và ADC vẫn hợp lệ. Ban đầu người dùng chưa có đất khô, nên giữ hiệu chuẩn tắt. Sau đó người dùng xác nhận đo **Soil AO=3102/4095 trên I26_03 trong đất khô**, đất ướt dao động 2100–2400. Đã bật `SOIL_CALIBRATED=1`, `SOIL_RAW_DRY=3102`, `SOIL_RAW_WET=2250` cho hiệu chuẩn tương đối ban đầu. Không dùng mốc ngoài không khí 4095 làm đất khô. Bản sửa cần flash image mới để chạy trên kit.
- Đã verify flash trùng image node3 EXP-only.
- `BLE:NOBT` được xác định bằng breakpoint: Bluetooth stack init trả 0; mở NVM3 trả **0xF000E016 = ECODE_NVM3_ERR_ERASE_COUNT_ERROR**, khiến Bluetooth start trả **0x0496**. Đây là lỗi metadata NVM3, tách biệt phép đo ADC. Không suy ra hỏng flash vật lý chỉ từ mã lỗi này.
- Trước khôi phục đã sao lưu toàn bộ 1 MiB main flash và 40 KiB NVM3, kiểm tra SHA-256. Bản sao tại `firmware_backups/kit3_nvm3_20261213_102320/`, kèm `backup_manifest.json`.
- Đã khôi phục có phê duyệt bằng cách xóa **riêng NVM3 0x000F4000..0x000FDFFF**, rồi verify lại ứng dụng và reset. Cấu hình/bonding cũ trong vùng này bị xóa; firmware ứng dụng và bootloader không bị thay thế.
- Sau reset đọc được `g_ble_boot_seen=1`, `g_ble_ready=1`, `g_ble_last_sc=0`, advertising handle=0; gói v3 có anchor ID=3 và ADC vẫn cập nhật. Người dùng đã xác nhận **LCD BLE:OK và điện thoại quét thấy I26_03**. Đã kiểm chứng ADC và phát hiện quảng bá Kit 3 trên phần cứng; chưa suy ra độ chính xác phần trăm độ ẩm hay kết quả định vị từ các phép thử này.
- Người dùng tiếp tục xác nhận I26_01 hoạt động; **Kit 2 hiện I26_02, BLE:OK và nhiệt độ tăng khi làm ấm đầu dò**, Manufacturer Data thay đổi. Phần trăm mới của Kit 3 và việc giải mã từng trường BLE cần được kiểm tra sau khi flash bản hiệu chuẩn.

Nếu một kit khác báo NOBT, cần đọc mã lỗi và xác định đúng kit/vùng nhớ trước khi khôi phục; không áp dụng địa chỉ/serial của Kit 3 cho kit khác theo suy đoán.

## 9b. Tự phục hồi NVM3 khi đổi máy cắm USB (bản firmware 19/12/2026)

Hiện tượng đã gặp: cắm kit sang máy khác (power cycle) → LCD hiện `BLE:NOBT`, điện thoại mất board đó; nguyên nhân `sl_bt_init` trả 0x0496 do `nvm3_open` trả `ECODE_NVM3_ERR_ERASE_COUNT_ERROR` vì vùng NVM3 hỏng metadata.

Bản firmware mới tự xử lý, không cần Commander xóa tay:

1. Khi khởi động, app chờ sự kiện `system_boot` của Bluetooth trong **4 giây** (`BLE_BOOT_WATCHDOG_MS` trong `project_config.h`).
2. Nếu hết giờ mà chưa boot: app kiểm tra stack có sống không (`sl_bt_system_get_identity_address`). Stack sống → tự khởi động advertising; stack chết → **xóa toàn bộ vùng NVM3 0x000F4000..0x000FDFFF** (40 KiB, 5 trang 8 KiB) bằng thanh ghi MSC trực tiếp rồi `NVIC_SystemReset()`. Lần boot sau stack tự format lại NVM3 và quảng bá bình thường.
3. Chỉ phục hồi **một lần mỗi lần boot** để tránh vòng lặp reset. Nếu vẫn NOBT sau tự phục hồi, quay lại mục 9 dùng Commander và ghi lại mã lỗi — không tự đoán.
4. Lỗi `sl_bt_evt_system_error` lúc đang chạy cũng được xử lý bằng reset; advertising lỗi lần đầu được thử lại ở mỗi chu kỳ lấy mẫu.

Lưu ý: vùng bị xóa là NVM3 (cấu hình/bonding Bluetooth); firmware ứng dụng và bootloader không bị đụng tới. Cả ba node dùng cùng linker/config BRD4180B nên cùng địa chỉ vùng NVM3; nếu đổi SDK hoặc cấu hình bộ nhớ phải kiểm tra lại `NVM3_RECOVERY_BASE_ADDR`/`NVM3_RECOVERY_SIZE_BYTES`.

**Cần build lại firmware và flash cả ba node** để có tính năng này: chạy `build_nodes.ps1` theo mục 7 rồi flash `node1/2/3.s37` mới. Kiểm chứng: cắm kit từ máy A sang máy B, đợi ≤10 giây, điện thoại phải quét lại được `I26_0N` mà không cần Commander.

## 10. Sau khi ba node hoạt động: đo RSSI cho định vị

Để chạy app C nhận ba COM và đưa cả ba cảm biến lên Cloud, đọc [HUONG_DAN_PC_3_NODE.md](HUONG_DAN_PC_3_NODE.md). EXE Câu 1 cũ không hiểu `$NODE` và sẽ báo BAD FRAME dù nhận đúng UART.

**RSSI là số âm có đơn vị dBm trong màn hình quét của điện thoại, không nằm trong Manufacturer Data.** Giá trị trong Manufacturer Data là cảm biến/ID/chu kỳ. Lấy RSSI từ cùng điện thoại dự định chạy định vị, giữ hướng điện thoại và kit nhất quán.

1. Giữ kit đứng yên, đặt điện thoại cách **anten của kit** 1 m, gần cùng độ cao. Trong khoảng 20–30 giây, ghi 10 giá trị RSSI của đúng tên node đó (cách nhau khoảng 2–3 giây).
2. Làm lại ở khoảng cách **2 m**; ghi tiếp 10 giá trị.
3. Lặp cho cả I26_01, I26_02, I26_03. Có thể điền file [rssi_calibration.csv](firmware_tools/rssi_calibration.csv); để trống giá trị chưa đo, không điền số giả.
4. Từ dữ liệu thật, lấy trung vị `RSSI_1m` và `RSSI_2m` từng node; ước lượng `n=(RSSI_1m-RSSI_2m)/(10*log10(2))`. Nếu tín hiệu không giảm hợp lý theo khoảng cách hoặc dao động quá lớn, đo lại trước khi đưa hệ số vào mô hình. Đây là tham số ban đầu, cần kiểm chứng ở các điểm thật trên bàn.
5. Cố định ba mốc trên bàn: #1=(0,0), #2=(3,0), #3=(0,1), đơn vị mét. Đo tọa độ theo vị trí anten; có thể chỉnh theo chỗ đặt thực tế. Tránh xếp ba mốc thẳng hàng.
6. Chọn ít nhất năm vị trí điện thoại có tọa độ thật, sau khi có ứng dụng tính vị trí thì so sánh tọa độ ước lượng và tỷ lệ đúng vùng. Trên bàn hẹp 1 m, không hứa độ chính xác centimet.

Ứng dụng quét có sẵn phục vụ thu số đo/kiểm tra. App Android tự viết nay đã được build APK: quét ba mốc v3, đọc cảm biến, tính vị trí WKNN trên điện thoại, hiển thị và gửi qua GAS vào Cloud. Cài APK, cập nhật GAS và SQL theo [cau2_android/README.md](cau2_android/README.md). Đã kiểm thử code/build; còn cần cài và kiểm tra BLE/định vị trên điện thoại thật. Dashboard GAS hiển thị tọa độ Android gửi.
