#include "uboot_probe.h"

#include <string.h>

#define ARM_MS UINT64_C(180000)
#define SWEEP_MS UINT64_C(2000)
#define TAIL_MS UINT64_C(500)
#define CTRLC_INTERVAL_MS UINT64_C(20)
#define PROMPT_QUIET_MS UINT64_C(120)
#define CTRLC_LIMIT 100

static const char host_arm[] = "D9W:ARM-UBOOT";
static const char boot_environment[] = "Loading Environment from MMC... OK";
static const char prompt[] = "fastboot#";

void uboot_probe_stop(struct uboot_probe *probe)
{
    probe->phase = UBOOT_PROBE_DONE;
}

static void advance(struct uboot_probe *probe, uint64_t now_ms)
{
    if (probe->phase == UBOOT_PROBE_IDLE || probe->phase == UBOOT_PROBE_DONE)
        return;
    if (now_ms - probe->armed_ms >= ARM_MS) {
        uboot_probe_stop(probe);
        return;
    }

    const uint64_t elapsed = now_ms - probe->sweep_ms;
    if (probe->phase == UBOOT_PROBE_SWEEP &&
        (elapsed >= SWEEP_MS || probe->ctrlc_count >= CTRLC_LIMIT))
        probe->phase = UBOOT_PROBE_TAIL;
    if (probe->phase == UBOOT_PROBE_TAIL && elapsed >= SWEEP_MS + TAIL_MS)
        uboot_probe_stop(probe);
}

static bool is_prompt(const char *line, size_t length)
{
    const size_t prompt_length = sizeof(prompt) - 1;
    if (length == prompt_length + 1 && line[prompt_length] == ' ')
        length--;
    return length == prompt_length && !memcmp(line, prompt, length);
}

static size_t target_length(const struct uboot_probe *probe)
{
    const size_t length = probe->target_length;
    return length && probe->target_line[length - 1] == '\r' ? length - 1 : length;
}

static bool starts_with(const char *line, size_t length, const char *prefix)
{
    const size_t prefix_length = strlen(prefix);
    return length >= prefix_length && !memcmp(line, prefix, prefix_length);
}

void uboot_probe_receive_host(struct uboot_probe *probe, uint8_t byte, uint64_t now_ms)
{
    if (probe->phase != UBOOT_PROBE_IDLE)
        return;

    if (byte == '\n') {
        if (!probe->host_discard && probe->host_matched == sizeof(host_arm) - 1) {
            probe->phase = UBOOT_PROBE_WAITING;
            probe->armed_ms = now_ms;
            /* A target line begun before arming cannot start a sweep. */
            if (probe->target_length)
                probe->target_discard = true;
        }
        probe->host_matched = 0;
        probe->host_discard = false;
        return;
    }
    if (probe->host_discard)
        return;
    if (probe->host_matched == sizeof(host_arm) - 1 || byte != host_arm[probe->host_matched])
        probe->host_discard = true;
    else
        probe->host_matched++;
}

void uboot_probe_receive_target(struct uboot_probe *probe, uint8_t byte, uint64_t now_ms)
{
    advance(probe, now_ms);
    if (probe->phase == UBOOT_PROBE_DONE)
        return;

    probe->last_target_ms = now_ms;
    probe->completed_prompt = false;
    if (byte == '\n') {
        const size_t length = target_length(probe);
        if (!probe->target_discard) {
            if (probe->phase == UBOOT_PROBE_WAITING &&
                length == sizeof(boot_environment) - 1 &&
                !memcmp(probe->target_line, boot_environment, length)) {
                probe->phase = UBOOT_PROBE_SWEEP;
                probe->sweep_ms = now_ms;
            } else if ((probe->phase == UBOOT_PROBE_SWEEP || probe->phase == UBOOT_PROBE_TAIL) &&
                       is_prompt(probe->target_line, length)) {
                probe->phase = UBOOT_PROBE_TAIL;
                probe->completed_prompt = true;
            }
        }
        probe->target_length = 0;
        probe->target_discard = false;
        return;
    }
    if (probe->target_discard)
        return;
    if (probe->target_length == sizeof(probe->target_line)) {
        probe->target_discard = true;
        return;
    }
    probe->target_line[probe->target_length++] = (char)byte;

    const char *line = probe->target_line;
    const size_t length = probe->target_length;
    if (probe->phase != UBOOT_PROBE_IDLE &&
        (starts_with(line, length, "Uncompressing Linux...") ||
         starts_with(line, length, "Starting kernel") ||
         starts_with(line, length, " done, booting the kernel.")))
        uboot_probe_stop(probe);
}

enum uboot_probe_tx uboot_probe_next_tx(struct uboot_probe *probe, uint64_t now_ms)
{
    advance(probe, now_ms);
    if (probe->phase != UBOOT_PROBE_SWEEP && probe->phase != UBOOT_PROBE_TAIL)
        return UBOOT_PROBE_NO_TX;

    const size_t length = target_length(probe);
    if (probe->completed_prompt || (!probe->target_discard && is_prompt(probe->target_line, length))) {
        if (now_ms - probe->last_target_ms < PROMPT_QUIET_MS)
            return UBOOT_PROBE_NO_TX;
        uboot_probe_stop(probe);
        return UBOOT_PROBE_TX_HELP;
    }

    /* Avoid transmitting while a prompt is still arriving in pieces. */
    if (!probe->target_discard && length > 0 && length < sizeof(prompt) - 1 &&
        !memcmp(probe->target_line, prompt, length))
        return UBOOT_PROBE_NO_TX;
    if (probe->phase != UBOOT_PROBE_SWEEP ||
        (probe->ctrlc_count && now_ms - probe->last_ctrlc_ms < CTRLC_INTERVAL_MS))
        return UBOOT_PROBE_NO_TX;

    probe->last_ctrlc_ms = now_ms;
    probe->ctrlc_count++;
    return UBOOT_PROBE_TX_CTRLC;
}
