/**
 * @file roe_shared.h
 * CONTRATO COMPARTIDO DE AUTORIZACION (Rules of Engagement) para la suite.
 *
 * Toda app de la suite que vaya a ejecutar una accion intrusiva (PoC) DEBE:
 *   1. Llamar a roe_load() al arrancar.
 *   2. Antes de cada PoC, comprobar roe_action_allowed(&state, familia).
 *      Si devuelve false => NO ejecutar; mostrar aviso "fase PASIVA / sin
 *      autorizacion" y permitir solo deteccion/lectura.
 *   3. Registrar la accion con la ruta state.folder (engagement.log).
 *
 * El estado lo administra la app RoE_Guard y se persiste en una ruta fija de
 * la microSD, legible por todas las apps.
 *
 * Copia este par de archivos (roe_shared.h / roe_shared.c) en cada app de la
 * suite para reutilizar el mismo gobierno de autorizacion.
 */
#pragma once

#include <furi.h>
#include <storage/storage.h>

/* Directorio y fichero de estado compartido (ruta absoluta en /ext) */
#define ROE_DIR  "/ext/apps_data/redteam_suite"
#define ROE_CONF ROE_DIR "/roe.conf"

#define ROE_CLIENT_LEN 32
#define ROE_FOLDER_LEN 128

/* Familias de ataque de la suite (coinciden con las 6 carpetas, menos
 * Utilidades que no ejecuta PoC intrusivas). */
typedef enum {
    RoeFamilyNfc, /* Acceso Fisico NFC/RFID */
    RoeFamilyHid, /* Puesto / HID           */
    RoeFamilySubghz, /* Sub-GHz                */
    RoeFamilyWifi, /* Wi-Fi/BLE (ESP32)      */
    RoeFamilyHardware, /* Hardware / IoT GPIO    */
    RoeFamilyCount,
} RoeFamily;

/* Estado de autorizacion vigente */
typedef struct {
    bool armed; /* hay un engagement activo (lo arma Engagement_Mode) */
    bool phase_active; /* false = PASIVA (solo deteccion), true = ACTIVA (PoC) */
    char client[ROE_CLIENT_LEN];
    char folder[ROE_FOLDER_LEN]; /* carpeta de la auditoria para logs */
    bool family_enabled[RoeFamilyCount]; /* PoC intrusiva habilitada por familia */
} RoeState;

/* Nombre legible de la familia */
const char* roe_family_name(RoeFamily family);

/* Estado por defecto: desarmado, pasivo, todo deshabilitado */
void roe_state_default(RoeState* state);

/* Carga el estado desde ROE_CONF. Si no existe, deja el estado por defecto.
 * Devuelve true si se leyo un fichero existente. */
bool roe_load(Storage* storage, RoeState* state);

/* Guarda el estado en ROE_CONF (crea el directorio si hace falta).
 * Devuelve true si se escribio correctamente. */
bool roe_save(Storage* storage, const RoeState* state);

/* REGLA MAESTRA: una accion intrusiva solo esta permitida si hay engagement
 * armado, la fase es ACTIVA y esa familia esta habilitada explicitamente. */
bool roe_action_allowed(const RoeState* state, RoeFamily family);
