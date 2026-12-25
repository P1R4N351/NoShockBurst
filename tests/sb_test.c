#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <assert.h>

#include "../main/shockburst/sb_tables.h"
#include "../main/shockburst/sb_phy.h"

static sb_ws_t g_ws;
static int16_t g_iq[2U * 16380U];

static uint32_t t_rng(uint32_t *st) {
    uint32_t x = *st;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *st = x;
    return x;
}

static float t_randn(uint32_t *st) {
    float u1 = ((float)(t_rng(st) & 0xFFFFFFU) + 1.0f) / 16777217.0f;
    float u2 = ((float)(t_rng(st) & 0xFFFFFFU) + 1.0f) / 16777217.0f;
    return sqrtf(-2.0f * logf(u1)) * cosf(6.283185307f * u2);
}

static void make_unifying_mouse(uint8_t out[10]) {
    memset(out, 0, 10U);
    out[0] = 0x00U;
    out[1] = 0xC2U;
    out[2] = 0x01U; /* left click */
    out[4] = 0x0CU; /* dx */
    out[5] = 0xF8U; /* dy */
    uint8_t sum = 0U;
    for (int i = 0; i < 9; i++) sum = (uint8_t)(sum + out[i]);
    out[9] = (uint8_t)(0U - sum);
}

static void test_units(void) {
    /* Verify bit-wise CRC-16 matches byte-wise CRC-16-CCITT */
    const uint8_t msg[6] = { 0xE7U, 0xE7U, 0xE7U, 0xE7U, 0xE7U, 0x42U };
    uint8_t bits[48];
    sb_unpack_msb(msg, 6U, bits);
    assert(sb_crc16_bits(bits, 48U) == sb_crc16_bytes(msg, 6U));

    uint8_t mouse[10];
    make_unifying_mouse(mouse);
    sb_unifying_kind_t k = SB_UNI_UNKNOWN;
    assert(sb_classify_unifying(mouse, 10U, &k));
    assert(k == SB_UNI_MOUSE);
    mouse[4] ^= 0x01U;
    assert(!sb_classify_unifying(mouse, 10U, &k));
    printf("[PASS] unit tests (sizeof(sb_ws_t) = %zu B)\n", sizeof(sb_ws_t));
}

static void test_rf_e2e(void) {
    const uint8_t esb_addr[5] = { 0xE7U, 0x12U, 0x34U, 0x56U, 0x78U };
    const uint8_t esb_pay[12] = { 'H','E','L','L','O','_','N','R','F','2','4','!' };
    const uint8_t ant_addr[4] = { 0xA6U, 0xC5U, 0x69U, 0x41U };
    const uint8_t ant_pay[11] = { 0x00U, 0x01U, 0x0AU, 0x78U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 67U };
    uint8_t uni_pay[10];
    make_unifying_mouse(uni_pay);

    /* 1. ESB 1 Mbps clean + 12 dB + CFO +50 kHz */
    size_t n = sb_synth_16m(esb_addr, 5U, 2U, 1U, esb_pay, 12U, false, false,
                            1200U, 0.0f, 35000.0f, 220.0f, 45.0f, 0x11U, g_iq, 16380U);
    sb_cfg_t cfg = { .if_hz = 0.0f, .addr_len = 5U, .rate_2m = false, .antplus = false, .allow_crc8 = false };
    sb_pkt_t out[4];
    size_t h = sb_rx_decode_16m(g_iq, n, &cfg, &g_ws, out, 4U);
    printf("  ESB 1Mbps (CFO +35kHz, noisy): hits=%zu proto=%s cfo=%.0fHz snr=%.1fdB len=%u\n",
           h, h ? sb_proto_name(out[0].proto) : "-", h ? out[0].cfo_hz : 0.0f,
           h ? out[0].snr_db : 0.0f, h ? out[0].payload_len : 0U);
    assert(h == 1U && out[0].proto == SB_PROTO_ESB_1M && memcmp(out[0].payload, esb_pay, 12U) == 0);

    /* 2. ESB 2 Mbps + off-DC +3 MHz IF + CFO -40 kHz */
    n = sb_synth_16m(esb_addr, 5U, 1U, 0U, esb_pay, 12U, true, false,
                     900U, 3.0e6f, -40000.0f, 220.0f, 40.0f, 0x22U, g_iq, 16380U);
    cfg.if_hz = 3.0e6f; cfg.rate_2m = true;
    h = sb_rx_decode_16m(g_iq, n, &cfg, &g_ws, out, 4U);
    printf("  ESB 2Mbps (+3MHz IF, -40kHz):  hits=%zu proto=%s cfo=%.0fHz snr=%.1fdB\n",
           h, h ? sb_proto_name(out[0].proto) : "-", h ? out[0].cfo_hz : 0.0f,
           h ? out[0].snr_db : 0.0f);
    assert(h == 1U && out[0].proto == SB_PROTO_ESB_2M && memcmp(out[0].payload, esb_pay, 12U) == 0);

    /* 3. Logitech Unifying 2 Mbps mouse report via wideband auto-scan */
    const uint8_t uni_addr[5] = { 0x4DU, 0x2AU, 0x91U, 0x05U, 0xC7U };
    n = sb_synth_16m(uni_addr, 5U, 0U, 0U, uni_pay, 10U, true, false,
                     1500U, -2.0e6f, 20000.0f, 220.0f, 35.0f, 0x33U, g_iq, 16380U);
    h = sb_rx_scan_16m(g_iq, n, true, false, &g_ws, out, 4U);
    printf("  Logitech Unifying (-2MHz IF):  hits=%zu proto=%s kind=%s cfo=%.0fHz\n",
           h, h ? sb_proto_name(out[0].proto) : "-",
           h ? sb_unifying_kind_name(out[0].unifying_kind) : "-",
           h ? out[0].cfo_hz : 0.0f);
    assert(h == 1U && out[0].proto == SB_PROTO_UNIFYING_2M && out[0].unifying_kind == SB_UNI_MOUSE);

    /* 4. ANT+ 1 Mbps HRM frame (2457 MHz, sync 0xA6C5, dev 0x6941, 67 bpm) */
    n = sb_synth_16m(ant_addr, 4U, 0U, 0U, ant_pay, 11U, false, true,
                     1100U, 0.0f, -15000.0f, 220.0f, 40.0f, 0x44U, g_iq, 16380U);
    cfg.if_hz = 0.0f; cfg.addr_len = 4U; cfg.rate_2m = false; cfg.antplus = true;
    h = sb_rx_decode_16m(g_iq, n, &cfg, &g_ws, out, 4U);
    printf("  ANT+ 1Mbps HRM (dev=0x6941):   hits=%zu proto=%s bpm=%u cfo=%.0fHz\n",
           h, h ? sb_proto_name(out[0].proto) : "-",
           h ? out[0].payload[10] : 0U, h ? out[0].cfo_hz : 0.0f);
    assert(h == 1U && out[0].proto == SB_PROTO_ANTPLUS_1M && out[0].payload[10] == 67U);

    printf("[PASS] RF E2E tests (ESB 1M/2M, Logitech Unifying 2M, ANT+ 1M)\n");
}

static void test_fault_injections(void) {
    sb_cfg_t cfg = { .if_hz = 0.0f, .addr_len = 5U, .rate_2m = true, .antplus = false, .allow_crc8 = false };
    sb_pkt_t out[4];
    /* 1. NULL / short */
    assert(sb_rx_decode_16m(NULL, 16380U, &cfg, &g_ws, out, 4U) == 0U);
    assert(sb_rx_decode_16m(g_iq, 100U, &cfg, &g_ws, out, 4U) == 0U);
    /* 2. All zeros */
    memset(g_iq, 0, sizeof(g_iq));
    assert(sb_rx_decode_16m(g_iq, 16380U, &cfg, &g_ws, out, 4U) == 0U);
    /* 3. Pure noise */
    uint32_t rng = 0xDEADBEEFU;
    for (size_t k = 0U; k < 2U * 16380U; k++) g_iq[k] = (int16_t)(120.0f * t_randn(&rng));
    assert(sb_rx_decode_16m(g_iq, 16380U, &cfg, &g_ws, out, 4U) == 0U);
    /* 4. Full-scale garbage */
    for (size_t k = 0U; k < 2U * 16380U; k++) g_iq[k] = (k & 1U) ? 1023 : -1023;
    assert(sb_rx_decode_16m(g_iq, 16380U, &cfg, &g_ws, out, 4U) == 0U);
    /* 5. Corrupt CRC check */
    const uint8_t addr[5] = { 0xE7U, 0x12U, 0x34U, 0x56U, 0x78U };
    const uint8_t pay[8] = { 'C','O','R','R','U','P','T','!' };
    size_t n = sb_synth_16m(addr, 5U, 0U, 0U, pay, 8U, true, false,
                            1000U, 0.0f, 0.0f, 220.0f, 0.0f, 1U, g_iq, 16380U);
    /* Flip IQ conjugation (inverts FM frequency deviation) inside payload */
    for (size_t k = 1500U; k < 1700U; k++) g_iq[2U * k + 1U] = (int16_t)(-g_iq[2U * k + 1U]);
    assert(sb_rx_decode_16m(g_iq, n, &cfg, &g_ws, out, 4U) == 0U);
    printf("[PASS] 5/5 Delta #27 fault injections\n");
}

int main(void) {
    printf("=== NoShockBurst Host Verification Suite ===\n");
    test_units();
    test_rf_e2e();
    test_fault_injections();
    printf("ALL SHOCKBURST TESTS PASSED\n");
    return 0;
}
