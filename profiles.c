#include "profiles.h"

#include <flipper_format/flipper_format.h>
#include <furi.h>
#include <furi_hal_random.h>
#include <storage/storage.h>
#include <stdio.h>
#include <string.h>

#define PROFILES_DIR_ROOT EXT_PATH("apps_data")
#define PROFILES_DIR      EXT_PATH("apps_data/collar_tx")
#define PROFILES_PATH     EXT_PATH("apps_data/collar_tx/profiles.txt")
#define PROFILES_FILETYPE "Collar TX Profiles"
#define PROFILES_VERSION  2

// --- Shared Command & Level Helpers ---

const char* collar_cmd_name(uint8_t code) {
    switch(code) {
    case CMD_SHOCK:
        return "Shock";
    case CMD_VIBRATE:
        return "Vibrate";
    case CMD_BEEP:
        return "Beep";
    default:
        return "Raw";
    }
}

const char* collar_cmd_short_name(uint8_t code) {
    switch(code) {
    case CMD_SHOCK:
        return "Shk";
    case CMD_VIBRATE:
        return "Vib";
    case CMD_BEEP:
        return "Beep";
    default:
        return "Raw";
    }
}

uint8_t collar_cmd_min_level(uint8_t code) {
    return (code == CMD_VIBRATE) ? 0 : 1; // Vibrate supports ultra-low level 0
}

uint8_t collar_cmd_max_level(uint8_t code) {
    switch(code) {
    case CMD_SHOCK:
        return 99;
    case CMD_VIBRATE:
        return 16;
    case CMD_BEEP:
        return 8;
    default:
        return 255;
    }
}

uint8_t collar_step_normal_cmd(uint8_t current, int dir) {
    static const uint8_t cmds[3] = {CMD_SHOCK, CMD_VIBRATE, CMD_BEEP};
    int idx = 2;
    for(int i = 0; i < 3; i++) {
        if(cmds[i] == current) {
            idx = i;
            break;
        }
    }
    return cmds[(idx + dir + 3) % 3];
}

uint8_t collar_get_current_level(const CollarActiveState* st) {
    switch(st->cmd_code) {
    case CMD_SHOCK:
        return st->level_shock;
    case CMD_VIBRATE:
        return st->level_vibrate;
    case CMD_BEEP:
        return st->level_beep;
    default:
        return st->level_raw;
    }
}

void collar_set_current_level(CollarActiveState* st, uint8_t level) {
    switch(st->cmd_code) {
    case CMD_SHOCK:
        st->level_shock = level;
        break;
    case CMD_VIBRATE:
        st->level_vibrate = level;
        break;
    case CMD_BEEP:
        st->level_beep = level;
        break;
    default:
        st->level_raw = level;
        break;
    }
}

bool collar_state_needs_debug(const CollarActiveState* st) {
    // Channels 0..15 are valid in Normal mode; only raw commands or out-of-range levels need Debug
    if(st->cmd_code != CMD_VIBRATE && st->cmd_code != CMD_SHOCK && st->cmd_code != CMD_BEEP) {
        return true;
    }
    uint8_t lvl = collar_get_current_level(st);
    return (lvl < collar_cmd_min_level(st->cmd_code)) ||
           (lvl > collar_cmd_max_level(st->cmd_code));
}

void collar_clamp_state_to_normal(CollarActiveState* st) {
    st->channel &= 0x0F;

    if(st->cmd_code != CMD_VIBRATE && st->cmd_code != CMD_SHOCK && st->cmd_code != CMD_BEEP) {
        st->cmd_code = CMD_BEEP;
    }

    if(st->level_shock < 1) st->level_shock = 1;
    if(st->level_shock > 99) st->level_shock = 99;

    if(st->level_vibrate > 16) st->level_vibrate = 16;

    if(st->level_beep < 1) st->level_beep = 1;
    if(st->level_beep > 8) st->level_beep = 8;
}

// --- Defaults & Pairing Helpers ---

void profiles_init_defaults(
    CollarActiveState* active,
    CollarProfile profiles[PROFILE_COUNT]) {
    memset(active, 0, sizeof(CollarActiveState));
    memset(profiles, 0, sizeof(CollarProfile) * PROFILE_COUNT);

    active->remote_id = DEFAULT_REMOTE_ID;
    active->channel = 2;
    active->cmd_code = CMD_BEEP;
    active->level_shock = 1;
    active->level_vibrate = 1;
    active->level_beep = 1;
    active->level_raw = 1;
    active->seq = 1;
    active->debug_mode = false;
}

unsigned int profiles_count_used(const CollarProfile profiles[PROFILE_COUNT]) {
    unsigned int count = 0;
    for(int i = 0; i < PROFILE_COUNT; i++) {
        if(profiles[i].used) count++;
    }
    return count;
}

uint8_t profiles_pick_unused_channel(const CollarProfile profiles[PROFILE_COUNT]) {
    bool used[16] = {false};
    for(int i = 0; i < PROFILE_COUNT; i++) {
        if(profiles[i].used && profiles[i].channel < 16) {
            used[profiles[i].channel] = true;
        }
    }

    // Prefer channels 3..15 (isolated from OEM CH 1..2 remotes)
    uint8_t free_ch[13];
    uint8_t free_count = 0;
    for(uint8_t ch = 3; ch <= 15; ch++) {
        if(!used[ch]) {
            free_ch[free_count++] = ch;
        }
    }

    if(free_count > 0) {
        return free_ch[furi_hal_random_get() % free_count];
    }
    return (uint8_t)(3 + (furi_hal_random_get() % 13));
}

uint32_t profiles_pick_random_id(const CollarProfile profiles[PROFILE_COUNT]) {
    for(int attempt = 0; attempt < 16; attempt++) {
        uint32_t id = furi_hal_random_get() & 0x00FFFFFFUL;
        if(id == 0x000000UL || id == 0xFFFFFFUL) continue;

        bool collision = false;
        for(int i = 0; i < PROFILE_COUNT; i++) {
            if(profiles[i].used && profiles[i].remote_id == id) {
                collision = true;
                break;
            }
        }
        if(!collision) return id;
    }
    return (furi_hal_random_get() & 0x00FFFFFFUL);
}

// --- SD Card FlipperFormat Persistence ---

static bool ff_write_hex_id(FlipperFormat* ff, const char* key, uint32_t id) {
    uint8_t bytes[3] = {
        (uint8_t)((id >> 16) & 0xFF),
        (uint8_t)((id >> 8) & 0xFF),
        (uint8_t)(id & 0xFF),
    };
    return flipper_format_write_hex(ff, key, bytes, 3);
}

static bool ff_read_hex_id(FlipperFormat* ff, const char* key, uint32_t* out_id) {
    uint8_t bytes[3] = {0};
    flipper_format_rewind(ff);
    if(!flipper_format_read_hex(ff, key, bytes, 3)) return false;
    *out_id = ((uint32_t)bytes[0] << 16) | ((uint32_t)bytes[1] << 8) | (uint32_t)bytes[2];
    return true;
}

static bool ff_read_u32(FlipperFormat* ff, const char* key, uint32_t* out_val) {
    flipper_format_rewind(ff);
    return flipper_format_read_uint32(ff, key, out_val, 1);
}

bool profiles_save_sd(
    const CollarActiveState* active,
    const CollarProfile profiles[PROFILE_COUNT]) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    storage_simply_mkdir(storage, PROFILES_DIR_ROOT);
    storage_simply_mkdir(storage, PROFILES_DIR);

    FlipperFormat* ff = flipper_format_file_alloc(storage);
    bool ok = false;

    do {
        if(!flipper_format_file_open_always(ff, PROFILES_PATH)) break;
        if(!flipper_format_write_header_cstr(ff, PROFILES_FILETYPE, PROFILES_VERSION)) break;

        uint32_t v_ch = active->channel;
        uint32_t v_cmd = active->cmd_code;
        uint32_t v_shk = active->level_shock;
        uint32_t v_vib = active->level_vibrate;
        uint32_t v_beep = active->level_beep;
        uint32_t v_raw = active->level_raw;
        uint32_t v_seq = active->seq;
        uint32_t v_dbg = active->debug_mode ? 1U : 0U;

        if(!ff_write_hex_id(ff, "Active_ID", active->remote_id)) break;
        if(!flipper_format_write_uint32(ff, "Active_CH", &v_ch, 1)) break;
        if(!flipper_format_write_uint32(ff, "Active_CMD", &v_cmd, 1)) break;
        if(!flipper_format_write_uint32(ff, "Active_LVL_SHK", &v_shk, 1)) break;
        if(!flipper_format_write_uint32(ff, "Active_LVL_VIB", &v_vib, 1)) break;
        if(!flipper_format_write_uint32(ff, "Active_LVL_BEEP", &v_beep, 1)) break;
        if(!flipper_format_write_uint32(ff, "Active_LVL_RAW", &v_raw, 1)) break;
        if(!flipper_format_write_uint32(ff, "Active_SEQ", &v_seq, 1)) break;
        if(!flipper_format_write_uint32(ff, "Active_DBG", &v_dbg, 1)) break;

        bool slots_ok = true;
        for(int i = 0; i < PROFILE_COUNT; i++) {
            const CollarProfile* p = &profiles[i];
            if(!p->used) continue;

            char key[28];
            uint32_t s_ch = p->channel;
            uint32_t s_cmd = p->cmd_code;
            uint32_t s_lvl = p->level;
            uint32_t s_seq = p->seq;

            snprintf(key, sizeof(key), "Slot%d_Name", i);
            if(!flipper_format_write_string_cstr(ff, key, p->name)) {
                slots_ok = false;
                break;
            }
            snprintf(key, sizeof(key), "Slot%d_ID", i);
            if(!ff_write_hex_id(ff, key, p->remote_id)) {
                slots_ok = false;
                break;
            }
            snprintf(key, sizeof(key), "Slot%d_CH", i);
            if(!flipper_format_write_uint32(ff, key, &s_ch, 1)) {
                slots_ok = false;
                break;
            }
            snprintf(key, sizeof(key), "Slot%d_CMD", i);
            if(!flipper_format_write_uint32(ff, key, &s_cmd, 1)) {
                slots_ok = false;
                break;
            }
            snprintf(key, sizeof(key), "Slot%d_LVL", i);
            if(!flipper_format_write_uint32(ff, key, &s_lvl, 1)) {
                slots_ok = false;
                break;
            }
            snprintf(key, sizeof(key), "Slot%d_SEQ", i);
            if(!flipper_format_write_uint32(ff, key, &s_seq, 1)) {
                slots_ok = false;
                break;
            }
        }
        if(!slots_ok) break;

        ok = true;
    } while(false);

    flipper_format_free(ff);
    furi_record_close(RECORD_STORAGE);
    return ok;
}

bool profiles_load_sd(
    CollarActiveState* active,
    CollarProfile profiles[PROFILE_COUNT]) {
    Storage* storage = furi_record_open(RECORD_STORAGE);
    FlipperFormat* ff = flipper_format_file_alloc(storage);
    FuriString* ftype = furi_string_alloc();
    FuriString* tmp_name = furi_string_alloc();
    bool ok = false;

    do {
        if(!flipper_format_file_open_existing(ff, PROFILES_PATH)) break;

        uint32_t version = 0;
        if(!flipper_format_read_header(ff, ftype, &version)) break;
        if(furi_string_cmp_str(ftype, PROFILES_FILETYPE) != 0 ||
           (version != 1 && version != PROFILES_VERSION)) {
            break;
        }

        uint32_t val = 0;
        if(ff_read_hex_id(ff, "Active_ID", &val)) active->remote_id = val & 0x00FFFFFFUL;
        if(ff_read_u32(ff, "Active_CH", &val)) active->channel = (uint8_t)(val & 0x0F);
        if(ff_read_u32(ff, "Active_CMD", &val)) active->cmd_code = (uint8_t)(val & 0x0F);
        if(ff_read_u32(ff, "Active_SEQ", &val)) active->seq = (uint8_t)(val & 0xFF);
        if(ff_read_u32(ff, "Active_DBG", &val)) active->debug_mode = (val != 0);

        // v2 per-command levels with v1 fallback
        bool has_v2_levels = false;
        if(ff_read_u32(ff, "Active_LVL_SHK", &val)) {
            active->level_shock = (uint8_t)(val & 0xFF);
            has_v2_levels = true;
        }
        if(ff_read_u32(ff, "Active_LVL_VIB", &val)) {
            active->level_vibrate = (uint8_t)(val & 0xFF);
            has_v2_levels = true;
        }
        if(ff_read_u32(ff, "Active_LVL_BEEP", &val)) {
            active->level_beep = (uint8_t)(val & 0xFF);
            has_v2_levels = true;
        }
        if(ff_read_u32(ff, "Active_LVL_RAW", &val)) {
            active->level_raw = (uint8_t)(val & 0xFF);
        }
        if(!has_v2_levels && ff_read_u32(ff, "Active_LVL", &val)) {
            collar_set_current_level(active, (uint8_t)(val & 0xFF));
        }

        if(!active->debug_mode) {
            collar_clamp_state_to_normal(active);
        }

        for(int i = 0; i < PROFILE_COUNT; i++) {
            char key[28];
            uint32_t id = 0;
            snprintf(key, sizeof(key), "Slot%d_ID", i);
            if(!ff_read_hex_id(ff, key, &id)) continue;

            CollarProfile* p = &profiles[i];
            p->used = true;
            p->remote_id = id & 0x00FFFFFFUL;
            p->channel = 2;
            p->cmd_code = CMD_BEEP;
            p->level = 1;
            p->seq = 1;

            snprintf(key, sizeof(key), "Slot%d_CH", i);
            if(ff_read_u32(ff, key, &val)) p->channel = (uint8_t)(val & 0x0F);
            snprintf(key, sizeof(key), "Slot%d_CMD", i);
            if(ff_read_u32(ff, key, &val)) p->cmd_code = (uint8_t)(val & 0x0F);
            snprintf(key, sizeof(key), "Slot%d_LVL", i);
            if(ff_read_u32(ff, key, &val)) p->level = (uint8_t)(val & 0xFF);
            snprintf(key, sizeof(key), "Slot%d_SEQ", i);
            if(ff_read_u32(ff, key, &val)) p->seq = (uint8_t)(val & 0xFF);

            snprintf(key, sizeof(key), "Slot%d_Name", i);
            flipper_format_rewind(ff);
            if(flipper_format_read_string(ff, key, tmp_name) && !furi_string_empty(tmp_name)) {
                snprintf(p->name, sizeof(p->name), "%s", furi_string_get_cstr(tmp_name));
            } else {
                snprintf(p->name, sizeof(p->name), "%06X", (unsigned int)p->remote_id);
            }
        }

        ok = true;
    } while(false);

    furi_string_free(tmp_name);
    furi_string_free(ftype);
    flipper_format_free(ff);
    furi_record_close(RECORD_STORAGE);
    return ok;
}
