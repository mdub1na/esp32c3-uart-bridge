#include "uboot_probe.h"

#include <assert.h>
#include <stdio.h>

#define ARM "D9W:ARM-UBOOT\n"
#define STATUS "D9W:UBOOT-STATUS\n"
#define ENVIRONMENT "Loading Environment from MMC... OK"

static unsigned host(struct uboot_probe *probe, const char *line, uint64_t now_ms)
{
    unsigned reports = 0;
    for (size_t i = 0; line[i]; i++)
        reports += uboot_probe_receive_host(probe, (uint8_t)line[i], now_ms);
    return reports;
}

static void target(struct uboot_probe *probe, const char *line, uint64_t now_ms)
{
    for (size_t i = 0; line[i]; i++)
        uboot_probe_receive_target(probe, (uint8_t)line[i], now_ms);
}

static void test_exact_arm_and_fresh_line(void)
{
    struct uboot_probe probe = {0};
    target(&probe, ENVIRONMENT "\r\nfastboot# ", 0);
    assert(uboot_probe_next_tx(&probe, 1000) == UBOOT_PROBE_NO_TX);
    const char *const rejected[] = {
        "D9W:ARM-UBOOT \n", "D9W:ARM-UBOOT\r\n", "xD9W:ARM-UBOOT\n",
        "D9W:ARM\n-UBOOT\n", "help\n", "\x03\n",
    };
    for (size_t i = 0; i < sizeof(rejected) / sizeof(rejected[0]); i++) {
        host(&probe, rejected[i], 1001);
        assert(probe.phase == UBOOT_PROBE_IDLE);
    }

    target(&probe, "\r\nLoading Environment from ", 1002);
    host(&probe, "D9W:ARM-", 1003);
    host(&probe, "UBOOT\n", 1004);
    target(&probe, "MMC... OK\r\n", 1005);
    assert(uboot_probe_next_tx(&probe, 1005) == UBOOT_PROBE_NO_TX);

    target(&probe, "x" ENVIRONMENT "\n" ENVIRONMENT " x\n", 1006);
    assert(uboot_probe_next_tx(&probe, 1006) == UBOOT_PROBE_NO_TX);
    target(&probe, ENVIRONMENT "\r", 1007);
    assert(uboot_probe_next_tx(&probe, 1007) == UBOOT_PROBE_NO_TX);
    target(&probe, "\n", 1008);
    assert(uboot_probe_next_tx(&probe, 1008) == UBOOT_PROBE_TX_CTRLC);
    assert(uboot_probe_next_tx(&probe, 1008) == UBOOT_PROBE_NO_TX);
}

static void test_pacing_deadlines_and_one_arm(void)
{
    struct uboot_probe probe = {0};
    host(&probe, ARM, 10);
    target(&probe, ENVIRONMENT "\n", 100);
    unsigned transmitted = 0;
    for (uint64_t time = 100; time <= 2600; time++) {
        const enum uboot_probe_tx result = uboot_probe_next_tx(&probe, time);
        if (time < 2100 && (time - 100) % 20 == 0) {
            assert(result == UBOOT_PROBE_TX_CTRLC);
            transmitted++;
        } else {
            assert(result == UBOOT_PROBE_NO_TX);
        }
    }
    assert(transmitted == 100);
    assert(probe.phase == UBOOT_PROBE_DONE);
    host(&probe, ARM, 2700);
    target(&probe, ENVIRONMENT "\nfastboot# ", 2700);
    assert(uboot_probe_next_tx(&probe, 3000) == UBOOT_PROBE_NO_TX);

    probe = (struct uboot_probe){0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\n", 5);
    assert(uboot_probe_next_tx(&probe, 1805) == UBOOT_PROBE_TX_CTRLC);
    assert(uboot_probe_next_tx(&probe, 1805) == UBOOT_PROBE_NO_TX);
    assert(uboot_probe_next_tx(&probe, 1824) == UBOOT_PROBE_NO_TX);
    assert(uboot_probe_next_tx(&probe, 1825) == UBOOT_PROBE_TX_CTRLC);
    assert(uboot_probe_next_tx(&probe, 2005) == UBOOT_PROBE_NO_TX);

    probe = (struct uboot_probe){0};
    host(&probe, ARM, 100);
    host(&probe, ARM, 170000);
    assert(uboot_probe_next_tx(&probe, 180099) == UBOOT_PROBE_NO_TX);
    assert(probe.phase == UBOOT_PROBE_WAITING);
    target(&probe, ENVIRONMENT "\n", 180100);
    assert(uboot_probe_next_tx(&probe, 180100) == UBOOT_PROBE_NO_TX);
    assert(probe.phase == UBOOT_PROBE_DONE);

    probe = (struct uboot_probe){0};
    host(&probe, ARM, UINT64_MAX - 100);
    target(&probe, ENVIRONMENT "\n", UINT64_MAX - 10);
    assert(uboot_probe_next_tx(&probe, UINT64_MAX - 10) == UBOOT_PROBE_TX_CTRLC);
    assert(uboot_probe_next_tx(&probe, 8) == UBOOT_PROBE_NO_TX);
    assert(uboot_probe_next_tx(&probe, 9) == UBOOT_PROBE_TX_CTRLC);
}

static void test_whole_quiet_prompt_and_single_help(void)
{
    struct uboot_probe probe = {0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\r\n", 100);
    assert(uboot_probe_next_tx(&probe, 100) == UBOOT_PROBE_TX_CTRLC);
    target(&probe, "fast", 110);
    assert(uboot_probe_next_tx(&probe, 121) == UBOOT_PROBE_NO_TX);
    target(&probe, "boot#", 122);
    assert(uboot_probe_next_tx(&probe, 241) == UBOOT_PROBE_NO_TX);
    target(&probe, " ", 242);
    assert(uboot_probe_next_tx(&probe, 361) == UBOOT_PROBE_NO_TX);
    assert(uboot_probe_next_tx(&probe, 362) == UBOOT_PROBE_TX_HELP);
    assert(uboot_probe_next_tx(&probe, 362) == UBOOT_PROBE_NO_TX);
    target(&probe, "\r\nfastboot# ", 363);
    assert(uboot_probe_next_tx(&probe, 600) == UBOOT_PROBE_NO_TX);

    probe = (struct uboot_probe){0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\r\nfastboot#\r\n", 100);
    assert(uboot_probe_next_tx(&probe, 219) == UBOOT_PROBE_NO_TX);
    assert(uboot_probe_next_tx(&probe, 220) == UBOOT_PROBE_TX_HELP);
}

static void test_lookalikes_and_tail(void)
{
    const char *const false_prompts[] = {
        "xfastboot#", " fastboot#", "fastboot#  ", "fastboot#\t", "fastboot#help",
        "XXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXfastboot# ",
    };
    for (size_t i = 0; i < sizeof(false_prompts) / sizeof(false_prompts[0]); i++) {
        struct uboot_probe probe = {0};
        host(&probe, ARM, 0);
        target(&probe, ENVIRONMENT "\n", 100);
        target(&probe, false_prompts[i], 120);
        assert(uboot_probe_next_tx(&probe, 250) == UBOOT_PROBE_TX_CTRLC);
    }

    struct uboot_probe probe = {0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\r\nfastboot#", 100);
    assert(uboot_probe_next_tx(&probe, 219) == UBOOT_PROBE_NO_TX);
    target(&probe, " junk\n", 219);
    assert(uboot_probe_next_tx(&probe, 220) == UBOOT_PROBE_TX_CTRLC);

    probe = (struct uboot_probe){0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\n", 100);
    assert(uboot_probe_next_tx(&probe, 2100) == UBOOT_PROBE_NO_TX);
    target(&probe, "fastboot# ", 2400);
    assert(uboot_probe_next_tx(&probe, 2519) == UBOOT_PROBE_NO_TX);
    assert(uboot_probe_next_tx(&probe, 2520) == UBOOT_PROBE_TX_HELP);

    probe = (struct uboot_probe){0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\n", 100);
    target(&probe, "fastboot# ", 2600);
    assert(uboot_probe_next_tx(&probe, 2720) == UBOOT_PROBE_NO_TX);
}

static void test_linux_and_explicit_stop(void)
{
    const char *const handoffs[] = {
        "Uncompressing Linux...[interleaved diagnostic]",
        "Starting kernel",
        " done, booting the kernel.",
    };
    for (size_t i = 0; i < sizeof(handoffs) / sizeof(handoffs[0]); i++) {
        struct uboot_probe probe = {0};
        host(&probe, ARM, 0);
        target(&probe, ENVIRONMENT "\n", 100);
        assert(uboot_probe_next_tx(&probe, 100) == UBOOT_PROBE_TX_CTRLC);
        target(&probe, handoffs[i], 121);
        assert(uboot_probe_next_tx(&probe, 122) == UBOOT_PROBE_NO_TX);
        assert(probe.phase == UBOOT_PROBE_DONE);
        target(&probe, "\r\nfastboot# ", 123);
        assert(uboot_probe_next_tx(&probe, 1000) == UBOOT_PROBE_NO_TX);
    }

    struct uboot_probe probe = {0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\r\nfastboot# ", 100);
    uboot_probe_stop(&probe);
    assert(uboot_probe_next_tx(&probe, 500) == UBOOT_PROBE_NO_TX);
    host(&probe, ARM, 1000);
    target(&probe, ENVIRONMENT "\n", 1000);
    assert(uboot_probe_next_tx(&probe, 1100) == UBOOT_PROBE_NO_TX);
}

static void test_exact_host_only_status(void)
{
    const char *const rejected[] = {
        "D9W:UBOOT-STATUS \n", "D9W:UBOOT-STATUS\r\n", "xD9W:UBOOT-STATUS\n",
        "D9W:UBOOT-STAT\nUS\n", "d9w:UBOOT-STATUS\n",
        "abcdefghijklmnopqrstuvwxyz0123456789D9W:UBOOT-STATUS\n",
    };
    struct uboot_probe probe = {0};
    for (size_t i = 0; i < sizeof(rejected) / sizeof(rejected[0]); i++)
        assert(host(&probe, rejected[i], 100) == 0);
    assert(host(&probe, "D9W:UBOOT-", 101) == 0);
    assert(host(&probe, "STATUS", 102) == 0);
    assert(host(&probe, "\n", 103) == 1);
    assert(host(&probe, STATUS STATUS, 104) == 2);
    assert(probe.phase == UBOOT_PROBE_IDLE && !probe.armed && !probe.marker_seen);
    target(&probe, ENVIRONMENT "\r\nfastboot# ", 105);
    assert(uboot_probe_next_tx(&probe, 225) == UBOOT_PROBE_NO_TX);

    target(&probe, "\r\n", 226);
    assert(host(&probe, ARM, 227) == 0);
    assert(probe.phase == UBOOT_PROBE_WAITING && probe.armed && !probe.marker_seen);
    assert(host(&probe, STATUS, 228) == 1);
    assert(host(&probe, ARM, 229) == 0);
    assert(probe.armed_ms == 227);

    target(&probe, ENVIRONMENT "\n", 230);
    assert(probe.phase == UBOOT_PROBE_SWEEP && probe.marker_seen);
    assert(host(&probe, STATUS, 231) == 0);
    assert(uboot_probe_next_tx(&probe, 231) == UBOOT_PROBE_TX_CTRLC);
    target(&probe, "fastboot#\r\n", 232);
    assert(probe.phase == UBOOT_PROBE_TAIL);
    assert(host(&probe, STATUS, 233) == 0);
    assert(uboot_probe_next_tx(&probe, 351) == UBOOT_PROBE_NO_TX);
    assert(uboot_probe_next_tx(&probe, 352) == UBOOT_PROBE_TX_HELP);
    assert(host(&probe, STATUS STATUS, 353) == 2);
    assert(probe.phase == UBOOT_PROBE_DONE && probe.armed && probe.marker_seen);
    assert(host(&probe, ARM, 354) == 0);
    assert(probe.armed_ms == 227);
    assert(uboot_probe_next_tx(&probe, 355) == UBOOT_PROBE_NO_TX);
}

static void test_status_does_not_span_sweep(void)
{
    struct uboot_probe probe = {0};
    host(&probe, ARM, 100);
    assert(host(&probe, "D9W:UBOOT-STATUS", 101) == 0);
    target(&probe, ENVIRONMENT "\r\n", 102);
    target(&probe, "Starting kernel", 103);
    assert(host(&probe, "\n", 104) == 0);
    assert(host(&probe, STATUS, 105) == 1);

    probe = (struct uboot_probe){0};
    host(&probe, ARM, 100);
    target(&probe, ENVIRONMENT "\r\n", 101);
    assert(host(&probe, "D9W:", 102) == 0);
    assert(host(&probe, "UBOOT-STATUS\n", 3000) == 0);
    assert(host(&probe, STATUS, 3001) == 1);
    assert(probe.phase == UBOOT_PROBE_DONE);
}

static void test_transmit_outcomes(void)
{
    struct uboot_probe probe = {0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\n", 100);
    enum uboot_probe_tx kind = uboot_probe_next_tx(&probe, 100);
    assert(kind == UBOOT_PROBE_TX_CTRLC);
    uboot_probe_record_tx(&probe, kind, UBOOT_PROBE_TX_TARGET_PENDING);
    assert(probe.phase == UBOOT_PROBE_SWEEP && probe.target_pending == 1);
    assert(probe.ctrlc_count == 1 && probe.ctrlc_sent == 0);
    kind = uboot_probe_next_tx(&probe, 120);
    assert(kind == UBOOT_PROBE_TX_CTRLC);
    uboot_probe_record_tx(&probe, kind, UBOOT_PROBE_TX_COMPLETE);
    assert(probe.ctrlc_count == 2 && probe.ctrlc_sent == 1);

    target(&probe, "fastboot# ", 121);
    kind = uboot_probe_next_tx(&probe, 241);
    assert(kind == UBOOT_PROBE_TX_HELP && probe.help_sent == 0);
    uboot_probe_record_tx(&probe, kind, UBOOT_PROBE_TX_COMPLETE);
    assert(probe.phase == UBOOT_PROBE_DONE && probe.help_sent == 1);
    assert(probe.io01_low == 0 && probe.tx_errors == 0);
    assert(uboot_probe_next_tx(&probe, 260) == UBOOT_PROBE_NO_TX);

    probe = (struct uboot_probe){0};
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\n", 100);
    kind = uboot_probe_next_tx(&probe, 100);
    assert(kind == UBOOT_PROBE_TX_CTRLC);
    uboot_probe_record_tx(&probe, kind, UBOOT_PROBE_TX_IO01_LOW);
    assert(probe.phase == UBOOT_PROBE_DONE && probe.io01_low == 1);
    assert(probe.ctrlc_sent == 0 && probe.help_sent == 0 && probe.tx_errors == 0);
    assert(uboot_probe_next_tx(&probe, 120) == UBOOT_PROBE_NO_TX);

    probe = (struct uboot_probe){0};
    uboot_probe_record_tx(&probe, UBOOT_PROBE_NO_TX, UBOOT_PROBE_TX_FAILED);
    assert(probe.tx_errors == 0 && probe.phase == UBOOT_PROBE_IDLE);
    host(&probe, ARM, 0);
    target(&probe, ENVIRONMENT "\n", 100);
    kind = uboot_probe_next_tx(&probe, 100);
    assert(kind == UBOOT_PROBE_TX_CTRLC);
    uboot_probe_record_tx(&probe, kind, UBOOT_PROBE_TX_FAILED);
    assert(probe.phase == UBOOT_PROBE_DONE && probe.tx_errors == 1);
    assert(probe.ctrlc_sent == 0 && probe.help_sent == 0 && probe.io01_low == 0);
    assert(uboot_probe_next_tx(&probe, 120) == UBOOT_PROBE_NO_TX);
}

int main(void)
{
    test_exact_arm_and_fresh_line();
    test_pacing_deadlines_and_one_arm();
    test_whole_quiet_prompt_and_single_help();
    test_lookalikes_and_tail();
    test_linux_and_explicit_stop();
    test_exact_host_only_status();
    test_status_does_not_span_sweep();
    test_transmit_outcomes();
    puts("U-Boot diagnostic probe tests passed");
    return 0;
}
