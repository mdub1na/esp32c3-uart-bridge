#ifndef UBOOT_IO01_MONITOR_H
#define UBOOT_IO01_MONITOR_H

#include <stdbool.h>

enum uboot_io01_sample {
    UBOOT_IO01_CTRL_C,
    UBOOT_IO01_MISMATCH,
    UBOOT_IO01_CAPTURE_ERROR,
};

/* IO01 is already configured as an input by the bridge. */
void uboot_io01_monitor_init(void);
bool uboot_io01_monitor_start(void);
enum uboot_io01_sample uboot_io01_monitor_finish(void);

#endif
