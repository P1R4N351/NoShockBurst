/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* NoShockBurst: standalone ESP-IDF receive-only wideband 16 MS/s 2.4 GHz
 * nRF24L01+ Enhanced ShockBurst (1/2 Mbps), Logitech Unifying (2 Mbps),
 * and ANT+ (1 Mbps @ 2457 MHz) receiver on bare ESP32-S3 Wi-Fi ADC. */
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_sdr/esp_sdr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "sb_phy.h"
#include "sb_tables.h"

#define NSB_CMD_MAX   96U
#define NSB_WIN_SAMPS 16380U
#define NSB_SWEEP_CNT 10U

static const uint32_t g_centers_mhz[NSB_SWEEP_CNT] = {
    2406U, 2414U, 2422U, 2430U, 2438U,
    2446U, 2454U, 2462U, 2470U, 2478U
};

static sb_ws_t *g_ws;
static int16_t *g_iq;
static uint32_t g_captures;
static uint32_t g_hits;

static bool alloc_buffers(void)
{
    g_ws = (sb_ws_t *)heap_caps_malloc(sizeof(*g_ws), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!g_ws) {
        g_ws = (sb_ws_t *)heap_caps_malloc(sizeof(*g_ws), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    g_iq = (int16_t *)heap_caps_malloc((size_t)NSB_WIN_SAMPS * 2U * sizeof(int16_t),
                                       MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!g_iq) {
        g_iq = (int16_t *)heap_caps_malloc((size_t)NSB_WIN_SAMPS * 2U * sizeof(int16_t),
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    return (g_ws != NULL && g_iq != NULL);
}

static void print_pkt(uint32_t lo_mhz, const sb_pkt_t *p)
{
    float rf_mhz = (float)lo_mhz + p->if_hz * 1e-6f;
    printf("{\"type\":\"shockburst\",\"proto\":\"%s\",\"freq_mhz\":%.2f"
           ",\"cfo_hz\":%.0f,\"snr_db\":%.1f,\"addr\":\"",
           sb_proto_name(p->proto), (double)rf_mhz, (double)p->cfo_hz, (double)p->snr_db);
    for (uint8_t i = 0U; i < p->addr_len; i++) {
        printf("%02x", p->addr[i]);
    }
    printf("\",\"pid\":%u,\"no_ack\":%u,\"len\":%u,\"crc_bits\":%u",
           (unsigned)p->pid, (unsigned)p->no_ack,
           (unsigned)p->payload_len, (unsigned)p->crc_bits);
    if (p->unifying_valid) {
        printf(",\"unifying\":\"%s\"", sb_unifying_kind_name(p->unifying_kind));
    }
    printf(",\"hex\":\"");
    for (uint8_t i = 0U; i < p->payload_len; i++) {
        printf("%02x", p->payload[i]);
    }
    printf("\"}\n");
    g_hits++;
}

static size_t capture_unpack(void)
{
    struct esp_sdr_rx_burst burst = {0};
    if (esp_sdr_rx_capture_at(ESP_SDR_RATE_16MSPS, NSB_WIN_SAMPS, &burst, 0U, 0U, NULL) != 0 ||
        !burst.words || burst.count < 400U) {
        return 0U;
    }
    g_captures++;
    size_t n = (burst.count < NSB_WIN_SAMPS) ? burst.count : NSB_WIN_SAMPS;
    for (size_t i = 0U; i < n; i++) {
        uint32_t w = burst.words[i];
        g_iq[2U * i]      = esp_sdr_rx_i(w);
        g_iq[2U * i + 1U] = esp_sdr_rx_q(w);
    }
    return n;
}

static void run_sweep(bool rate_2m, bool include_antplus, uint32_t bursts_per_ch)
{
    sb_pkt_t out[SB_MAX_HITS];
    int64_t t0 = esp_timer_get_time();
    size_t total = 0U;
    printf("[SB] Sweeping 2402..2482 MHz (rate=%s, ant+=%d)...\n",
           rate_2m ? "2M" : "1M", include_antplus ? 1 : 0);
    for (uint32_t i = 0U; i < NSB_SWEEP_CNT; i++) {
        if (esp_sdr_set_freq(g_centers_mhz[i]) != 0) {
            continue;
        }
        for (uint32_t b = 0U; b < bursts_per_ch; b++) {
            size_t n = capture_unpack();
            if (n < 400U) {
                continue;
            }
            size_t h = sb_rx_scan_16m(g_iq, n, rate_2m, include_antplus, g_ws, out, SB_MAX_HITS);
            for (size_t k = 0U; k < h; k++) {
                print_pkt(g_centers_mhz[i], &out[k]);
            }
            total += h;
            vTaskDelay(1);
        }
    }
    int64_t ms = (esp_timer_get_time() - t0) / 1000LL;
    printf("[SB] Sweep complete: %zu hit(s) in %" PRId64 " ms\n", total, ms);
}

static void run_antplus(uint32_t bursts)
{
    sb_pkt_t out[SB_MAX_HITS];
    if (esp_sdr_set_freq(2457U) != 0) {
        printf("[SB] tune 2457 MHz failed\n");
        return;
    }
    sb_cfg_t cfg = {
        .if_hz = 0.0f, .addr_len = 4U, .rate_2m = false,
        .antplus = true, .allow_crc8 = false
    };
    size_t total = 0U;
    for (uint32_t b = 0U; b < bursts; b++) {
        size_t n = capture_unpack();
        if (n < 400U) {
            continue;
        }
        size_t h = sb_rx_decode_16m(g_iq, n, &cfg, g_ws, out, SB_MAX_HITS);
        for (size_t k = 0U; k < h; k++) {
            print_pkt(2457U, &out[k]);
        }
        total += h;
        vTaskDelay(1);
    }
    printf("[SB] ANT+ 2457 MHz done: %zu hit(s) / %" PRIu32 " capture(s)\n", total, bursts);
}

static void dispatch_cmd(char *line)
{
    while (*line == ' ') line++;
    if (*line == '\0' || strcmp(line, "help") == 0) {
        printf("commands: esb1m | esb2m | unifying | antplus [bursts] | status | help\n");
    } else if (strcmp(line, "esb1m") == 0) {
        run_sweep(false, true, 4U);
    } else if (strcmp(line, "esb2m") == 0 || strcmp(line, "unifying") == 0) {
        run_sweep(true, false, 4U);
    } else if (strncmp(line, "antplus", 7U) == 0) {
        uint32_t bursts = 20U;
        if (strlen(line) > 8U) {
            (void)sscanf(line + 8, "%" PRIu32, &bursts);
        }
        if (bursts < 1U || bursts > 200U) bursts = 20U;
        run_antplus(bursts);
    } else if (strcmp(line, "status") == 0) {
        printf("[STATUS] ready=%d freq=%" PRIu32 " MHz ws=%u B caps=%" PRIu32 " hits=%" PRIu32 "\n",
               esp_sdr_ready ? 1 : 0, esp_sdr_get_freq(),
               (unsigned)sizeof(*g_ws), g_captures, g_hits);
    } else {
        printf("unknown command: %s\n", line);
    }
}

void app_main(void)
{
    printf("\n=== NoShockBurst (RX-Only Wideband nRF24 ESB / Logitech Unifying / ANT+) ===\n");
    if (!alloc_buffers()) {
        printf("[ERR] buffer allocation failed\n");
        return;
    }
    int rc = esp_sdr_init();
    if (rc != 0) {
        printf("[ERR] esp_sdr_init failed: %d\n", rc);
        return;
    }
    esp_sdr_rx_set_gain(ESP_SDR_RX_GAIN_AUTO);
    esp_sdr_rx_set_lpf(ESP_SDR_RX_LPF_AUTO);
    printf("commands: esb1m | esb2m | unifying | antplus [bursts] | status | help\n> ");
    fflush(stdout);

    char cmd[NSB_CMD_MAX];
    size_t pos = 0U;
    for (;;) {
        int ch = getchar();
        if (ch == EOF) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            if (pos > 0U) {
                cmd[pos] = '\0';
                putchar('\n');
                dispatch_cmd(cmd);
                pos = 0U;
            }
            printf("> ");
            fflush(stdout);
        } else if (pos + 1U < NSB_CMD_MAX) {
            cmd[pos++] = (char)ch;
        }
    }
}
