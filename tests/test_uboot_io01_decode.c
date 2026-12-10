#include "uboot_io01_decode.h"

#include <assert.h>
#include <stdio.h>

#define LOW(ticks) {ticks, false}
#define HIGH(ticks) {ticks, true}
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static void check_clean_and_split_runs(void)
{
    static const struct uboot_io01_run clean[] = {LOW(17), HIGH(35), LOW(104), HIGH(17)};
    assert(uboot_io01_decode_ctrlc(clean, COUNT(clean)));

    static const struct uboot_io01_run split[] = {
        HIGH(UINT16_MAX), HIGH(UINT16_MAX), LOW(9), LOW(9), HIGH(10), HIGH(24),
        LOW(66), LOW(39), HIGH(17), HIGH(500), LOW(0), HIGH(0),
    };
    assert(uboot_io01_decode_ctrlc(split, COUNT(split)));
}

static void check_jitter_boundaries(void)
{
    struct uboot_io01_run runs[] = {LOW(14), HIGH(31), LOW(100), HIGH(17)};
    assert(uboot_io01_decode_ctrlc(runs, COUNT(runs)));
    runs[0].ticks = 21;
    runs[1].ticks = 39;
    runs[2].ticks = 108;
    assert(uboot_io01_decode_ctrlc(runs, COUNT(runs)));

    static const uint16_t outside[][2] = {{13, 22}, {30, 40}, {99, 109}};
    for (size_t run = 0; run < COUNT(outside); run++) {
        const uint16_t original = runs[run].ticks;
        for (size_t end = 0; end < COUNT(outside[run]); end++) {
            runs[run].ticks = outside[run][end];
            assert(!uboot_io01_decode_ctrlc(runs, COUNT(runs)));
        }
        runs[run].ticks = original;
    }

    runs[3].ticks = 16;
    assert(!uboot_io01_decode_ctrlc(runs, COUNT(runs)));
}

static void check_invalid_shapes(void)
{
    static const struct uboot_io01_run wrong_byte[] = {LOW(35), HIGH(17), LOW(104), HIGH(17)};
    static const struct uboot_io01_run stuck_high[] = {HIGH(999)};
    static const struct uboot_io01_run stuck_low[] = {LOW(999)};
    static const struct uboot_io01_run no_stop[] = {LOW(17), HIGH(35), LOW(104), HIGH(0)};
    static const struct uboot_io01_run data_after_zero[] = {LOW(17), HIGH(35), LOW(0), LOW(104), HIGH(17)};
    static const struct uboot_io01_run extra_pulse[] = {
        LOW(17), HIGH(35), LOW(104), HIGH(17), LOW(1), HIGH(200),
    };
    static const struct uboot_io01_run middle_glitch[] = {
        LOW(17), HIGH(35), LOW(52), HIGH(1), LOW(52), HIGH(17),
    };
    static const struct uboot_io01_run inverted[] = {HIGH(17), LOW(35), HIGH(104), LOW(17)};

    assert(!uboot_io01_decode_ctrlc(NULL, 4));
    assert(!uboot_io01_decode_ctrlc(stuck_high, 0));
    assert(!uboot_io01_decode_ctrlc(wrong_byte, COUNT(wrong_byte)));
    assert(!uboot_io01_decode_ctrlc(stuck_high, COUNT(stuck_high)));
    assert(!uboot_io01_decode_ctrlc(stuck_low, COUNT(stuck_low)));
    assert(!uboot_io01_decode_ctrlc(no_stop, COUNT(no_stop)));
    assert(!uboot_io01_decode_ctrlc(data_after_zero, COUNT(data_after_zero)));
    assert(!uboot_io01_decode_ctrlc(extra_pulse, COUNT(extra_pulse)));
    assert(!uboot_io01_decode_ctrlc(middle_glitch, COUNT(middle_glitch)));
    assert(!uboot_io01_decode_ctrlc(inverted, COUNT(inverted)));
}

static void check_all_uart_bytes(void)
{
    for (unsigned byte = 0; byte <= UINT8_MAX; byte++) {
        const unsigned frame = (1U << 9) | (byte << 1);
        struct uboot_io01_run runs[10];
        size_t used = 0;
        for (unsigned bit = 0; bit < 10; bit++) {
            const bool high = (frame & (1U << bit)) != 0;
            const uint16_t ticks = bit % 3 == 0 ? 18 : 17;
            if (used && runs[used - 1].high == high)
                runs[used - 1].ticks += ticks;
            else
                runs[used++] = (struct uboot_io01_run){.ticks = ticks, .high = high};
        }
        assert(uboot_io01_decode_ctrlc(runs, used) == (byte == 0x03));
    }
}

int main(void)
{
    check_clean_and_split_runs();
    check_jitter_boundaries();
    check_invalid_shapes();
    check_all_uart_bytes();
    puts("U-Boot IO01 waveform decoder tests passed");
    return 0;
}
