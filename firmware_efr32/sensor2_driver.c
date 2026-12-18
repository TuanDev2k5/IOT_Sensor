#include "sensor2_driver.h"
#include "em_cmu.h"
#include "em_emu.h"
#include "em_gpio.h"
#include "em_iadc.h"
#include "em_i2c.h"
#include "em_usart.h"
#include "sl_core.h"
#include "sl_sleeptimer.h"
#include "sl_udelay.h"
#include <string.h>

#define S2_FILTER_WIN 5U

static bool     g_s2_init      = false;
static uint32_t g_s2_errors    = 0;

/* Bo loc cho kenh nhiet do cam bien 2 */
static int32_t  g_temp_win[S2_FILTER_WIN];
static uint8_t  g_temp_cnt     = 0;
static uint8_t  g_temp_idx     = 0;
static bool     g_temp_ema_ok  = false;
static int32_t  g_temp_ema_x10 = 0;

#if (SENSOR2_MODE == SENSOR2_MODE_DHT22_1WIRE)
static uint32_t g_last_dht_tick = 0;
static bool     g_dht_cached_ok = false;
static int32_t  g_dht_cached_t  = 0;
static uint16_t g_dht_cached_rh = 0;
#endif

#if (SENSOR2_MODE != SENSOR2_MODE_LM393_IADC)
static int32_t apply_temp_filter(int32_t raw_t_x100, filter_mode_t mode)
{
  g_temp_win[g_temp_idx] = raw_t_x100;
  g_temp_idx = (uint8_t)((g_temp_idx + 1U) % S2_FILTER_WIN);
  if (g_temp_cnt < S2_FILTER_WIN) {
    g_temp_cnt++;
  }

  if (mode == FILTER_NONE) {
    return raw_t_x100;
  }

  if (mode == FILTER_MOVING_AVG) {
    int64_t sum = 0;
    for (uint8_t i = 0; i < g_temp_cnt; i++) {
      sum += g_temp_win[i];
    }
    return (int32_t)(sum / g_temp_cnt);
  }

  if (mode == FILTER_MEDIAN5) {
    int32_t sorted[S2_FILTER_WIN];
    memcpy(sorted, g_temp_win, sizeof(sorted));
    for (uint8_t i = 0; i < g_temp_cnt; i++) {
      for (uint8_t j = (uint8_t)(i + 1U); j < g_temp_cnt; j++) {
        if (sorted[j] < sorted[i]) {
          int32_t tmp = sorted[i];
          sorted[i] = sorted[j];
          sorted[j] = tmp;
        }
      }
    }
    return sorted[g_temp_cnt / 2U];
  }

  /* EMA alpha = 0.30 */
  if (!g_temp_ema_ok) {
    g_temp_ema_x10 = raw_t_x100 * 10;
    g_temp_ema_ok = true;
  } else {
    g_temp_ema_x10 = (3 * (raw_t_x100 * 10) + 7 * g_temp_ema_x10) / 10;
  }
  return g_temp_ema_x10 / 10;
}
#endif

#if (SENSOR2_MODE == SENSOR2_MODE_INTERNAL_IADC)

static bool iadc_sensor_init(void)
{
  CMU_ClockEnable(cmuClock_IADC0, true);
  IADC_reset(IADC0);

  IADC_Init_t init = IADC_INIT_DEFAULT;
  init.warmup = iadcWarmupNormal;
  init.srcClkPrescale = IADC_calcSrcClkPrescale(IADC0, 10000000UL, 0);

  IADC_AllConfigs_t all_configs = IADC_ALLCONFIGS_DEFAULT;
  all_configs.configs[0].reference      = iadcCfgReferenceInt1V2;
  all_configs.configs[0].vRef           = 1210;
  all_configs.configs[0].analogGain     = iadcCfgAnalogGain0P5x;
  all_configs.configs[0].osrHighSpeed   = iadcCfgOsrHighSpeed32x;
  all_configs.configs[0].adcClkPrescale = IADC_calcAdcClkPrescale(
      IADC0, 1000000UL, 0, iadcCfgModeNormal, init.srcClkPrescale);

  IADC_init(IADC0, &init, &all_configs);

  IADC_InitSingle_t init_single = IADC_INITSINGLE_DEFAULT;
  init_single.alignment = iadcAlignRight12;

  IADC_SingleInput_t single_input = IADC_SINGLEINPUT_DEFAULT;
  single_input.posInput = iadcPosInputAvdd;
  single_input.negInput = iadcNegInputGnd;
  single_input.configId = 0;

  IADC_initSingle(IADC0, &init_single, &single_input);
  return true;
}

static bool iadc_read_avdd_mv(uint16_t *avdd_mv)
{
  IADC_clearInt(IADC0, IADC_IF_SINGLEDONE);
  IADC_command(IADC0, iadcCmdStartSingle);

  uint32_t spin = 200000UL;
  while ((IADC_getInt(IADC0) & IADC_IF_SINGLEDONE) == 0UL) {
    if (--spin == 0UL) {
      return false;
    }
  }

  IADC_Result_t res = IADC_pullSingleFifoResult(IADC0);
  uint32_t mv = ((uint32_t)res.data * 2420UL * 4UL) / 4095UL;
  *avdd_mv = (uint16_t)mv;
  return true;
}

#elif (SENSOR2_MODE == SENSOR2_MODE_DHT22_1WIRE)

static void dwt_enable_cycles(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static void delay_us(uint32_t us)
{
  uint32_t cycles = (SystemCoreClock / 1000000UL) * us;
  uint32_t start = DWT->CYCCNT;
  while ((DWT->CYCCNT - start) < cycles) {
  }
}

static uint32_t wait_pin_state(uint32_t target_level, uint32_t timeout_us)
{
  uint32_t max_cycles = (SystemCoreClock / 1000000UL) * timeout_us;
  uint32_t start = DWT->CYCCNT;
  while (GPIO_PinInGet(DHT22_PORT, DHT22_PIN) != target_level) {
    if ((DWT->CYCCNT - start) >= max_cycles) {
      return 0;
    }
  }
  uint32_t elapsed = DWT->CYCCNT - start;
  uint32_t us = elapsed / (SystemCoreClock / 1000000UL);
  return (us == 0U) ? 1U : us;
}

static uint8_t dht22_read_once(int32_t *temp_x100, uint16_t *rh_x100)
{
  uint8_t bytes[5] = { 0, 0, 0, 0, 0 };

  GPIO_PinModeSet(DHT22_PORT, DHT22_PIN, gpioModePushPull, 0);
  delay_us(1200);
  GPIO_PinModeSet(DHT22_PORT, DHT22_PIN, gpioModeInputPullFilter, 1);
  delay_us(30);

  CORE_DECLARE_IRQ_STATE;
  CORE_ENTER_CRITICAL();

  if (wait_pin_state(0U, 100U) == 0U ||
      wait_pin_state(1U, 120U) == 0U ||
      wait_pin_state(0U, 120U) == 0U) {
    CORE_EXIT_CRITICAL();
    return S2_ERR_TIMEOUT;
  }

  for (uint8_t i = 0; i < 40U; i++) {
    if (wait_pin_state(1U, 80U) == 0U) {
      CORE_EXIT_CRITICAL();
      return S2_ERR_TIMEOUT;
    }
    uint32_t high_us = wait_pin_state(0U, 110U);
    if (high_us == 0U) {
      CORE_EXIT_CRITICAL();
      return S2_ERR_TIMEOUT;
    }
    bytes[i / 8U] <<= 1;
    if (high_us > 42U) {
      bytes[i / 8U] |= 1U;
    }
  }

  CORE_EXIT_CRITICAL();

  uint8_t sum = (uint8_t)((bytes[0] + bytes[1] + bytes[2] + bytes[3]) & 0xFFU);
  if (sum != bytes[4]) {
    return S2_ERR_CHECKSUM;
  }

  uint16_t raw_rh = (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
  uint16_t raw_t  = (uint16_t)(((uint16_t)(bytes[2] & 0x7FU) << 8) | bytes[3]);
  int32_t t_x100  = (int32_t)raw_t * 10;
  if ((bytes[2] & 0x80U) != 0U) {
    t_x100 = -t_x100;
  }

  *rh_x100   = (uint16_t)(raw_rh * 10U);
  *temp_x100 = t_x100;
  return S2_ERR_NONE;
}

#elif (SENSOR2_MODE == SENSOR2_MODE_LM393_IADC)

_Static_assert(SOIL_AO_PORT == gpioPortB && SOIL_AO_PIN == 0U,
               "LM393 EXP-only ADC channel/bus below requires PB00/EXP7");
_Static_assert(SOIL_DO_PORT == gpioPortB && SOIL_DO_PIN == 1U,
               "LM393 EXP-only digital input requires PB01/EXP9");

bool lm393_init(void)
{
  CMU_ClockEnable(cmuClock_GPIO, true);
  /* Only Kit 3 enters this branch; it has LM393 and no BH1750.
   * Release generated I2CSPM routes BEFORE connecting PB00 to the analog bus. */
  I2C_Enable(I2C0, false);
  GPIO->I2CROUTE[0].ROUTEEN = 0U;
  GPIO_PinModeSet(SOIL_AO_PORT, SOIL_AO_PIN, gpioModeDisabled, 0);
  GPIO_PinModeSet(SOIL_DO_PORT, SOIL_DO_PIN, gpioModeInputPullFilter, 1);
  GPIO->BBUSALLOC = (GPIO->BBUSALLOC & ~_GPIO_BBUSALLOC_BEVEN0_MASK)
                   | GPIO_BBUSALLOC_BEVEN0_ADC0;
  CMU_ClockSelectSet(cmuClock_IADCCLK, cmuSelect_FSRCO);
  CMU_ClockEnable(cmuClock_IADC0, true);
  IADC_reset(IADC0);
  IADC_Init_t init = IADC_INIT_DEFAULT;
  init.warmup = iadcWarmupNormal;
  init.srcClkPrescale = IADC_calcSrcClkPrescale(IADC0, 10000000UL, 0);
  IADC_AllConfigs_t configs = IADC_ALLCONFIGS_DEFAULT;
  configs.configs[0].reference = iadcCfgReferenceVddx;
  configs.configs[0].vRef = SOIL_ADC_REFERENCE_MV;
  configs.configs[0].analogGain = iadcCfgAnalogGain1x;
  configs.configs[0].osrHighSpeed = iadcCfgOsrHighSpeed32x;
  configs.configs[0].adcClkPrescale = IADC_calcAdcClkPrescale(
      IADC0, 1000000UL, 0, iadcCfgModeNormal, init.srcClkPrescale);
  IADC_init(IADC0, &init, &configs);
  IADC_InitSingle_t single = IADC_INITSINGLE_DEFAULT;
  single.alignment = iadcAlignRight12;
  IADC_SingleInput_t input = IADC_SINGLEINPUT_DEFAULT;
  input.posInput = iadcPosInputPortBPin0;
  input.negInput = iadcNegInputGnd;
  IADC_initSingle(IADC0, &single, &input);
  return true;
}

bool lm393_read(lm393_reading_t *out)
{
  if (out == NULL) return false;
  memset(out, 0, sizeof(*out));
  out->digital_level = (uint8_t)GPIO_PinInGet(SOIL_DO_PORT, SOIL_DO_PIN);
  uint32_t sum = 0;
  /* Bound each conversion wait; do not block Bluetooth for an unbounded loop. */
  for (uint32_t i = 0; i < SOIL_ADC_AVERAGE_COUNT; i++) {
    while (IADC_getSingleFifoCnt(IADC0) != 0U) (void)IADC_pullSingleFifoResult(IADC0);
    IADC_command(IADC0, iadcCmdStartSingle);
    uint32_t start = sl_sleeptimer_get_tick_count();
    uint32_t timeout = sl_sleeptimer_ms_to_tick(2U);
    while ((IADC_getStatus(IADC0) & IADC_STATUS_SINGLEFIFODV) == 0U) {
      if ((sl_sleeptimer_get_tick_count() - start) >= timeout) {
        IADC_command(IADC0, iadcCmdStopSingle);
        return false;
      }
    }
    IADC_Result_t sample = IADC_pullSingleFifoResult(IADC0);
    sum += sample.data & 0x0FFFU;
  }
  out->raw = (uint16_t)((sum + SOIL_ADC_AVERAGE_COUNT / 2U) / SOIL_ADC_AVERAGE_COUNT);
  out->millivolts = lm393_raw_to_mv(out->raw, SOIL_ADC_REFERENCE_MV);
  out->calibrated = SOIL_CALIBRATED && lm393_relative_x100(
      out->raw, SOIL_RAW_DRY, SOIL_RAW_WET, &out->moisture_x100);
  out->ok = true;
  return true;
}

#else /* SENSOR2_MODE_MAX31855_SPI (2) hoac SENSOR2_MODE_MAX6675_SPI (3) */

/* Tren EFR32MG21 (QFN32), USART1 chi route duoc Port A/B; chi USART2 route duoc
 * Port C/D (PC01=EXP_6, PD02=EXP_11, PD03=EXP_13). Vi Memory LCD cung dung
 * USART2 (TX=PC00, CLK=PC02, CS=PC03 active-HIGH), ta chia se USART2 bang cach
 * luu/phuc hoi DBUS USARTROUTE[2] trong moi lan doc cam bien. */
static void max_spi_wait_txc(void)
{
  if ((MAX_SPI_USART->STATUS & USART_STATUS_TXENS) == 0UL) {
    return;
  }
  uint32_t spin = 20000UL;
  while (((MAX_SPI_USART->STATUS & USART_STATUS_TXC) == 0UL) && (--spin > 0UL)) {
  }
}

static void max_spi_flush_rx(void)
{
  while ((MAX_SPI_USART->STATUS & USART_STATUS_RXDATAV) != 0UL) {
    (void)USART_Rx(MAX_SPI_USART);
  }
}

static void max_spi_init(void)
{
  CMU_ClockEnable(cmuClock_GPIO, true);
  CMU_ClockEnable(MAX_SPI_CLOCK, true);

  /* Keo xuong (pull=0) tren MISO de khi chua cam module luon doc 0x00000000 */
  GPIO_PinModeSet(MAX_SPI_MISO_PORT, MAX_SPI_MISO_PIN, gpioModeInputPull, 0);
  GPIO_PinModeSet(MAX_SPI_CLK_PORT,  MAX_SPI_CLK_PIN,  gpioModePushPull, 0);
  GPIO_PinModeSet(MAX_SPI_CS_PORT,   MAX_SPI_CS_PIN,   gpioModePushPull, 1);

  /* Khong goi USART_Reset de tranh pha cau hinh Memory LCD (da khoi tao truoc do) */
  if ((MAX_SPI_USART->STATUS & (USART_STATUS_TXENS | USART_STATUS_RXENS)) == 0UL) {
    USART_InitSync_TypeDef init = USART_INITSYNC_DEFAULT;
    init.enable       = usartEnable;
    init.baudrate     = MAX_SPI_BITRATE;
    init.databits     = usartDatabits8;
    init.master       = true;
    init.msbf         = true;
    init.clockMode    = usartClockMode0; /* CPOL=0, CPHA=0 */
    init.autoCsEnable = false;

    USART_InitSync(MAX_SPI_USART, &init);
  } else {
    USART_Enable(MAX_SPI_USART, usartEnable);
  }
}

static void max_spi_read_bytes(uint8_t *buf, uint8_t len)
{
  uint32_t saved_clkroute = GPIO->USARTROUTE[MAX_SPI_USART_NUM].CLKROUTE;
  uint32_t saved_rxroute  = GPIO->USARTROUTE[MAX_SPI_USART_NUM].RXROUTE;
  uint32_t saved_routeen  = GPIO->USARTROUTE[MAX_SPI_USART_NUM].ROUTEEN;

  max_spi_wait_txc();

  GPIO->USARTROUTE[MAX_SPI_USART_NUM].ROUTEEN = 0UL;
  GPIO->USARTROUTE[MAX_SPI_USART_NUM].RXROUTE =
      ((uint32_t)MAX_SPI_MISO_PORT << _GPIO_USART_RXROUTE_PORT_SHIFT)
      | ((uint32_t)MAX_SPI_MISO_PIN << _GPIO_USART_RXROUTE_PIN_SHIFT);
  GPIO->USARTROUTE[MAX_SPI_USART_NUM].CLKROUTE =
      ((uint32_t)MAX_SPI_CLK_PORT << _GPIO_USART_CLKROUTE_PORT_SHIFT)
      | ((uint32_t)MAX_SPI_CLK_PIN << _GPIO_USART_CLKROUTE_PIN_SHIFT);
  GPIO->USARTROUTE[MAX_SPI_USART_NUM].ROUTEEN =
      GPIO_USART_ROUTEEN_RXPEN | GPIO_USART_ROUTEEN_CLKPEN;

  max_spi_flush_rx();

  GPIO_PinOutClear(MAX_SPI_CS_PORT, MAX_SPI_CS_PIN);
  sl_udelay_wait(5U);

  for (uint8_t i = 0; i < len; i++) {
    buf[i] = USART_SpiTransfer(MAX_SPI_USART, 0x00U);
  }

  sl_udelay_wait(2U);
  GPIO_PinOutSet(MAX_SPI_CS_PORT, MAX_SPI_CS_PIN);

  max_spi_wait_txc();
  max_spi_flush_rx();

  GPIO->USARTROUTE[MAX_SPI_USART_NUM].ROUTEEN  = 0UL;
  GPIO->USARTROUTE[MAX_SPI_USART_NUM].RXROUTE  = saved_rxroute;
  GPIO->USARTROUTE[MAX_SPI_USART_NUM].CLKROUTE = saved_clkroute;
  GPIO->USARTROUTE[MAX_SPI_USART_NUM].ROUTEEN  = saved_routeen;
}

#if (SENSOR2_MODE == SENSOR2_MODE_MAX31855_SPI)
static uint8_t max31855_read_once(int32_t *probe_x100, int32_t *amb_x100)
{
  uint8_t b[4] = { 0, 0, 0, 0 };

  max_spi_read_bytes(b, 4U);

  uint32_t raw32 = ((uint32_t)b[0] << 24)
                   | ((uint32_t)b[1] << 16)
                   | ((uint32_t)b[2] << 8)
                   | (uint32_t)b[3];

  if (raw32 == 0x00000000UL || raw32 == 0xFFFFFFFFUL) {
    return S2_ERR_SPI_NO_RESP;
  }

  /* Bit 17 va Bit 3 phai luon bang 0 theo datasheet MAX31855 */
  if ((raw32 & 0x00020008UL) != 0UL) {
    return S2_ERR_FRAME;
  }

  /* Bits 15..4: Nhiet do noi bo Cold-Junction (12-bit signed, 0.0625 C/LSB) */
  int16_t int_raw = (int16_t)((raw32 >> 4) & 0x0FFFUL);
  if ((int_raw & 0x0800) != 0) {
    int_raw = (int16_t)(int_raw | (int16_t)0xF000);
  }
  int32_t amb_scaled = (int32_t)int_raw * 625L;
  *amb_x100 = (amb_scaled >= 0) ? ((amb_scaled + 50L) / 100L) : ((amb_scaled - 50L) / 100L);

  /* Kiem tra bit loi D16 (Fault) va chi tiet D0..D2 */
  if ((raw32 & 0x00010007UL) != 0UL) {
    if ((raw32 & 0x01UL) != 0UL) {
      return S2_ERR_OPEN_TC;
    }
    if ((raw32 & 0x02UL) != 0UL) {
      return S2_ERR_SHORT_GND;
    }
    if ((raw32 & 0x04UL) != 0UL) {
      return S2_ERR_SHORT_VCC;
    }
    return S2_ERR_FRAME;
  }

  /* Bits 31..18: Nhiet do dau do Type-K (14-bit signed, 0.25 C/LSB) */
  int16_t tc_raw = (int16_t)((raw32 >> 18) & 0x3FFFUL);
  if ((tc_raw & 0x2000) != 0) {
    tc_raw = (int16_t)(tc_raw | (int16_t)0xC000);
  }
  *probe_x100 = (int32_t)tc_raw * 25L;
  return S2_ERR_NONE;
}
#else /* SENSOR2_MODE == SENSOR2_MODE_MAX6675_SPI */
static uint8_t max6675_read_once(int32_t *probe_x100)
{
  uint8_t b[2] = { 0, 0 };

  max_spi_read_bytes(b, 2U);

  uint16_t raw16 = (uint16_t)(((uint16_t)b[0] << 8) | b[1]);
  if (raw16 == 0x0000U || raw16 == 0xFFFFU) {
    return S2_ERR_SPI_NO_RESP;
  }
  if ((raw16 & 0x0002U) != 0U) {
    return S2_ERR_FRAME;
  }
  if ((raw16 & 0x0004U) != 0U) {
    return S2_ERR_OPEN_TC;
  }

  uint16_t tc_raw = (uint16_t)((raw16 >> 3) & 0x0FFFU);
  *probe_x100 = (int32_t)tc_raw * 25L;
  return S2_ERR_NONE;
}
#endif /* SENSOR2_MODE_MAX31855_SPI */

#endif /* SENSOR2_MODE */

void sensor2_reset_filter(void)
{
  memset(g_temp_win, 0, sizeof(g_temp_win));
  g_temp_cnt     = 0;
  g_temp_idx     = 0;
  g_temp_ema_ok  = false;
  g_temp_ema_x10 = 0;
}

bool sensor2_init(void)
{
  sensor2_reset_filter();
  g_s2_errors = 0;

#if (SENSOR2_MODE == SENSOR2_MODE_INTERNAL_IADC)
  g_s2_init = iadc_sensor_init();
#elif (SENSOR2_MODE == SENSOR2_MODE_LM393_IADC)
  g_s2_init = lm393_init();
#elif (SENSOR2_MODE == SENSOR2_MODE_DHT22_1WIRE)
  dwt_enable_cycles();
  GPIO_PinModeSet(DHT22_PORT, DHT22_PIN, gpioModeInputPullFilter, 1);
  g_last_dht_tick = 0;
  g_dht_cached_ok = false;
  g_s2_init = true;
#else
  max_spi_init();
  g_s2_init = true;
#endif
  return g_s2_init;
}

bool sensor2_read(filter_mode_t filter_mode, sensor2_data_t *out)
{
  if (out == NULL) {
    return false;
  }
  if (!g_s2_init) {
    sensor2_init();
  }

  out->mode = (uint8_t)SENSOR2_MODE;

#if (SENSOR2_MODE == SENSOR2_MODE_INTERNAL_IADC)
  uint16_t avdd_mv = 0;
  bool adc_ok = iadc_read_avdd_mv(&avdd_mv);
  float die_temp_c = EMU_TemperatureGet();
  int32_t raw_temp_x100 = (int32_t)(die_temp_c * 100.0f);

  out->temp_x100     = apply_temp_filter(raw_temp_x100, filter_mode);
  out->amb_temp_x100 = out->temp_x100;
  out->aux_val       = avdd_mv;
  out->ok            = adc_ok;
  if (!adc_ok) {
    g_s2_errors++;
    out->err_code = S2_ERR_TIMEOUT;
  } else {
    out->err_code = S2_ERR_NONE;
  }
  out->error_count = g_s2_errors;
  return adc_ok;

#elif (SENSOR2_MODE == SENSOR2_MODE_LM393_IADC)
  (void)filter_mode; /* LM393 uses a 16-conversion mean; no temperature filter. */
  bool ok = lm393_read(&out->soil);
  out->temp_x100 = 0;
  out->amb_temp_x100 = 0;
  out->aux_val = out->soil.millivolts;
  out->ok = ok;
  out->err_code = ok ? S2_ERR_NONE : S2_ERR_TIMEOUT;
  if (!ok) g_s2_errors++;
  out->error_count = g_s2_errors;
  return ok;

#elif (SENSOR2_MODE == SENSOR2_MODE_DHT22_1WIRE)
  uint32_t now = sl_sleeptimer_get_tick_count();
  uint32_t min_gap = sl_sleeptimer_ms_to_tick(2000U);

  if (!g_dht_cached_ok || (now - g_last_dht_tick) >= min_gap) {
    uint8_t err = S2_ERR_TIMEOUT;
    int32_t raw_t = 0;
    uint16_t raw_rh = 0;
    for (uint8_t attempt = 0; attempt < 2U; attempt++) {
      err = dht22_read_once(&raw_t, &raw_rh);
      if (err == S2_ERR_NONE) {
        break;
      }
      sl_sleeptimer_delay_millisecond(30);
    }
    g_last_dht_tick = sl_sleeptimer_get_tick_count();
    if (err == S2_ERR_NONE) {
      g_dht_cached_ok = true;
      g_dht_cached_t  = raw_t;
      g_dht_cached_rh = raw_rh;
      out->err_code   = S2_ERR_NONE;
    } else {
      g_s2_errors++;
      out->err_code      = err;
      out->ok            = false;
      out->amb_temp_x100 = 0;
      out->error_count   = g_s2_errors;
      return false;
    }
  } else {
    out->err_code = S2_ERR_NONE;
  }

  out->temp_x100     = apply_temp_filter(g_dht_cached_t, filter_mode);
  out->amb_temp_x100 = out->temp_x100;
  out->aux_val       = g_dht_cached_rh;
  out->ok            = g_dht_cached_ok;
  out->error_count   = g_s2_errors;
  return g_dht_cached_ok;

#elif (SENSOR2_MODE == SENSOR2_MODE_MAX31855_SPI)
  int32_t raw_probe = 0;
  int32_t raw_amb   = 0;
  uint8_t err = max31855_read_once(&raw_probe, &raw_amb);

  if (err == S2_ERR_SPI_NO_RESP || err == S2_ERR_FRAME) {
    g_s2_errors++;
    out->temp_x100     = 0;
    out->amb_temp_x100 = 0;
    out->aux_val       = 0U;
    out->ok            = false;
    out->err_code      = err;
    out->error_count   = g_s2_errors;
    return false;
  }

  /* Cold-Junction ambient temp van hop le ngay ca khi dut day Type-K */
  out->amb_temp_x100 = raw_amb;
  out->aux_val       = (uint16_t)(int16_t)raw_amb;

  if (err != S2_ERR_NONE) {
    g_s2_errors++;
    out->temp_x100   = 0;
    out->ok          = false;
    out->err_code    = err;
    out->error_count = g_s2_errors;
    return false;
  }

  out->temp_x100   = apply_temp_filter(raw_probe, filter_mode);
  out->ok          = true;
  out->err_code    = S2_ERR_NONE;
  out->error_count = g_s2_errors;
  return true;

#else /* SENSOR2_MODE == SENSOR2_MODE_MAX6675_SPI */
  int32_t raw_probe = 0;
  uint8_t err = max6675_read_once(&raw_probe);

  out->amb_temp_x100 = 0;
  out->aux_val       = 0U;

  if (err != S2_ERR_NONE) {
    g_s2_errors++;
    out->temp_x100   = 0;
    out->ok          = false;
    out->err_code    = err;
    out->error_count = g_s2_errors;
    return false;
  }

  out->temp_x100   = apply_temp_filter(raw_probe, filter_mode);
  out->ok          = true;
  out->err_code    = S2_ERR_NONE;
  out->error_count = g_s2_errors;
  return true;
#endif
}
