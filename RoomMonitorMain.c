#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "xil_io.h"
#include "xtime_l.h"

#ifndef BRINGUP_STAGE
#define BRINGUP_STAGE 1
#endif
/* 1 = buttons/LEDs, 2 = TMP3, 3 = ALS, 4 = OLED, 5 = full monitor. */
#define GPIO_OUT 0x41200000U
#define GPIO_IN  0x41200008U
#define TMP_ADDR 0x48U
#define BIT(n) (1U << (n))

/* AXI GPIO channel 1 outputs, as wired in room_top.v. */
enum {
    HOT_LED = BIT(0), DARK_LED = BIT(1), SCL_LOW = BIT(2), SDA_LOW = BIT(3),
    OLED_SELECT = BIT(4), OLED_DIN = BIT(5), OLED_CLK = BIT(6), OLED_DC = BIT(7),
    OLED_RESET_RELEASE = BIT(8), OLED_VBAT_ENABLE = BIT(9),
    OLED_VDD_ENABLE = BIT(10), ALS_REQUEST = BIT(11)
};

/* AXI GPIO channel 2 inputs. Button states occupy bits 3:0. */
enum {
    SCL_IN = BIT(4), SDA_IN = BIT(5), ALS_DATA_SHIFT = 6,
    ALS_BUSY = BIT(14), ALS_DONE = BIT(15)
};

static uint32_t outputs;
static uint8_t frame[4 * 128];

static uint64_t ticks(void)
{
    XTime now;
    XTime_GetTime(&now);
    return now;
}

static uint64_t after_us(unsigned us)
{
    return ticks() + ((uint64_t)COUNTS_PER_SECOND * us + 999999U) / 1000000U;
}

static void delay_us(unsigned us)
{
    uint64_t until = after_us(us);
    while (ticks() < until) {}
}

static void write_outputs(uint32_t mask, uint32_t value)
{
    outputs = (outputs & ~mask) | (value & mask);
    Xil_Out32(GPIO_OUT, outputs);
}

static bool i2c_scl_high(void)
{
    write_outputs(SCL_LOW, 0);
    uint64_t until = after_us(1000);
    while (!(Xil_In32(GPIO_IN) & SCL_IN)) {
        if (ticks() >= until)
            return false;
    }
    delay_us(5);
    return true;
}

static bool i2c_start(void)
{
    write_outputs(SDA_LOW, 0);
    delay_us(5);
    if (!i2c_scl_high() || !(Xil_In32(GPIO_IN) & SDA_IN))
        return false;
    write_outputs(SDA_LOW, SDA_LOW);
    delay_us(5);
    write_outputs(SCL_LOW, SCL_LOW);
    return true;
}

static bool i2c_stop(void)
{
    write_outputs(SDA_LOW | SCL_LOW, SDA_LOW | SCL_LOW);
    delay_us(5);
    bool released = i2c_scl_high();
    write_outputs(SDA_LOW | SCL_LOW, 0);
    delay_us(5);
    return released && (Xil_In32(GPIO_IN) & SDA_IN) != 0;
}

static bool i2c_bit(bool release, bool *received)
{
    write_outputs(SDA_LOW, release ? 0 : SDA_LOW);
    delay_us(5);
    if (!i2c_scl_high())
        return false;
    *received = (Xil_In32(GPIO_IN) & SDA_IN) != 0;
    write_outputs(SCL_LOW, SCL_LOW);
    return true;
}

static bool i2c_write(uint8_t byte)
{
    bool received;
    for (unsigned mask = 0x80; mask != 0; mask >>= 1) {
        if (!i2c_bit((byte & mask) != 0, &received))
            return false;
    }
    return i2c_bit(true, &received) && !received;
}

static bool i2c_read(uint8_t *byte, bool last)
{
    bool received;
    *byte = 0;
    for (unsigned n = 0; n < 8; ++n) {
        if (!i2c_bit(true, &received))
            return false;
        *byte = (uint8_t)((*byte << 1) | received);
    }
    return i2c_bit(last, &received);
}

static bool read_temperature(int *centi_c)
{
    uint8_t high, low;
    bool ok = i2c_start() && i2c_write(TMP_ADDR << 1) && i2c_write(0) &&
              i2c_start() && i2c_write((TMP_ADDR << 1) | 1) &&
              i2c_read(&high, false) && i2c_read(&low, true);
    if (!i2c_stop() || !ok)
        return false;

    int raw = ((int)high << 8) | low;
    if (raw >= 32768)
        raw -= 65536;
    *centi_c = raw * 100 / 256;
    return true;
}

static bool read_light(unsigned *raw)
{
    if (Xil_In32(GPIO_IN) & ALS_BUSY)
        return false;

    write_outputs(ALS_REQUEST, ALS_REQUEST);
    /* At 2 MHz the 16-clock frame and final half-cycle take 8.25 us.
       Let the new request clear any previous DONE before checking it. */
    delay_us(10);
    write_outputs(ALS_REQUEST, 0);

    uint64_t until = after_us(1000);
    do {
        uint32_t result = Xil_In32(GPIO_IN);
        if (result & ALS_DONE) {
            *raw = (result >> ALS_DATA_SHIFT) & 0xffU;
            return true;
        }
    } while (ticks() < until);
    return false;
}

static void oled_transfer(bool data, const uint8_t *bytes, unsigned size)
{
    write_outputs(OLED_DC, data ? OLED_DC : 0);
    write_outputs(OLED_SELECT | OLED_CLK, OLED_SELECT);
    for (unsigned i = 0; i < size; ++i) {
        for (unsigned mask = 0x80; mask; mask >>= 1) {
            write_outputs(OLED_DIN, (bytes[i] & mask) ? OLED_DIN : 0);
            delay_us(1);
            write_outputs(OLED_CLK, OLED_CLK);
            delay_us(1);
            write_outputs(OLED_CLK, 0);
        }
    }
    write_outputs(OLED_SELECT, 0);
}

static void oled_flush(void)
{
    static const uint8_t window[] = {0x21, 0, 127, 0x22, 0, 3};
    oled_transfer(false, window, sizeof window);
    oled_transfer(true, frame, sizeof frame);
}

static void oled_init(void)
{
    static const uint8_t setup[] = {
        0xae, 0xd5, 0x80, 0xa8, 0x1f, 0xd3, 0x00, 0x40, 0x8d, 0x14,
        0x20, 0x00, 0xa1, 0xc8, 0xda, 0x02, 0x81, 0x30,
        0xd9, 0xf1, 0xdb, 0x40, 0xa4, 0xa6, 0x2e
    };
    static const uint8_t on = 0xaf;
    write_outputs(OLED_VDD_ENABLE | OLED_RESET_RELEASE, OLED_VDD_ENABLE);
    delay_us(2000);
    write_outputs(OLED_RESET_RELEASE, OLED_RESET_RELEASE);
    delay_us(2000);
    oled_transfer(false, setup, sizeof setup);
    oled_flush();
    write_outputs(OLED_VBAT_ENABLE, OLED_VBAT_ENABLE);
    delay_us(100000);
    oled_transfer(false, &on, 1);
}

/* Five vertical pixel columns per glyph. The sixth pixel column is spacing. */
static const uint8_t digits[10][5] = {
    {0x3e,0x51,0x49,0x45,0x3e}, {0,0x42,0x7f,0x40,0},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4b,0x31},
    {0x18,0x14,0x12,0x7f,0x10}, {0x27,0x45,0x45,0x45,0x39},
    {0x3c,0x4a,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1e}
};
static const uint8_t letters[26][5] = {
    {0x7e,0x11,0x11,0x11,0x7e}, {0x7f,0x49,0x49,0x49,0x36},
    {0x3e,0x41,0x41,0x41,0x22}, {0x7f,0x41,0x41,0x22,0x1c},
    {0x7f,0x49,0x49,0x49,0x41}, {0x7f,0x09,0x09,0x09,0x01},
    {0x3e,0x41,0x49,0x49,0x7a}, {0x7f,0x08,0x08,0x08,0x7f},
    {0,0x41,0x7f,0x41,0}, {0x20,0x40,0x41,0x3f,0x01},
    {0x7f,0x08,0x14,0x22,0x41}, {0x7f,0x40,0x40,0x40,0x40},
    {0x7f,0x02,0x0c,0x02,0x7f}, {0x7f,0x04,0x08,0x10,0x7f},
    {0x3e,0x41,0x41,0x41,0x3e}, {0x7f,0x09,0x09,0x09,0x06},
    {0x3e,0x41,0x51,0x21,0x5e}, {0x7f,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7f,0x01,0x01},
    {0x3f,0x40,0x40,0x40,0x3f}, {0x1f,0x20,0x40,0x20,0x1f},
    {0x7f,0x20,0x18,0x20,0x7f}, {0x63,0x14,0x08,0x14,0x63},
    {0x03,0x04,0x78,0x04,0x03}, {0x61,0x51,0x49,0x45,0x43}
};

static void oled_line(unsigned row, const char *text)
{
    static const uint8_t blank[5] = {0};
    static const uint8_t percent[5] = {0x63,0x13,0x08,0x64,0x63};
    static const uint8_t minus[5] = {0x08,0x08,0x08,0x08,0x08};
    static const uint8_t plus[5] = {0x08,0x08,0x3e,0x08,0x08};
    static const uint8_t dot[5] = {0,0x60,0x60,0,0};
    static const uint8_t slash[5] = {0x20,0x10,0x08,0x04,0x02};
    uint8_t *pixels = &frame[128 * row];
    memset(pixels, 0, 128);
    for (unsigned i = 0; text[i] && i < 21; ++i) {
        const char c = text[i];
        const uint8_t *glyph = blank;
        if (c >= 'A' && c <= 'Z') glyph = letters[c - 'A'];
        else if (c >= '0' && c <= '9') glyph = digits[c - '0'];
        else if (c == '%') glyph = percent;
        else if (c == '-') glyph = minus;
        else if (c == '+') glyph = plus;
        else if (c == '.') glyph = dot;
        else if (c == '/') glyph = slash;
        memcpy(&pixels[6 * i], glyph, 5);
    }
}

static void format_temp(char *dest, unsigned size, int centi_c, bool fahrenheit)
{
    int value = fahrenheit ? centi_c * 9 / 5 + 3200 : centi_c;
    int magnitude = value < 0 ? -value : value;
    magnitude = (magnitude + 5) / 10;
    snprintf(dest, size, "%s%d.%d %c", value < 0 ? "-" : "",
             magnitude / 10, magnitude % 10, fahrenheit ? 'F' : 'C');
}

enum page { LIVE, TEMP_LIMIT, LIGHT_LIMIT, HISTORY, PAGE_COUNT };
struct monitor {
    enum page page;
    bool fahrenheit, tmp_ok, als_ok, have_history, hot, dark;
    int temperature, minimum, maximum, temp_limit, light_limit;
    unsigned light, raw[4], light_index, light_count;
};

static void sample_temperature(struct monitor *state)
{
    state->tmp_ok = read_temperature(&state->temperature);
    if (!state->tmp_ok)
        return;
    if (!state->have_history || state->temperature < state->minimum)
        state->minimum = state->temperature;
    if (!state->have_history || state->temperature > state->maximum)
        state->maximum = state->temperature;
    state->have_history = true;
}

static void sample_light(struct monitor *state)
{
    unsigned raw;
    state->als_ok = read_light(&raw);
    if (!state->als_ok) {
        state->light_count = 0;
        state->light_index = 0;
        return;
    }
    state->raw[state->light_index] = raw;
    state->light_index = (state->light_index + 1) % 4;
    if (state->light_count < 4)
        ++state->light_count;
    unsigned sum = 0;
    for (unsigned i = 0; i < state->light_count; ++i)
        sum += state->raw[i];
    unsigned full_scale = 255 * state->light_count;
    state->light = (100 * sum + full_scale / 2) / full_scale;
}

static void update_alerts(struct monitor *s)
{
    /* Once active, clear below limit - 0.5 C or above limit + 3 percent. */
    s->hot = s->tmp_ok &&
             s->temperature >= s->temp_limit - (s->hot ? 50 : 0);
    unsigned clear_light = (unsigned)(s->light_limit + 3);
    if (clear_light > 100)
        clear_light = 100;
    s->dark = s->als_ok &&
              (s->dark ? s->light < clear_light : s->light < (unsigned)s->light_limit);
    write_outputs(HOT_LED | DARK_LED, (s->hot ? HOT_LED : 0) | (s->dark ? DARK_LED : 0));
}

static bool handle_buttons(struct monitor *s)
{
    static unsigned last_raw, stable;
    static uint64_t settle;
    unsigned raw = Xil_In32(GPIO_IN) & 15U;
    if (raw != last_raw) {
        last_raw = raw;
        settle = after_us(20000);
    }
    if (raw == stable || ticks() < settle)
        return false;

    unsigned pressed = raw & ~stable;
    stable = raw;
    if (pressed & BIT(0))
        s->page = (s->page + 1) % PAGE_COUNT;
    if ((pressed & BIT(3)) && s->page == LIVE)
        s->fahrenheit = !s->fahrenheit;
    if ((pressed & BIT(3)) && s->page == HISTORY) {
        s->have_history = s->tmp_ok;
        s->minimum = s->maximum = s->temperature;
    }

    int change = ((pressed & BIT(1)) != 0) - ((pressed & BIT(2)) != 0);
    if (s->page == TEMP_LIMIT) {
        s->temp_limit += 50 * change;
        if (s->temp_limit < 0) s->temp_limit = 0;
        if (s->temp_limit > 5000) s->temp_limit = 5000;
    } else if (s->page == LIGHT_LIMIT) {
        s->light_limit += 5 * change;
        if (s->light_limit < 0) s->light_limit = 0;
        if (s->light_limit > 100) s->light_limit = 100;
    }
    return pressed != 0;
}

static void show(const struct monitor *s)
{
    char value[20], line[32];

    if (s->page == LIVE) {
        oled_line(0, "ROOM MONITOR");
        format_temp(value, sizeof value, s->temperature, s->fahrenheit);
        snprintf(line, sizeof line, "TEMP %s", value);
        oled_line(1, s->tmp_ok ? line : "TMP3 ERROR");
        snprintf(line, sizeof line, "LIGHT %u%%", s->light);
        oled_line(2, s->als_ok ? line : "ALS ERROR");
        snprintf(line, sizeof line, "%s%s%s", s->hot ? "HOT " : "",
                 s->dark ? "DARK " : "", s->hot || s->dark ? "ALERT" : "BTN3 C/F");
        oled_line(3, line);
    } else if (s->page == HISTORY) {
        oled_line(0, "TEMPERATURE HISTORY");
        format_temp(value, sizeof value, s->minimum, s->fahrenheit);
        snprintf(line, sizeof line, "MIN %s", value);
        oled_line(1, s->have_history ? line : "MIN --");
        format_temp(value, sizeof value, s->maximum, s->fahrenheit);
        snprintf(line, sizeof line, "MAX %s", value);
        oled_line(2, s->have_history ? line : "MAX --");
        oled_line(3, "BTN3 RESET");
    } else {
        if (s->page == TEMP_LIMIT) {
            oled_line(0, "HIGH TEMP LIMIT");
            format_temp(value, sizeof value, s->temp_limit, s->fahrenheit);
        } else {
            oled_line(0, "LOW LIGHT LIMIT");
            snprintf(value, sizeof value, "%d%%", s->light_limit);
        }
        oled_line(1, value);
        oled_line(2, "BTN1 +   BTN2 -");
        oled_line(3, "BTN0 NEXT");
    }
    oled_flush();
}

int main(void)
{
    unsigned stage = BRINGUP_STAGE;
    struct monitor state = {.temp_limit = 2800, .light_limit = 25};
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("Room monitor stage %u\r\n", stage);
    write_outputs(0, 0);

    if (stage == 4 || stage == 5) {
        oled_init();
        if (stage == 4) {
            oled_line(0, "OLED TEST");
            oled_line(1, "ZYBO ROOM MONITOR");
            oled_line(3, "128 X 32");
            oled_flush();
        }
    }

    if (stage < 5) {
        for (;;) {
            int centi_c;
            unsigned light;
            char value[20];
            switch (stage) {
            case 1:
                write_outputs(HOT_LED | DARK_LED, Xil_In32(GPIO_IN) & 3U);
                delay_us(10000);
                continue;
            case 2:
                if (read_temperature(&centi_c)) {
                    format_temp(value, sizeof value, centi_c, false);
                    printf("TMP3 %s\r\n", value);
                } else {
                    printf("TMP3 ERROR: check wiring, pull-ups and address\r\n");
                }
                break;
            case 3:
                if (read_light(&light))
                    printf("ALS raw %u / 255\r\n", light);
                else
                    printf("ALS ERROR: conversion did not complete\r\n");
                break;
            default:
                break;
            }
            delay_us(1000000);
        }
    }

    uint64_t next_light = 0, next_temperature = 0;
    /* Discard the first frame in case the ADC was in shutdown. */
    unsigned initial_light;
    read_light(&initial_light);
    for (;;) {
        bool redraw = handle_buttons(&state);
        if (ticks() >= next_light) {
            next_light = after_us(250000);
            sample_light(&state);
        }
        if (ticks() >= next_temperature) {
            next_temperature = after_us(1000000);
            sample_temperature(&state);
            printf("TMP3 %s %d centi-C | ALS %s %u%%\r\n",
                   state.tmp_ok ? "OK" : "ERR", state.temperature,
                   state.als_ok ? "OK" : "ERR", state.light);
            redraw = true;
        }
        update_alerts(&state);
        if (redraw)
            show(&state);
        delay_us(5000);
    }
}
