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

enum uboot_probe_tx_outcome {
    UBOOT_PROBE_TX_COMPLETE,
    UBOOT_PROBE_TX_IO01_LOW,
    UBOOT_PROBE_TX_TARGET_PENDING,
    UBOOT_PROBE_TX_FAILED,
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
    char host_line[16];
    size_t target_length;
    size_t host_length;
    uint64_t armed_ms;
    uint64_t sweep_ms;
    uint64_t last_ctrlc_ms;
    uint64_t last_target_ms;
    unsigned ctrlc_count;
    unsigned ctrlc_sent;
    unsigned io01_low;
    unsigned target_pending;
    unsigned tx_errors;
    unsigned help_sent;
    unsigned io01_ctrlc_seen;
    unsigned io01_frame_mismatch;
    unsigned io01_capture_errors;
    unsigned io04_ctrlc_seen;
    unsigned io04_frame_mismatch;
    unsigned io04_capture_errors;
    /* Remain set after completion for the host's status report. */
    bool armed;
    bool marker_seen;
    bool target_discard;
    bool host_discard;
    bool completed_prompt;
};

/* True requests a host-only status report. It never schedules a target write. */
bool uboot_probe_receive_host(struct uboot_probe *probe, uint8_t byte, uint64_t now_ms);
void uboot_probe_receive_target(struct uboot_probe *probe, uint8_t byte, uint64_t now_ms);
enum uboot_probe_tx uboot_probe_next_tx(struct uboot_probe *probe, uint64_t now_ms);
/* Call once for each non-NO_TX result after handling it. */
void uboot_probe_record_tx(struct uboot_probe *probe, enum uboot_probe_tx kind,
                           enum uboot_probe_tx_outcome outcome);
void uboot_probe_stop(struct uboot_probe *probe);

#endif
