#include "rtc_pcf85063.h"
#include "config.h"
#ifndef PRAYER_PORTRAIT

#include <Arduino.h>
#include <driver/i2c.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

/* Ø³Ø¬Ù„Ø§Øª PCF85063 */
#define RTC_REG_CTRL1    0x00
#define RTC_REG_SECONDS  0x02
#define RTC_REG_MINUTES  0x03
#define RTC_REG_HOURS    0x04
#define RTC_REG_DAYS     0x05
#define RTC_REG_MONTHS   0x07
#define RTC_REG_YEARS    0x08

#define SEC_OS_FLAG      (1 << 7)

/* Ù‚ÙÙ„ Ø­Ù…Ø§ÙŠØ© Ù†Ø§Ù‚Ù„ I2C (ØªØªÙ‚Ø§Ø³Ù…Ù‡ Ù…Ù‡Ù…Ø© Ø§Ù„Ù„Ù…Ø³ ÙˆÙ…Ù‡Ù…Ø© Ø§Ù„Ù‚Ø±Ø§Ø¡Ø©) */
static SemaphoreHandle_t rtc_mux = nullptr;

static bool pcf_write(uint8_t reg, const uint8_t *data, size_t len)
{
    if (xSemaphoreTake(rtc_mux, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }
    bool ok = false;
    do {
        /* ÙƒØªØ§Ø¨Ø© Ø§Ù„Ø¹Ù†ÙˆØ§Ù† Ø«Ù… Ø§Ù„Ø¨ÙŠØ§Ù†Ø§Øª ÙÙŠ Ø¹Ù…Ù„ÙŠØ© ÙˆØ§Ø­Ø¯Ø© (Ø³Ø¨Ù‚ Ø§Ù„Ø¹Ù†Ø§ÙˆÙŠÙ† ØªÙ„Ù‚Ø§Ø¦ÙŠØ§Ù‹) */
        uint8_t buf[16];
        if (len + 1 > sizeof(buf)) break;
        buf[0] = reg;
        memcpy(&buf[1], data, len);
        if (i2c_master_write_to_device(
                (i2c_port_t)RTC_I2C_PORT, RTC_I2C_ADDR, buf, len + 1,
                RTC_I2C_TIMEOUT) != ESP_OK) {
            break;
        }
        ok = true;
    } while (0);
    xSemaphoreGive(rtc_mux);
    return ok;
}

static bool pcf_read(uint8_t reg, uint8_t *data, size_t len)
{
    if (xSemaphoreTake(rtc_mux, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }
    bool ok = false;
    do {
        if (i2c_master_write_to_device(
                (i2c_port_t)RTC_I2C_PORT, RTC_I2C_ADDR, &reg, 1,
                RTC_I2C_TIMEOUT) != ESP_OK) {
            break;
        }
        if (i2c_master_read_from_device(
                (i2c_port_t)RTC_I2C_PORT, RTC_I2C_ADDR, data, len,
                RTC_I2C_TIMEOUT) != ESP_OK) {
            break;
        }
        ok = true;
    } while (0);
    xSemaphoreGive(rtc_mux);
    return ok;
}

/* --- ØªØ­ÙˆÙŠÙ„Ø§Øª Ø§Ù„ØªÙ‚ÙˆÙŠÙ… (Ø®ÙˆØ§Ø±Ø²Ù…ÙŠØ§Øª Howard Hinnant) --- */
static int64_t days_from_civil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void civil_from_days(int64_t z, int *y, unsigned *m, unsigned *d)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t y64 = (int64_t)yoe + era * 400;
    const int doy = (int)(doe - (365 * yoe + yoe / 4 - yoe / 100));
    const unsigned mp = (5 * doy + 2) / 153;
    *m = mp + (mp < 10 ? 3 : -9);
    *y = (int)(y64 + (*m <= 2));
    *d = doy - (153 * mp + 2) / 5 + 1;
}

static inline uint8_t to_bcd(int v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

static inline int from_bcd(uint8_t v)
{
    return (int)(((v >> 4) & 0x0F) * 10 + (v & 0x0F));
}

/* ØªØ­ÙˆÙŠÙ„ Ø²Ù…Ù† UNIX (UTC) Ø¥Ù„Ù‰ Ø§Ù„Ø³Ø¬Ù„Ø§Øª */
static bool epoch_to_rtc_fields(time_t t, uint8_t regs[7])
{
    int64_t t64 = t;
    int64_t days = t64 / 86400;
    long sod = (long)(t64 % 86400);
    if (sod < 0) { sod += 86400; days -= 1; }

    int y; unsigned mo, d;
    civil_from_days(days, &y, &mo, &d);
    if (y < 2000 || y > 2099) return false;   /* PCF85063: 2000-2099 */

    int h = (int)(sod / 3600);
    int mi = (int)((sod % 3600) / 60);
    int s = (int)(sod % 60);

    regs[0] = to_bcd(s);          /* Ø§Ù„Ø«ÙˆØ§Ù†ÙŠ */
    regs[1] = to_bcd(mi);         /* Ø§Ù„Ø¯Ù‚Ø§Ø¦Ù‚ */
    regs[2] = to_bcd(h);          /* Ø§Ù„Ø³Ø§Ø¹Ø§Øª (24h) */
    regs[3] = to_bcd((int)d);     /* Ø§Ù„ÙŠÙˆÙ… */
    regs[4] = 0;                  /* ÙŠÙˆÙ… Ø§Ù„Ø£Ø³Ø¨ÙˆØ¹ */
    regs[5] = to_bcd((int)mo);    /* Ø§Ù„Ø´Ù‡Ø± */
    regs[6] = to_bcd(y % 100);    /* Ø§Ù„Ø³Ù†Ø© */
    return true;
}

/* ØªØ­ÙˆÙŠÙ„ Ø§Ù„Ø³Ø¬Ù„Ø§Øª Ø¥Ù„Ù‰ Ø²Ù…Ù† UNIX (UTC) */
static bool rtc_fields_to_epoch(const uint8_t b[7], time_t *out)
{
    int s = from_bcd(b[0]);
    int mi = from_bcd(b[1]);
    int h = from_bcd(b[2]);
    int d = from_bcd(b[3]);
    int mo = from_bcd(b[5]);
    int y = 2000 + from_bcd(b[6]);
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60) {
        return false;
    }
    *out = (time_t)(days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + s);
    return true;
}

bool pcf_init(void)
{
    if (rtc_mux == nullptr) {
        rtc_mux = xSemaphoreCreateMutex();
    }
    uint8_t b = 0;
    return pcf_read(RTC_REG_SECONDS, &b, 1);
}

bool pcf_is_valid(void)
{
    uint8_t b = 0;
    if (!pcf_read(RTC_REG_SECONDS, &b, 1)) {
        return false;
    }
    /* OS=1 ØªØ¹Ù†ÙŠ Ø£Ù† Ø§Ù„Ù…Ø°Ø¨Ø°Ø¨ ØªÙˆÙ‚Ù Ù…Ø¤Ø®Ø±Ø§Ù‹ (Ø§Ù†Ù‚Ø·Ø§Ø¹ Ø§Ù„Ø¨Ø·Ø§Ø±ÙŠØ©) */
    return (b & SEC_OS_FLAG) == 0;
}

bool pcf_set_epoch(time_t t)
{
    uint8_t regs[7];
    if (!epoch_to_rtc_fields(t, regs)) {
        return false;
    }
    /* Ø¥ÙŠÙ‚Ø§Ù Ø§Ù„Ø¹Ø¯ØŒ ÙƒØªØ§Ø¨Ø© Ø§Ù„ÙˆÙ‚ØªØŒ Ø«Ù… Ø§Ø³ØªØ¦Ù†Ø§Ù Ø§Ù„Ø¹Ø¯ */
    uint8_t ctrl = 0x00;
    if (!pcf_write(RTC_REG_CTRL1, &ctrl, 1)) {
        return false;
    }
    if (!pcf_write(RTC_REG_SECONDS, regs, 7)) {
        return false;
    }
    return true;
}

bool pcf_get_epoch(time_t *t)
{
    uint8_t b[7];
    if (!pcf_read(RTC_REG_SECONDS, b, 7)) {
        return false;
    }
    if ((b[0] & SEC_OS_FLAG) != 0) {
        return false;   /* Ø§Ù„Ù…Ø°Ø¨Ø°Ø¨ Ù…ØªÙˆÙ‚ÙØŒ Ø§Ù„ÙˆÙ‚Øª ØºÙŠØ± Ù…ÙˆØ«ÙˆÙ‚ */
    }
    b[0] &= (uint8_t)~SEC_OS_FLAG;
    return rtc_fields_to_epoch(b, t);
}
#endif
