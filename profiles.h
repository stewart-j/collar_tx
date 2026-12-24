#pragma once

#include "collar_tx_app.h"
#include <stdbool.h>
#include <stdint.h>

void profiles_init_defaults(
    CollarActiveState* active,
    CollarProfile profiles[PROFILE_COUNT]);

bool profiles_load_sd(
    CollarActiveState* active,
    CollarProfile profiles[PROFILE_COUNT]);

bool profiles_save_sd(
    const CollarActiveState* active,
    const CollarProfile profiles[PROFILE_COUNT]);

unsigned int profiles_count_used(const CollarProfile profiles[PROFILE_COUNT]);

uint8_t profiles_pick_unused_channel(const CollarProfile profiles[PROFILE_COUNT]);
uint32_t profiles_pick_random_id(const CollarProfile profiles[PROFILE_COUNT]);
