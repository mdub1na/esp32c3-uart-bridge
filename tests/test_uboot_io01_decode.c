#include "uboot_io01_decode.h"

#include <assert.h>
#include <stdio.h>

#define LOW(ticks) {ticks, false}
#define HIGH(ticks) {ticks, true}
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

static void check_clean_and_split_runs(void)
{
    static const struct uboot_io01_run clean[] = {LOW(17), HIGH(35), LOW(104), HIGH(17)};
    assert(uboot_io01_decode_ctrlc(clean, COUNT(clean), 0));

    static const struct uboot_io01_run split[] = {
        HIGH(UINT16_MAX), HIGH(UINT16_MAX), LOW(9), LOW(9), HIGH(10), HIGH(24),
        LOW(66), LOW(39), HIGH(17), HIGH(500), LOW(0), HIGH(0),
    };
    assert(uboot_io01_decode_ctrlc(split, COUNT(split), 0));
}

static void check_jitter_boundaries(void)
{
    struct uboot_io01_run runs[] = {LOW(14), HIGH(31), LOW(100), HIGH(17)};
    assert(uboot_io01_decode_ctrlc(runs, COUNT(runs), 0));
    runs[0].ticks = 21;
    runs[1].ticks = 39;
    runs[2].ticks = 108;
    assert(uboot_io01_decode_ctrlc(runs, COUNT(runs), 0));

    static const uint16_t outside[][2] = {{13, 22}, {30, 40}, {99, 109}};
    for (size_t run = 0; run < COUNT(outside); run++) {
        const uint16_t original = runs[run].ticks;
        for (size_t end = 0; end < COUNT(outside[run]); end++) {
            runs[run].ticks = outside[run][end];
            assert(!uboot_io01_decode_ctrlc(runs, COUNT(runs), 0));
        }
        runs[run].ticks = original;
    }

    runs[3].ticks = 16;
    assert(!uboot_io01_decode_ctrlc(runs, COUNT(runs), 0));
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

    assert(!uboot_io01_decode_ctrlc(NULL, 4, 0));
    assert(!uboot_io01_decode_ctrlc(stuck_high, 0, 0));
    assert(!uboot_io01_decode_ctrlc(wrong_byte, COUNT(wrong_byte), 0));
    assert(!uboot_io01_decode_ctrlc(stuck_high, COUNT(stuck_high), 0));
    assert(!uboot_io01_decode_ctrlc(stuck_low, COUNT(stuck_low), 0));
    assert(!uboot_io01_decode_ctrlc(no_stop, COUNT(no_stop), 0));
    assert(!uboot_io01_decode_ctrlc(data_after_zero, COUNT(data_after_zero), 0));
    assert(!uboot_io01_decode_ctrlc(extra_pulse, COUNT(extra_pulse), 0));
    assert(!uboot_io01_decode_ctrlc(middle_glitch, COUNT(middle_glitch), 0));
    assert(!uboot_io01_decode_ctrlc(inverted, COUNT(inverted), 0));
}

static void check_rmt_idle_terminator(void)
{
    static const struct uboot_io01_run recorded[] = {LOW(18), HIGH(34), LOW(105), HIGH(0)};
    static const struct uboot_io01_run padded[] = {HIGH(21), LOW(18), HIGH(34), LOW(105), HIGH(0), LOW(0)};
    static const struct uboot_io01_run low_terminator[] = {LOW(18), HIGH(34), LOW(105), LOW(0), HIGH(0)};
    static const struct uboot_io01_run pulse_after_terminator[] = {
        LOW(18), HIGH(34), LOW(105), HIGH(0), LOW(1), HIGH(500),
    };

    assert(uboot_io01_decode_ctrlc(recorded, COUNT(recorded), 500));
    assert(uboot_io01_decode_ctrlc(padded, COUNT(padded), 500));
    assert(!uboot_io01_decode_ctrlc(recorded, COUNT(recorded), 0));
    assert(!uboot_io01_decode_ctrlc(recorded, COUNT(recorded), 16));
    assert(!uboot_io01_decode_ctrlc(low_terminator, COUNT(low_terminator), 500));
    assert(!uboot_io01_decode_ctrlc(pulse_after_terminator, COUNT(pulse_after_terminator), 500));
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
        assert(uboot_io01_decode_ctrlc(runs, used, 0) == (byte == 0x03));
        runs[used - 1].ticks = 0;
        assert(uboot_io01_decode_ctrlc(runs, used, 500) == (byte == 0x03));
    }
}

int main(void)
{
    check_clean_and_split_runs();
    check_jitter_boundaries();
    check_invalid_shapes();
    check_rmt_idle_terminator();
    check_all_uart_bytes();
    puts("U-Boot IO01 waveform decoder tests passed");
    return 0;
}
