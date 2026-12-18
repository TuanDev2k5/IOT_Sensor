#ifndef PROJECT_CONFIG_H
#define PROJECT_CONFIG_H

#include <stdint.h>
#include <stdbool.h>
#include "node_selection.h"

#if IOT_NODE_ID < 0 || IOT_NODE_ID > 3
#error "IOT_NODE_ID must be 0 (Cau 1), 1, 2 or 3"
#endif

/*===========================================================================
 * CAU HINH CAM BIEN THU 2 (KHAC CHUAN GIAO TIEP I2C VOI BH1750)
 * - SENSOR2_MODE_INTERNAL_IADC (0): Dung IADC0 doc AVDD (mV) + EMU die temp.
 * - SENSOR2_MODE_DHT22_1WIRE   (1): Dung DHT22/AM2302 qua 1-Wire (PD02).
 * - SENSOR2_MODE_MAX31855_SPI  (2): Mac dinh — Module MAX31855K (IC M31855K)
 *   giao tiep Hardware SPI USART2 3-day chi doc (EXP_6/EXP_11/EXP_13, 3.3V ONLY,
 *   chia se bus USART2 voi Memory LCD qua DBUS route dong, giu nguyen chan noi).
 * - SENSOR2_MODE_MAX6675_SPI   (3): Tuong thich du phong neu dung IC MAX6675.
 *===========================================================================*/
#define SENSOR2_MODE_INTERNAL_IADC  0
#define SENSOR2_MODE_DHT22_1WIRE    1
#define SENSOR2_MODE_MAX31855_SPI   2
#define SENSOR2_MODE_MAX6675_SPI    3
#define SENSOR2_MODE_LM393_IADC     4

#if IOT_NODE_ID == 3
#define SENSOR2_MODE                SENSOR2_MODE_LM393_IADC
#else
#ifndef SENSOR2_MODE
#define SENSOR2_MODE                SENSOR2_MODE_MAX31855_SPI
#endif
#endif

/* Chan DHT22 1-Wire du phong: EXP_11 = PD02 */
#define DHT22_PORT                  gpioPortD
#define DHT22_PIN                   2U

/* Dia chi I2C 7-bit cua GY-302 BH1750 */
#define BH1750_I2C_ADDR_LOW         0x23U   /* ADDR = GND hoac tha noi (mac dinh) */
#define BH1750_I2C_ADDR_HIGH        0x5CU   /* ADDR = VCC */

/* Cau hinh Hardware SPI USART2 cho MAX31855K / MAX6675 (3-day chi doc, chia se voi LCD) */
#define MAX_SPI_USART               USART2
#define MAX_SPI_USART_NUM           2U
#define MAX_SPI_CLOCK               cmuClock_USART2
#define MAX_SPI_BITRATE             1000000U
#define MAX_SPI_MISO_PORT           gpioPortC
#define MAX_SPI_MISO_PIN            1U      /* EXP_6  = PC01 (DO / SO) */
#define MAX_SPI_CS_PORT             gpioPortD
#define MAX_SPI_CS_PIN              2U      /* EXP_11 = PD02 (CS Active Low) */
#define MAX_SPI_CLK_PORT            gpioPortD
#define MAX_SPI_CLK_PIN             3U      /* EXP_13 = PD03 (CLK / SCK) */

/* Ten thiet bi quang ba BLE (toi da 10 ky tu de tong goi ADV <= 31 bytes) */
#if IOT_NODE_ID == 1
#define DEVICE_BLE_NAME             "I26_01"
#define NODE_SENSOR_TYPE            1U
#elif IOT_NODE_ID == 2
#define DEVICE_BLE_NAME             "I26_02"
#define NODE_SENSOR_TYPE            2U
#elif IOT_NODE_ID == 3
#define DEVICE_BLE_NAME             "I26_03"
#define NODE_SENSOR_TYPE            3U
#else
#define DEVICE_BLE_NAME             "IoT26_LUXT"
#endif
#define BLE_ADV_COMPANY_ID          0x02FFU
#define NODE_ADV_TX_POWER_X10_DBM   0 /* 0 dBm, keep fixed during RSSI calibration */

/* EXP-only, one sensor per PHYSICAL kit:
 * Kit 1: BH1750 on PB00/PB01. Kit 3: LM393 on its own PB00/PB01.
 * Kit 3 disables I2C0 before assigning these pins to AO/DO.
 * Do not attach BH1750 and LM393 to PB00/PB01 on the SAME kit.
 * PB00/PB01 connect to pushbuttons: do not press buttons on Kit 3 while measuring. */
#define SOIL_AO_PORT                gpioPortB
#define SOIL_AO_PIN                 0U /* EXP7 on KIT 3 -> IADC0 */
#define SOIL_DO_PORT                gpioPortB
#define SOIL_DO_PIN                 1U /* EXP9 on KIT 3 -> GPIO */
#define SOIL_ADC_REFERENCE_MV       3300U /* Set to measured VMCU/AVDD, not a measured output */
#define SOIL_ADC_AVERAGE_COUNT      16U
/* Initial relative calibration reported by user, 2026-12-13:
 * soil dry raw=3102; wet raw range 2100..2400. 2250 is the RANGE MIDPOINT,
 * not an averaged sample or a laboratory moisture standard. */
#define SOIL_CALIBRATED             1
#define SOIL_RAW_DRY                3102U
#define SOIL_RAW_WET                2250U

/* Gioi han cau hinh chu ky lay mau & quang ba BLE (ms) */
#define DEFAULT_SAMPLE_PERIOD_MS    1000U
#define MIN_SAMPLE_PERIOD_MS        200U
#define MAX_SAMPLE_PERIOD_MS        10000U

#define DEFAULT_ADV_PERIOD_MS       200U
#define MIN_ADV_PERIOD_MS           100U
#define MAX_ADV_PERIOD_MS           10000U

/* Tu phuc hoi khi Bluetooth khong boot duoc sau khi cap nguon lai (doi may USB):
 * neu khong nhan duoc su kien system_boot trong BLE_BOOT_WATCHDOG_MS, app tu xoa
 * vung NVM3 mac dinh cua BRD4180B mot lan roi reset. Stack se format lai NVM3.
 * Nguyen nhan da xac minh: ECODE_NVM3_ERR_ERASE_COUNT_ERROR (0xF000E016) lam
 * sl_bt_init tra 0x0496 va LCD hien BLE:NOBT (xem HUONG_DAN_FIRMWARE_3_NODE.md).
 * Vung 0x000F4000..0x000FDFFF (40 KiB = 5 trang 8 KiB) giong nhau cho ca ba node
 * vi cung linker/config BRD4180B; kiem tra lai neu doi SDK hoac bo nho. */
#define BLE_BOOT_WATCHDOG_MS        4000U
#define NVM3_RECOVERY_BASE_ADDR     0x000F4000U
#define NVM3_RECOVERY_SIZE_BYTES    0x0000A000U

/* Che do loc du lieu so */
typedef enum {
  FILTER_NONE       = 0,  /* Du lieu tho (Raw) */
  FILTER_MOVING_AVG = 1,  /* Trung binh truot cua so 5 mau */
  FILTER_MEDIAN5    = 2,  /* Loc trung vi cua so 5 mau (khu nhieu gai) */
  FILTER_EMA        = 3   /* Loc thong thap ham mu EMA (alpha = 0.3) */
} filter_mode_t;

/* Bitmask chon cam bien hoat dong */
#define SENSOR_MASK_S1              0x01U   /* BH1750 (I2C0) */
#define SENSOR_MASK_S2              0x02U   /* MAX31855K (SPI USART2) */
#if IOT_NODE_ID == 1
#define NODE_ALLOWED_SENSOR_MASK    SENSOR_MASK_S1
#elif IOT_NODE_ID == 2 || IOT_NODE_ID == 3
#define NODE_ALLOWED_SENSOR_MASK    SENSOR_MASK_S2
#else
#define NODE_ALLOWED_SENSOR_MASK    (SENSOR_MASK_S1 | SENSOR_MASK_S2)
#endif
#define DEFAULT_SENSOR_MASK         NODE_ALLOWED_SENSOR_MASK

#endif /* PROJECT_CONFIG_H */
