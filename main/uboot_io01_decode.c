#include "uboot_io01_decode.h"

enum {
    UART_BAUD = 115200,
    TIMING_SCALE = 4,
    MAX_RUNS = 5,
};

struct measured_run {
    uint32_t ticks;
    bool high;
};

static bool matches_width(uint32_t ticks, unsigned bits)
{
    /* Compare in quarter-bit units without rounding the nominal bit length. */
    const uint64_t measured = (uint64_t)ticks * UART_BAUD * TIMING_SCALE;
    const uint64_t nominal = (uint64_t)bits * UBOOT_IO01_SAMPLE_HZ * TIMING_SCALE;
    return measured + UBOOT_IO01_SAMPLE_HZ >= nominal &&
           measured <= nominal + UBOOT_IO01_SAMPLE_HZ;
}

bool uboot_io01_decode_ctrlc(const struct uboot_io01_run *runs, size_t count, uint16_t idle_high_ticks)
{
    if (!runs)
        return false;

    struct measured_run measured[MAX_RUNS];
    size_t length = 0;
    bool ended = false;
    for (size_t i = 0; i < count; i++) {
        struct uboot_io01_run run = runs[i];
        if (!run.ticks) {
            if (!ended && run.high && length && !measured[length - 1].high)
                run.ticks = idle_high_ticks;
            ended = true;
            if (!run.ticks)
                continue;
        } else if (ended) {
            return false;
        }

        if (length && measured[length - 1].high == run.high) {
            struct measured_run *previous = &measured[length - 1];
            if (previous->ticks > UINT32_MAX - run.ticks)
                return false;
            previous->ticks += run.ticks;
        } else {
            if (length == MAX_RUNS)
                return false;
            measured[length++] = (struct measured_run){.ticks = run.ticks, .high = run.high};
        }
    }

    if (!length)
        return false;
    const size_t start = measured[0].high ? 1 : 0;
    if (length != start + 4)
        return false;

    /* Alternating runs: start low, two high bits, six low bits, stop high. */
    return matches_width(measured[start].ticks, 1) &&
           matches_width(measured[start + 1].ticks, 2) &&
           matches_width(measured[start + 2].ticks, 6) &&
           measured[start + 3].ticks >= UBOOT_IO01_SAMPLE_HZ / UART_BAUD;
}
