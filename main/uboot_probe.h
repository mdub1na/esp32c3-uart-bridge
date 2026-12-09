#ifndef UBOOT_PROBE_H
#define UBOOT_PROBE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum uboot_probe_tx {
    UBOOT_PROBE_NO_TX,
    UBOOT_PROBE_TX_CTRLC,
    UBOOT_PROBE_TX_HELP,
};

enum uboot_probe_phase {
    UBOOT_PROBE_IDLE,
    UBOOT_PROBE_WAITING,
    UBOOT_PROBE_SWEEP,
    UBOOT_PROBE_TAIL,
    UBOOT_PROBE_DONE,
};

/* Zero-initialize once at bridge boot. Only one valid arm can be consumed. */
struct uboot_probe {
    enum uboot_probe_phase phase;
    char target_line[40];
    size_t target_length;
    size_t host_matched;
    uint64_t armed_ms;
    uint64_t sweep_ms;
    uint64_t last_ctrlc_ms;
    uint64_t last_target_ms;
    unsigned ctrlc_count;
    bool target_discard;
    bool host_discard;
    bool completed_prompt;
};

void uboot_probe_receive_host(struct uboot_probe *probe, uint8_t byte, uint64_t now_ms);
void uboot_probe_receive_target(struct uboot_probe *probe, uint8_t byte, uint64_t now_ms);
enum uboot_probe_tx uboot_probe_next_tx(struct uboot_probe *probe, uint64_t now_ms);
void uboot_probe_stop(struct uboot_probe *probe);

#endif
