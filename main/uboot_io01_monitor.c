#include "uboot_io01_monitor.h"

#include "driver/gpio.h"
#include "driver/rmt_rx.h"
#include "esp_attr.h"
#include "esp_private/rmt.h"
#include "esp_rom_gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "soc/rmt_periph.h"
#include "uboot_io01_decode.h"

#define MONITORED_PIN GPIO_NUM_1
#define RMT_SETUP_PIN GPIO_NUM_0
#define RX_CHANNEL_OFFSET (SOC_RMT_CHANNELS_PER_GROUP - SOC_RMT_TX_CANDIDATES_PER_GROUP)
#define CAPTURE_SYMBOLS 16
#define CAPTURE_TIMEOUT_MS 2
#define CAPTURE_IDLE_NS 250000U
#define CAPTURE_IDLE_TICKS (CAPTURE_IDLE_NS / (1000000000U / UBOOT_IO01_SAMPLE_HZ))

_Static_assert(SOC_RMT_GROUPS == 1, "The monitor uses the ESP32-C3 RMT group");

static rmt_channel_handle_t s_channel;
static QueueHandle_t s_complete;
static rmt_symbol_word_t s_symbols[CAPTURE_SYMBOLS];
static bool s_ready;
static bool s_capturing;

static bool IRAM_ATTR capture_done(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *event,
                                  void *queue)
{
    (void)channel;
    if (!event->flags.is_last || event->received_symbols != s_symbols)
        return false;

    BaseType_t woken = pdFALSE;
    xQueueOverwriteFromISR((QueueHandle_t)queue, &event->num_symbols, &woken);
    return woken == pdTRUE;
}

void uboot_io01_monitor_init(void)
{
    if (s_channel)
        return;
    s_complete = xQueueCreate(1, sizeof(size_t));
    if (!s_complete)
        return;

    /* The driver adds a pull-up to its setup pin. Attach its input matrix to
     * IO01 separately so the monitor never changes IO01's pad configuration. */
    const rmt_rx_channel_config_t channel_config = {
        .gpio_num = RMT_SETUP_PIN,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = UBOOT_IO01_SAMPLE_HZ,
        .mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL,
        .flags.io_loop_back = false,
    };
    const esp_err_t created = rmt_new_rx_channel(&channel_config, &s_channel);
    const esp_err_t floated = gpio_set_pull_mode(RMT_SETUP_PIN, GPIO_FLOATING);
    if (created != ESP_OK || floated != ESP_OK)
        goto failed;

    int channel_id;
    uint32_t resolution_hz;
    if (rmt_get_channel_id(s_channel, &channel_id) != ESP_OK ||
        channel_id < 0 || channel_id >= (int)SOC_RMT_RX_CANDIDATES_PER_GROUP ||
        rmt_get_channel_resolution(s_channel, &resolution_hz) != ESP_OK ||
        resolution_hz != UBOOT_IO01_SAMPLE_HZ)
        goto failed;

    const int input_signal = rmt_periph_signals.groups[0].channels[channel_id + RX_CHANNEL_OFFSET].rx_sig;
    if (input_signal < 0)
        goto failed;
    esp_rom_gpio_connect_in_signal(MONITORED_PIN, input_signal, false);

    const rmt_rx_event_callbacks_t callbacks = { .on_recv_done = capture_done };
    if (rmt_rx_register_event_callbacks(s_channel, &callbacks, s_complete) != ESP_OK ||
        rmt_enable(s_channel) != ESP_OK)
        goto failed;

    s_ready = true;
    return;

failed:
    if (s_channel) {
        (void)rmt_del_channel(s_channel);
        s_channel = NULL;
    }
    vQueueDelete(s_complete);
    s_complete = NULL;
}

static void reset_receiver(void)
{
    s_ready = false;
    if (rmt_disable(s_channel) != ESP_OK)
        return;
    /* Drop any completion that raced the timeout before re-enabling RX. */
    xQueueReset(s_complete);
    s_ready = rmt_enable(s_channel) == ESP_OK;
}

bool uboot_io01_monitor_start(void)
{
    if (!s_ready || s_capturing)
        return false;

    const rmt_receive_config_t capture_config = {
        .signal_range_min_ns = 1000,
        .signal_range_max_ns = CAPTURE_IDLE_NS,
    };
    if (rmt_receive(s_channel, s_symbols, sizeof(s_symbols), &capture_config) != ESP_OK) {
        reset_receiver();
        return false;
    }
    s_capturing = true;
    return true;
}

enum uboot_io01_sample uboot_io01_monitor_finish(void)
{
    if (!s_capturing)
        return UBOOT_IO01_CAPTURE_ERROR;
    s_capturing = false;

    size_t count;
    if (xQueueReceive(s_complete, &count, pdMS_TO_TICKS(CAPTURE_TIMEOUT_MS)) != pdTRUE) {
        reset_receiver();
        return UBOOT_IO01_CAPTURE_ERROR;
    }
    if (!count || count >= CAPTURE_SYMBOLS)
        return UBOOT_IO01_CAPTURE_ERROR;

    struct uboot_io01_run runs[CAPTURE_SYMBOLS * 2];
    for (size_t i = 0; i < count; i++) {
        runs[2 * i] = (struct uboot_io01_run){ .ticks = s_symbols[i].duration0, .high = s_symbols[i].level0 };
        runs[2 * i + 1] = (struct uboot_io01_run){ .ticks = s_symbols[i].duration1, .high = s_symbols[i].level1 };
    }
    /* A short completed C3 capture ends at the idle threshold. Its final
     * run can carry the level with zero duration. Confirm that IO01 is high
     * before crediting that terminator with the configured idle interval. */
    const uint16_t idle_high_ticks = gpio_get_level(MONITORED_PIN) ? CAPTURE_IDLE_TICKS : 0;
    return uboot_io01_decode_ctrlc(runs, 2 * count, idle_high_ticks) ? UBOOT_IO01_CTRL_C : UBOOT_IO01_MISMATCH;
}
