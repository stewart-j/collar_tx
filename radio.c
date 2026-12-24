#include "radio.h"
#include "collar_tx_app.h"

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_power.h>
#include <string.h>

#define SUBGHZ_DEV_INT_NAME "cc1101_int"
#define SUBGHZ_DEV_EXT_NAME "cc1101_ext"

#define PULSE_SYNC_HIGH_US 1240
#define PULSE_SYNC_LOW_US  160
#define PULSE_BIT_HIGH_US  250
#define PULSE_ZERO_LOW_US  160
#define PULSE_ONE_LOW_US   360
#define PULSE_STOP_HIGH_US 250
#define PULSE_STOP_LOW_US  2000

// Verified CC1101 Async 2-FSK preset for TX & RX:
// 433.920 MHz, +/-20.63 kHz deviation, 270.8 kHz RX BW, +10 dBm TX
static uint8_t cc1101_2fsk_async_regs[] = {
    0x02, 0x0D, // IOCFG0:   GDO0 async serial data (TX in / RX out)
    0x08, 0x32, // PKTCTRL0: Async serial mode, infinite packet length
    0x0B, 0x06, // FSCTRL1:  IF 152.34 kHz
    0x10, 0x67, // MDMCFG4:  RX BW 270.8 kHz, DRATE_E = 7
    0x11, 0x83, // MDMCFG3:  DRATE_M = 131 (~4.8 kBaud)
    0x12, 0x00, // MDMCFG2:  2-FSK, DC filter on, no preamble/sync
    0x15, 0x35, // DEVIATN:  +/-20.63 kHz
    0x18, 0x18, // MCSM0:    Auto-calibrate IDLE -> RX/TX
    0x19, 0x16, // FOCCFG:   Frequency offset compensation (+/-BW/8)
    0x1B, 0x43, // AGCCTRL2: Cap max DVGA gain (handles +20 dBm remote up close)
    0x1C, 0x40, // AGCCTRL1: Standard LNA priority
    0x1D, 0x91, // AGCCTRL0: Standard 2-FSK AGC settings
    0x21, 0xB6, // FREND1:   Front-end RX (>101 kHz BW linearity)
    0x22, 0x10, // FREND0:   TX power uses PATABLE[0] (2-FSK)
    0x23, 0xE9, // FSCAL3
    0x24, 0x2A, // FSCAL2
    0x25, 0x00, // FSCAL1
    0x26, 0x1F, // FSCAL0
    0x2C, 0x81, // TEST2
    0x2D, 0x35, // TEST1
    0x2E, 0x09, // TEST0
    0x00, 0x00, // End of register pairs
    // 8-byte PATABLE: 0xC0 (+10 dBm at 433 MHz) in slot 0
    0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static void release_active_device(CollarRadio* radio) {
    if(radio->device) {
        subghz_devices_end(radio->device);
        radio->device = NULL;
    }
    radio->is_external = false;
}

static void disable_otg_if_owned(CollarRadio* radio) {
    if(radio->otg_enabled_by_app) {
        if(furi_hal_power_is_otg_enabled()) {
            furi_hal_power_disable_otg();
        }
        radio->otg_enabled_by_app = false;
    }
}

void collar_radio_init(CollarRadio* radio) {
    memset(radio, 0, sizeof(CollarRadio));
    subghz_devices_init();

    // Auto-select external GPIO CC1101 if connected, otherwise fall back to internal
    if(!collar_radio_select_external(radio)) {
        collar_radio_select_internal(radio);
    }
}

void collar_radio_deinit(CollarRadio* radio) {
    if(radio->rx_active) {
        collar_radio_stop_rx(radio);
    }
    if(radio->tx_active) {
        collar_radio_force_stop_tx(radio);
    }
    release_active_device(radio);
    subghz_devices_deinit();
    disable_otg_if_owned(radio);
}

bool collar_radio_select_internal(CollarRadio* radio) {
    if(radio->tx_active || radio->rx_active) return false;

    release_active_device(radio);
    disable_otg_if_owned(radio);

    const SubGhzDevice* dev = subghz_devices_get_by_name(SUBGHZ_DEV_INT_NAME);
    if(!dev) return false;

    // Internal CC1101 is already initialized by HAL; subghz_devices_begin()
    // intentionally returns false for cc1101_int on Flipper firmware.
    subghz_devices_begin(dev);
    radio->device = dev;
    radio->is_external = false;
    return true;
}

bool collar_radio_select_external(CollarRadio* radio) {
    if(radio->tx_active || radio->rx_active) return false;

    release_active_device(radio);

    bool turned_on_otg = false;
    if(!furi_hal_power_is_otg_enabled()) {
        if(furi_hal_power_enable_otg()) {
            turned_on_otg = true;
            radio->otg_enabled_by_app = true;
            furi_delay_ms(15);
        }
    }

    const SubGhzDevice* ext = subghz_devices_get_by_name(SUBGHZ_DEV_EXT_NAME);
    if(ext && subghz_devices_begin(ext)) {
        if(subghz_devices_is_connect(ext)) {
            radio->device = ext;
            radio->is_external = true;
            return true;
        }
        subghz_devices_end(ext);
    }

    if(turned_on_otg) {
        disable_otg_if_owned(radio);
    }

    // Restore internal radio so device pointer stays valid
    collar_radio_select_internal(radio);
    return false;
}

void collar_radio_build_packet(
    uint32_t remote_id,
    uint8_t channel,
    uint8_t cmd_code,
    uint8_t level,
    uint8_t seq,
    uint8_t out[11]) {
    out[0] = 0x55;
    out[1] = 0x55;
    out[2] = 0x74;
    out[3] = 0xA5;
    out[4] = seq;
    out[5] = (uint8_t)(((channel & 0x0F) << 4) | (cmd_code & 0x0F));
    out[6] = (uint8_t)((remote_id >> 16) & 0xFF);
    out[7] = (uint8_t)((remote_id >> 8) & 0xFF);
    out[8] = (uint8_t)(remote_id & 0xFF);
    out[9] = level;

    uint8_t sum = 0;
    for(int i = 2; i <= 9; i++) {
        sum = (uint8_t)(sum + out[i]);
    }
    out[10] = sum;
}

// --- Async TX Callback (ISR Context) ---

static LevelDuration tx_callback(void* context) {
    TxState* tx = (TxState*)context;

    if(tx->force_stop) {
        return level_duration_reset();
    }

    switch(tx->phase) {
    case TxPhaseSyncHigh:
        tx->bit_index = 0;
        tx->phase = TxPhaseSyncLow;
        return level_duration_make(true, PULSE_SYNC_HIGH_US);

    case TxPhaseSyncLow:
        tx->phase = TxPhaseBitHigh;
        return level_duration_make(false, PULSE_SYNC_LOW_US);

    case TxPhaseBitHigh:
        tx->phase = TxPhaseBitLow;
        return level_duration_make(true, PULSE_BIT_HIGH_US);

    case TxPhaseBitLow: {
        uint8_t byte_val = tx->packet[tx->bit_index >> 3];
        uint8_t bit = (byte_val >> (7 - (tx->bit_index & 7))) & 1U;
        tx->bit_index++;

        if(tx->bit_index >= 88) {
            if(tx->frame_count < 255) {
                tx->frame_count++;
            }
            if(tx->keep_going || tx->frame_count < tx->min_repeats) {
                tx->phase = TxPhaseSyncHigh;
            } else {
                tx->phase = TxPhaseStopHigh;
            }
        } else {
            tx->phase = TxPhaseBitHigh;
        }
        return level_duration_make(false, bit ? PULSE_ONE_LOW_US : PULSE_ZERO_LOW_US);
    }

    case TxPhaseStopHigh:
        tx->phase = TxPhaseStopLow;
        return level_duration_make(true, PULSE_STOP_HIGH_US);

    case TxPhaseStopLow:
        tx->phase = TxPhaseDone;
        return level_duration_make(false, PULSE_STOP_LOW_US);

    case TxPhaseDone:
    default:
        return level_duration_reset();
    }
}

bool collar_radio_start_tx(
    CollarRadio* radio,
    const uint8_t packet[11],
    uint8_t min_repeats,
    bool hold_mode) {
    if(radio->tx_active || radio->rx_active || !radio->device) return false;

    if(!furi_hal_region_is_frequency_allowed(TX_FREQUENCY) ||
       !subghz_devices_is_frequency_valid(radio->device, TX_FREQUENCY)) {
        radio->tx_blocked = true;
        return false;
    }
    radio->tx_blocked = false;

    memcpy(radio->tx.packet, packet, 11);
    radio->tx.bit_index = 0;
    radio->tx.frame_count = 0;
    radio->tx.min_repeats = (min_repeats > 0) ? min_repeats : TX_MIN_REPEATS;
    radio->tx.phase = TxPhaseSyncHigh;
    radio->tx.keep_going = hold_mode;
    radio->tx.force_stop = false;

    subghz_devices_reset(radio->device);
    subghz_devices_idle(radio->device);
    subghz_devices_load_preset(
        radio->device, FuriHalSubGhzPresetCustom, cc1101_2fsk_async_regs);
    subghz_devices_set_frequency(radio->device, TX_FREQUENCY);
    furi_hal_power_suppress_charge_enter();

    if(!subghz_devices_start_async_tx(radio->device, tx_callback, &radio->tx)) {
        subghz_devices_idle(radio->device);
        subghz_devices_sleep(radio->device);
        furi_hal_power_suppress_charge_exit();
        radio->tx_blocked = true;
        return false;
    }

    radio->tx_active = true;
    return true;
}

void collar_radio_request_stop_tx(CollarRadio* radio) {
    if(radio->tx_active) {
        radio->tx.keep_going = false;
    }
}

bool collar_radio_is_tx_complete(const CollarRadio* radio) {
    if(!radio->tx_active || !radio->device) return false;
    return subghz_devices_is_async_complete_tx(radio->device);
}

void collar_radio_finish_tx(CollarRadio* radio) {
    if(!radio->tx_active || !radio->device) return;

    subghz_devices_stop_async_tx(radio->device);
    subghz_devices_idle(radio->device);
    subghz_devices_sleep(radio->device);
    furi_hal_power_suppress_charge_exit();

    radio->tx_active = false;
}

void collar_radio_force_stop_tx(CollarRadio* radio) {
    if(!radio->tx_active || !radio->device) return;

    radio->tx.force_stop = true;
    while(!subghz_devices_is_async_complete_tx(radio->device)) {
        furi_delay_ms(1);
    }
    collar_radio_finish_tx(radio);
}

// --- Async RX Callback (Polarity-Agnostic Sliding Shift Register, ISR Context) ---

static inline void rx_push_bit(RxState* rx, RxTrack* track, uint8_t bit) {
    track->sr_hi =
        ((track->sr_hi << 1) | (uint32_t)((track->sr_lo >> 55) & 1ULL)) & 0x00FFFFFFUL;
    track->sr_lo = ((track->sr_lo << 1) | (uint64_t)(bit & 1U)) & 0x00FFFFFFFFFFFFFFULL;

    // Validate B1..B3 (55 74 A5) + 8-bit checksum (32 bits total verification)
    if(track->sr_hi == 0x5574A5UL && !rx->packet_ready) {
        uint8_t b4 = (uint8_t)((track->sr_lo >> 48) & 0xFF);
        uint8_t b5 = (uint8_t)((track->sr_lo >> 40) & 0xFF);
        uint8_t b6 = (uint8_t)((track->sr_lo >> 32) & 0xFF);
        uint8_t b7 = (uint8_t)((track->sr_lo >> 24) & 0xFF);
        uint8_t b8 = (uint8_t)((track->sr_lo >> 16) & 0xFF);
        uint8_t b9 = (uint8_t)((track->sr_lo >> 8) & 0xFF);
        uint8_t b10 = (uint8_t)(track->sr_lo & 0xFF);

        uint8_t sum = (uint8_t)(0x74 + 0xA5 + b4 + b5 + b6 + b7 + b8 + b9);
        if(sum == b10) {
            rx->packet[0] = 0x55;
            rx->packet[1] = 0x55;
            rx->packet[2] = 0x74;
            rx->packet[3] = 0xA5;
            rx->packet[4] = b4;
            rx->packet[5] = b5;
            rx->packet[6] = b6;
            rx->packet[7] = b7;
            rx->packet[8] = b8;
            rx->packet[9] = b9;
            rx->packet[10] = b10;
            __sync_synchronize();
            rx->packet_ready = true;
        }
    }
}

static inline void rx_decode_pair(
    RxState* rx,
    RxTrack* track,
    uint32_t pulse_dur,
    uint32_t gap_dur) {
    if(pulse_dur < 60 || gap_dur < 40 || pulse_dur > 4600 || gap_dur > 1000) return;

    uint32_t total = pulse_dur + gap_dur;
    if(total >= 300 && total <= 510) {
        rx_push_bit(rx, track, 0);
    } else if(total > 510 && total <= 740) {
        rx_push_bit(rx, track, 1);
    } else if(total > 740 && total <= 4600) {
        uint8_t last_bit = (gap_dur > 240) ? 1 : 0;
        int32_t rem = (int32_t)total - (last_bit ? 610 : 410);
        if(rem >= 300 && rem <= 510) {
            rx_push_bit(rx, track, 0);
            rx_push_bit(rx, track, last_bit);
        } else if(rem > 510 && rem <= 740) {
            rx_push_bit(rx, track, 1);
            rx_push_bit(rx, track, last_bit);
        } else if(rem > 740) {
            int k = (rem + 205) / 410;
            if(k >= 1 && k <= 10) {
                for(int i = 0; i < k; i++) rx_push_bit(rx, track, 0);
                rx_push_bit(rx, track, last_bit);
            }
        }
    }
}

static void rx_callback(bool level, uint32_t duration, void* context) {
    RxState* rx = (RxState*)context;

    if(level) {
        rx->norm.prev_dur = duration;
        rx->norm.has_prev = true;
        if(rx->inv.has_prev) {
            rx_decode_pair(rx, &rx->inv, rx->inv.prev_dur, duration);
            rx->inv.has_prev = false;
        }
    } else {
        if(rx->norm.has_prev) {
            rx_decode_pair(rx, &rx->norm, rx->norm.prev_dur, duration);
            rx->norm.has_prev = false;
        }
        rx->inv.prev_dur = duration;
        rx->inv.has_prev = true;
    }
}

bool collar_radio_start_rx(CollarRadio* radio) {
    if(radio->rx_active || radio->tx_active || !radio->device) return false;

    memset(&radio->rx, 0, sizeof(radio->rx));

    subghz_devices_reset(radio->device);
    subghz_devices_idle(radio->device);
    subghz_devices_load_preset(
        radio->device, FuriHalSubGhzPresetCustom, cc1101_2fsk_async_regs);
    subghz_devices_set_frequency(radio->device, TX_FREQUENCY);
    subghz_devices_flush_rx(radio->device);
    furi_hal_power_suppress_charge_enter();
    subghz_devices_start_async_rx(radio->device, rx_callback, &radio->rx);

    radio->rx_active = true;
    return true;
}

void collar_radio_stop_rx(CollarRadio* radio) {
    if(!radio->rx_active || !radio->device) return;

    subghz_devices_stop_async_rx(radio->device);
    subghz_devices_idle(radio->device);
    subghz_devices_sleep(radio->device);
    furi_hal_power_suppress_charge_exit();

    radio->rx_active = false;
}

bool collar_radio_poll_rx_packet(CollarRadio* radio, uint8_t out[11]) {
    if(!radio->rx_active || !radio->rx.packet_ready) return false;

    for(int i = 0; i < 11; i++) {
        out[i] = radio->rx.packet[i];
    }
    __sync_synchronize();
    radio->rx.packet_ready = false;
    return true;
}

int collar_radio_get_rssi(const CollarRadio* radio) {
    if(!radio->rx_active || !radio->device) return -100;
    return (int)subghz_devices_get_rssi(radio->device);
}
