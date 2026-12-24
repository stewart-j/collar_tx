#pragma once

#include <stdbool.h>
#include <stdint.h>

#define TX_FREQUENCY      433920000UL
#define DEFAULT_REMOTE_ID 0x34C342UL
#define TX_MIN_REPEATS    6
#define TX_PAIR_REPEATS   10

#define CMD_VIBRATE 0x01
#define CMD_SHOCK   0x03
#define CMD_BEEP    0x04

#define PROFILE_COUNT    8
#define PROFILE_NAME_LEN 14
#define TOAST_LEN        32

typedef struct {
    bool used;
    char name[PROFILE_NAME_LEN];
    uint32_t remote_id;
    uint8_t channel;
    uint8_t cmd_code;
    uint8_t level;
    uint8_t seq;
} CollarProfile;

typedef struct {
    uint32_t remote_id;   // 24-bit ID (B6..B8)
    uint8_t channel;      // 0..15 (upper nibble of B5)
    uint8_t cmd_code;     // Normal: 0x1, 0x3, 0x4 | Debug: 0x0..0xF
    uint8_t level_shock;  // Remembered Shock level (Normal: 1..99 | Debug: 0..255)
    uint8_t level_vibrate;// Remembered Vibrate level (Normal: 0..16 | Debug: 0..255)
    uint8_t level_beep;   // Remembered Beep level (Normal: 1..8 | Debug: 0..255)
    uint8_t level_raw;    // Remembered Raw command level (Debug: 0..255)
    uint8_t seq;          // Rolling/dedup counter (B4)
    bool debug_mode;
} CollarActiveState;

const char* collar_cmd_name(uint8_t code);
const char* collar_cmd_short_name(uint8_t code);
uint8_t collar_cmd_min_level(uint8_t code);
uint8_t collar_cmd_max_level(uint8_t code);
uint8_t collar_step_normal_cmd(uint8_t current, int dir);

uint8_t collar_get_current_level(const CollarActiveState* st);
void collar_set_current_level(CollarActiveState* st, uint8_t level);
bool collar_state_needs_debug(const CollarActiveState* st);
void collar_clamp_state_to_normal(CollarActiveState* st);
