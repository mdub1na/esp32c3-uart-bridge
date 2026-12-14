#ifndef UBOOT_IO01_MONITOR_H
#define UBOOT_IO01_MONITOR_H

enum uboot_io01_sample {
    UBOOT_IO01_CTRL_C,
    UBOOT_IO01_MISMATCH,
    UBOOT_IO01_CAPTURE_ERROR,
};

struct uboot_pad_samples {
    enum uboot_io01_sample io01;
    enum uboot_io01_sample io04;
};

/* IO01 is configured by the bridge. IO04 is configured as a sense-only input. */
void uboot_io01_monitor_init(void);
void uboot_io01_monitor_start(void);
struct uboot_pad_samples uboot_io01_monitor_finish(void);

#endif
