# NoShockBurst

**Receive-only, wideband 16 MS/s 2.4 GHz nRF24L01+ Enhanced ShockBurst (1/2 Mbps), Logitech Unifying (2 Mbps), and ANT+ (1 Mbps @ 2457 MHz) GFSK receiver on a bare ESP32-S3.**

No external nRF24L01+ module, no CrazyRadio, no SPI transceiver, no transmit code linked (`no_tx.cmake` post-build symbol guard).

## Prior-Art Distinction

- Existing open-source ESP32 ANT+ work (`RaemondBW/esp32-ant`) uses a **BLE controller link-layer hook** (single-channel, 1 Mbps only, cannot receive 2 Mbps Enhanced ShockBurst or Logitech Unifying).
- **NoShockBurst** uses the bare ESP32-S3 **Wi-Fi ADC at 16.0 MS/s** to capture **9 consecutive 1 MHz channels simultaneously**, demodulating:
  - **nRF24L01+ Enhanced ShockBurst** at **1 Mbps** (`±160 kHz` dev) and **2 Mbps** (`±320 kHz` dev), promiscuous zero-address-knowledge (9-bit PCF + CRC-16-CCITT & CRC-8).
  - **Logitech Unifying (2 Mbps)** HID++ report classification (`mouse`, `key_enc`, `keepalive`, `pairing`) + additive checksum check.
  - **ANT+ ShockBurst (1 Mbps @ 2457 MHz)** (`0xA6 0xC5 dev_hi dev_lo + payload + CRC-16-CCITT`, no PCF; frame format verified against `RaemondBW/esp32-ant/components/ant/src/ant_phy_shockburst.c`).

## Architecture (Zero Heap, Zero `.bss`, `400 B` Max Stack)

- `main/shockburst/sb_tables.{h,c}`: bit-wise & byte-wise CRC-16-CCITT (`0x1021`, init `0xFFFF`, MSB-first), CRC-8 (`0x07`, init `0xFF`), Logitech Unifying classifier, MSB packer/unpacker.
- `main/shockburst/sb_phy.{h,c}`:
  - Digital IF mixer + boxcar decimation (`16 -> 8 MS/s` for 2 Mbps @ 4 sps; `16 -> 4 MS/s` for 1 Mbps @ 4 sps).
  - 5-tap binomial pre-discriminator channel LPF (`[1, 4, 6, 4, 1] / 16`) before `atan2f` FM discriminator.
  - Unbiased bimodal 2-means GFSK CFO/DC estimator (works even on all-zero ANT+ payloads).
  - 3-tap matched filter + 4-phase optimal eye slicer + wideband IF-grid deduplication.
  - Host-only `BT=0.5` continuous-phase GFSK RF synthesizer (`#ifndef SB_RX_ONLY`).

## Verification Results

### Host Test Suite (`cc -std=c11 -O2 -Wall -Wextra -Werror`)
- Unit tests: **PASS** (`sizeof(sb_ws_t) = 66,560 B`, bit-wise vs byte-wise CRC-16, Unifying checksum/classifier).
- RF E2E (16 MS/s 11-bit signed int IQ, CFO, off-DC IF, AWGN):
  - `ESB 1Mbps (CFO +35kHz, noisy)`: **PASS** (`proto=esb_1m`, `len=12`, exact payload).
  - `ESB 2Mbps (+3MHz IF, -40kHz)`: **PASS** (`proto=esb_2m`, exact payload).
  - `Logitech Unifying (-2MHz IF)`: **PASS** (`proto=unifying_2m`, `kind=mouse`, wideband auto-scan + dedup).
  - `ANT+ 1Mbps HRM (dev=0x6941)`: **PASS** (`proto=antplus_1m`, `bpm=67`).
- Delta #27 fault injections: **5/5 PASS** (NULL/short, zeros, pure noise, full-scale garbage, IQ-conjugated corrupted CRC).

### Xtensa ESP32-S3 Audit (`-Os -DSB_RX_ONLY -Wall -Wextra -Werror -fstack-usage`)
- Max stack frame: **`400 B`** (`sb_rx_scan_16m`), `224 B` (`sb_rx_decode_16m`).
- Forbidden symbols (`synth` / `malloc` / `calloc` / `free`): **NONE**.
- Standalone ESP-IDF v6.1.1 build: `noshockburst.bin` **`0x34920` (`215,328 B`)**, `95%` free in 4 MB app partition, `no_tx.cmake` **PASS** (zero TX symbols).

## Build & Run

```bash
source /path/to/esp-idf-v6.1.1/export.sh
idf.py set-target esp32s3
idf.py build
```

Serial CLI commands: `esb1m`, `esb2m`, `unifying`, `antplus [bursts]`, `status`, `help`.

## License

AGPL-3.0-or-later (matching `esp_sdr` / `NoDroneID`).
