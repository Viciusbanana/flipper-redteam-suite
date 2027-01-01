/**
 * @file roe_shared.c
 * Implementacion del contrato de autorizacion compartido (ver roe_shared.h).
 */
#include "roe_shared.h"
#include <string.h>
#include <stdlib.h>

const char* roe_family_name(RoeFamily family) {
    switch(family) {
    case RoeFamilyNfc:
        return "Acceso NFC/RFID";
    case RoeFamilyHid:
        return "Puesto / HID";
    case RoeFamilySubghz:
        return "Sub-GHz";
    case RoeFamilyWifi:
        return "Wi-Fi/BLE";
    case RoeFamilyHardware:
        return "Hardware GPIO";
    default:
        return "?";
    }
}

/* clave corta usada en el fichero para cada familia */
static const char* roe_family_key(RoeFamily family) {
    switch(family) {
    case RoeFamilyNfc:
        return "nfc";
    case RoeFamilyHid:
        return "hid";
    case RoeFamilySubghz:
        return "subghz";
    case RoeFamilyWifi:
        return "wifi";
    case RoeFamilyHardware:
        return "hw";
    default:
        return "x";
    }
}

void roe_state_default(RoeState* state) {
    memset(state, 0, sizeof(RoeState));
    state->armed = false;
    state->phase_active = false;
    strncpy(state->client, "(sin cliente)", ROE_CLIENT_LEN - 1);
    state->folder[0] = '\0';
    for(size_t i = 0; i < RoeFamilyCount; i++) {
        state->family_enabled[i] = false;
    }
}

/* ---- parser muy simple key=value, una clave por linea ---- */

static int roe_parse_int(const char* buf, const char* key, int def) {
    char needle[24];
    snprintf(needle, sizeof(needle), "%s=", key);
    const char* p = strstr(buf, needle);
    if(!p) return def;
    p += strlen(needle);
    return atoi(p);
}

static void roe_parse_str(
    const char* buf,
    const char* key,
    char* out,
    size_t out_len,
    const char* def) {
    char needle[24];
    snprintf(needle, sizeof(needle), "%s=", key);
    const char* p = strstr(buf, needle);
    if(!p) {
        strncpy(out, def, out_len - 1);
        out[out_len - 1] = '\0';
        return;
    }
    p += strlen(needle);
    size_t i = 0;
    while(*p && *p != '\n' && *p != '\r' && i < out_len - 1) {
        out[i++] = *p++;
    }
    out[i] = '\0';
}

bool roe_load(Storage* storage, RoeState* state) {
    roe_state_default(state);

    if(!storage_file_exists(storage, ROE_CONF)) {
        return false;
    }

    File* file = storage_file_alloc(storage);
    bool ok = false;
    if(storage_file_open(file, ROE_CONF, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char buf[512];
        size_t n = storage_file_read(file, buf, sizeof(buf) - 1);
        buf[n] = '\0';

        state->armed = roe_parse_int(buf, "armed", 0) != 0;
        state->phase_active = roe_parse_int(buf, "phase_active", 0) != 0;
        roe_parse_str(buf, "client", state->client, ROE_CLIENT_LEN, "(sin cliente)");
        roe_parse_str(buf, "folder", state->folder, ROE_FOLDER_LEN, "");
        for(size_t i = 0; i < RoeFamilyCount; i++) {
            state->family_enabled[i] = roe_parse_int(buf, roe_family_key(i), 0) != 0;
        }
        ok = true;
    }
    storage_file_close(file);
    storage_file_free(file);
    return ok;
}

bool roe_save(Storage* storage, const RoeState* state) {
    storage_simply_mkdir(storage, ROE_DIR);

    File* file = storage_file_alloc(storage);
    bool ok = false;
    if(storage_file_open(file, ROE_CONF, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        FuriString* out = furi_string_alloc();
        furi_string_printf(
            out,
            "armed=%d\n"
            "phase_active=%d\n"
            "client=%s\n"
            "folder=%s\n",
            state->armed ? 1 : 0,
            state->phase_active ? 1 : 0,
            state->client,
            state->folder);
        for(size_t i = 0; i < RoeFamilyCount; i++) {
            furi_string_cat_printf(
                out, "%s=%d\n", roe_family_key(i), state->family_enabled[i] ? 1 : 0);
        }
        size_t len = furi_string_size(out);
        ok = (storage_file_write(file, furi_string_get_cstr(out), len) == len);
        furi_string_free(out);
    }
    storage_file_close(file);
    storage_file_free(file);
    return ok;
}

bool roe_action_allowed(const RoeState* state, RoeFamily family) {
    if(!state->armed) return false;
    if(!state->phase_active) return false;
    if(family >= RoeFamilyCount) return false;
    return state->family_enabled[family];
}
