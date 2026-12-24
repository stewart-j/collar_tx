#pragma once

#include <lib/subghz/devices/devices.h>
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    TxPhaseSyncHigh,
    TxPhaseSyncLow,
    TxPhaseBitHigh,
    TxPhaseBitLow,
    TxPhaseStopHigh,
    TxPhaseStopLow,
    TxPhaseDone,
} TxPhase;

typedef struct {
    uint8_t packet[11];
    uint8_t bit_index;
    uint8_t frame_count;
    uint8_t min_repeats;
    TxPhase phase;
    volatile bool keep_going;
    volatile bool force_stop;
} TxState;

typedef struct {
    uint32_t sr_hi;
    uint64_t sr_lo;
    uint32_t prev_dur;
    bool has_prev;
} RxTrack;

typedef struct {
    RxTrack norm;
    RxTrack inv;
    volatile uint8_t packet[11];
    volatile bool packet_ready;
} RxState;

typedef struct {
    const SubGhzDevice* device;
    bool is_external;
    bool otg_enabled_by_app;
    bool tx_active;
    bool tx_blocked;
    bool rx_active;
    TxState tx;
    RxState rx;
} CollarRadio;

void collar_radio_init(CollarRadio* radio);
void collar_radio_deinit(CollarRadio* radio);

bool collar_radio_select_internal(CollarRadio* radio);
bool collar_radio_select_external(CollarRadio* radio);

void collar_radio_build_packet(
    uint32_t remote_id,
    uint8_t channel,
    uint8_t cmd_code,
    uint8_t level,
    uint8_t seq,
    uint8_t out[11]);

bool collar_radio_start_tx(
    CollarRadio* radio,
    const uint8_t packet[11],
    uint8_t min_repeats,
    bool hold_mode);
void collar_radio_request_stop_tx(CollarRadio* radio);
bool collar_radio_is_tx_complete(const CollarRadio* radio);
void collar_radio_finish_tx(CollarRadio* radio);
void collar_radio_force_stop_tx(CollarRadio* radio);

bool collar_radio_start_rx(CollarRadio* radio);
void collar_radio_stop_rx(CollarRadio* radio);
bool collar_radio_poll_rx_packet(CollarRadio* radio, uint8_t out[11]);
int collar_radio_get_rssi(const CollarRadio* radio);
