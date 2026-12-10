#ifndef UBOOT_IO01_DECODE_H
#define UBOOT_IO01_DECODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UBOOT_IO01_SAMPLE_HZ 2000000U

struct uboot_io01_run {
    uint16_t ticks;
    bool high;
};

/*
 * Recognize one 115200 8N1 Ctrl+C on an idle-high line. Input runs are in
 * capture order. Adjacent runs at the same level may be split. A leading
 * high run and terminal zero-length padding are optional. A full stop bit
 * must be present in the measured runs. No nonzero pulse is discarded.
 */
bool uboot_io01_decode_ctrlc(const struct uboot_io01_run *runs, size_t count);

#endif
