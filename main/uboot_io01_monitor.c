#include "uboot_io01_monitor.h"

#include "driver/gpio.h"
#include "driver/rmt_rx.h"
#include "esp_attr.h"
#include "esp_private/rmt.h"
#include "esp_rom_gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "soc/rmt_periph.h"
#include "uboot_io01_decode.h"

#define RMT_SETUP_PIN GPIO_NUM_0
#define RX_CHANNEL_OFFSET (SOC_RMT_CHANNELS_PER_GROUP - SOC_RMT_TX_CANDIDATES_PER_GROUP)
#define CAPTURE_SYMBOLS 16
#define CAPTURE_TIMEOUT_MS 2
#define CAPTURE_IDLE_NS 250000U
#define CAPTURE_IDLE_TICKS (CAPTURE_IDLE_NS / (1000000000U / UBOOT_IO01_SAMPLE_HZ))

_Static_assert(SOC_RMT_GROUPS == 1, "The monitor uses the ESP32-C3 RMT group");

struct pad_monitor {
    gpio_num_t pin;
    rmt_channel_handle_t channel;
    QueueHandle_t complete;
    rmt_symbol_word_t symbols[CAPTURE_SYMBOLS];
    bool ready;
    bool capturing;
};

static struct pad_monitor s_io01 = { .pin = GPIO_NUM_1 };
static struct pad_monitor s_io04 = { .pin = GPIO_NUM_4 };

static bool IRAM_ATTR capture_done(rmt_channel_handle_t channel, const rmt_rx_done_event_data_t *event,
                                  void *context)
{
    const struct pad_monitor *pad = context;
    if (channel != pad->channel || !event->flags.is_last || event->received_symbols != pad->symbols)
        return false;

    BaseType_t woken = pdFALSE;
    xQueueOverwriteFromISR(pad->complete, &event->num_symbols, &woken);
    return woken == pdTRUE;
}

static void init_pad(struct pad_monitor *pad)
{
    if (pad->channel)
        return;
    pad->complete = xQueueCreate(1, sizeof(size_t));
    if (!pad->complete)
        return;

    /* Each channel has its own matrix input. Use the same unconnected setup
     * pin for allocation because the driver enables a pull-up on that pin. */
    const rmt_rx_channel_config_t channel_config = {
        .gpio_num = RMT_SETUP_PIN,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = UBOOT_IO01_SAMPLE_HZ,
        .mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL,
        .flags.io_loop_back = false,
    };
    const esp_err_t created = rmt_new_rx_channel(&channel_config, &pad->channel);
    const esp_err_t floated = gpio_set_pull_mode(RMT_SETUP_PIN, GPIO_FLOATING);
    if (created != ESP_OK || floated != ESP_OK)
        goto failed;

    int channel_id;
    uint32_t resolution_hz;
    if (rmt_get_channel_id(pad->channel, &channel_id) != ESP_OK ||
        channel_id < 0 || channel_id >= (int)SOC_RMT_RX_CANDIDATES_PER_GROUP ||
        rmt_get_channel_resolution(pad->channel, &resolution_hz) != ESP_OK ||
        resolution_hz != UBOOT_IO01_SAMPLE_HZ)
        goto failed;

    const int input_signal = rmt_periph_signals.groups[0].channels[channel_id + RX_CHANNEL_OFFSET].rx_sig;
    if (input_signal < 0)
        goto failed;
    esp_rom_gpio_connect_in_signal(pad->pin, input_signal, false);

    const rmt_rx_event_callbacks_t callbacks = { .on_recv_done = capture_done };
    if (rmt_rx_register_event_callbacks(pad->channel, &callbacks, pad) != ESP_OK ||
        rmt_enable(pad->channel) != ESP_OK)
        goto failed;

    pad->ready = true;
    return;

failed:
    if (pad->channel) {
        (void)rmt_del_channel(pad->channel);
        pad->channel = NULL;
    }
    vQueueDelete(pad->complete);
    pad->complete = NULL;
}

void uboot_io01_monitor_init(void)
{
    init_pad(&s_io01);
    const gpio_config_t sense_input = {
        .pin_bit_mask = UINT64_C(1) << GPIO_NUM_4,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&sense_input) == ESP_OK)
        init_pad(&s_io04);
}

static void reset_receiver(struct pad_monitor *pad)
{
    pad->capturing = false;
    pad->ready = false;
    if (rmt_disable(pad->channel) != ESP_OK)
        return;
    /* Drop any completion that raced the timeout before re-enabling RX. */
    xQueueReset(pad->complete);
    pad->ready = rmt_enable(pad->channel) == ESP_OK;
}

static void start_pad(struct pad_monitor *pad)
{
    if (pad->capturing)
        reset_receiver(pad);
    if (!pad->ready)
        return;

    const rmt_receive_config_t capture_config = {
        .signal_range_min_ns = 1000,
        .signal_range_max_ns = CAPTURE_IDLE_NS,
    };
    if (rmt_receive(pad->channel, pad->symbols, sizeof(pad->symbols), &capture_config) != ESP_OK) {
        reset_receiver(pad);
        return;
    }
    pad->capturing = true;
}

void uboot_io01_monitor_start(void)
{
    start_pad(&s_io01);
    start_pad(&s_io04);
}

static enum uboot_io01_sample finish_pad(struct pad_monitor *pad, TickType_t started)
{
    if (!pad->capturing)
        return UBOOT_IO01_CAPTURE_ERROR;
    pad->capturing = false;

    const TickType_t budget = pdMS_TO_TICKS(CAPTURE_TIMEOUT_MS);
    const TickType_t elapsed = xTaskGetTickCount() - started;
    const TickType_t remaining = elapsed < budget ? budget - elapsed : 0;
    size_t count;
    if (xQueueReceive(pad->complete, &count, remaining) != pdTRUE) {
        reset_receiver(pad);
        return UBOOT_IO01_CAPTURE_ERROR;
    }
    if (!count || count >= CAPTURE_SYMBOLS)
        return UBOOT_IO01_CAPTURE_ERROR;

    struct uboot_io01_run runs[CAPTURE_SYMBOLS * 2];
    for (size_t i = 0; i < count; i++) {
        const rmt_symbol_word_t symbol = pad->symbols[i];
        runs[2 * i] = (struct uboot_io01_run){ .ticks = symbol.duration0, .high = symbol.level0 };
        runs[2 * i + 1] = (struct uboot_io01_run){ .ticks = symbol.duration1, .high = symbol.level1 };
    }
    /* A short completed C3 capture ends at the idle threshold. Its final
     * run can carry the level with zero duration. Confirm that this pad is high
     * before crediting that terminator with the configured idle interval. */
    const uint16_t idle_high_ticks = gpio_get_level(pad->pin) ? CAPTURE_IDLE_TICKS : 0;
    return uboot_io01_decode_ctrlc(runs, 2 * count, idle_high_ticks) ? UBOOT_IO01_CTRL_C : UBOOT_IO01_MISMATCH;
}

struct uboot_pad_samples uboot_io01_monitor_finish(void)
{
    const TickType_t started = xTaskGetTickCount();
    const enum uboot_io01_sample io01 = finish_pad(&s_io01, started);
    const enum uboot_io01_sample io04 = finish_pad(&s_io04, started);
    return (struct uboot_pad_samples){ .io01 = io01, .io04 = io04 };
}
