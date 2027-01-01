/**
 * @file sub_catalog.c
 * Sub_Catalog - Familia Sub-GHz.
 * Recorre /ext/subghz, lee cada .sub y extrae Frequency y Protocol.
 * Clasifica como FIJO (replicable) o RODANTE (no replicable) y genera un
 * indice markdown (sub_catalog_<fecha>.md) en la carpeta de la auditoria.
 * SOLO LECTURA de ficheros ya guardados. Momentum dev. Uso bajo contrato / RoE.
 */

#include "roe_shared.h"
#include <string.h>

#include <furi.h>
#include <furi_hal_rtc.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>

#define SC_TAG "SubCatalog"
#define SC_DIR "/ext/subghz"
#define SC_MAX_FILES 200

/* Protocolos de codigo rodante conocidos (no replicables por simple captura) */
static const char* sc_rolling[] = {
    "KeeLoq",
    "Keeloq",
    "AN-Motors",
    "Alutech",
    "Nice FloR",
    "CAME Atomo",
    "Somfy",
    "Star Line",
    "Security+ 2.0",
    "Hormann",
};
#define SC_ROLLING_COUNT (sizeof(sc_rolling) / sizeof(sc_rolling[0]))

typedef enum { ScViewMenu, ScViewResult } ScView;
typedef enum { ScMenuScan, ScMenuAbout } ScMenuItem;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* menu;
    Widget* result;
    ScView current_view;
    RoeState state;
} ScApp;

static void sc_switch(ScApp* app, ScView v) {
    app->current_view = v;
    view_dispatcher_switch_to_view(app->view_dispatcher, v);
}

/* Busca una clave "Key:" al inicio de una linea del fichero y copia su valor */
static bool sc_find_field(const char* buf, const char* key, char* out, size_t out_len) {
    const char* p = strstr(buf, key);
    if(!p) return false;
    p += strlen(key);
    while(*p == ' ') p++;
    size_t i = 0;
    while(*p && *p != '\n' && *p != '\r' && i < out_len - 1) out[i++] = *p++;
    out[i] = 0;
    return i > 0;
}

static bool sc_is_rolling(const char* proto) {
    for(size_t i = 0; i < SC_ROLLING_COUNT; i++) {
        if(strstr(proto, sc_rolling[i])) return true;
    }
    return false;
}

static void sc_scan(ScApp* app) {
    roe_load(app->storage, &app->state);
    const char* base;
    if(app->state.armed && app->state.folder[0]) {
        base = app->state.folder;
    } else {
        base = ROE_DIR;
        storage_simply_mkdir(app->storage, ROE_DIR);
    }

    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);
    char out_path[ROE_FOLDER_LEN + 40];
    snprintf(
        out_path,
        sizeof(out_path),
        "%s/sub_catalog_%04u%02u%02u_%02u%02u.md",
        base,
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute);

    File* out = storage_file_alloc(app->storage);
    bool out_ok = storage_file_open(out, out_path, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(out_ok) {
        FuriString* hdr = furi_string_alloc();
        furi_string_printf(
            hdr,
            "# Catalogo Sub-GHz\n\nCarpeta origen: %s\n\n| Fichero | Frecuencia | Protocolo | Tipo |\n|---|---|---|---|\n",
            SC_DIR);
        storage_file_write(out, furi_string_get_cstr(hdr), furi_string_size(hdr));
        furi_string_free(hdr);
    }

    uint32_t total = 0, rolling = 0, fixed = 0;
    File* dir = storage_file_alloc(app->storage);
    if(storage_dir_open(dir, SC_DIR)) {
        FileInfo info;
        char name[128];
        while(storage_dir_read(dir, &info, name, sizeof(name)) && total < SC_MAX_FILES) {
            if(info.flags & FSF_DIRECTORY) continue;
            size_t nl = strlen(name);
            if(nl < 5 || strcmp(name + nl - 4, ".sub") != 0) continue;

            char full[160];
            snprintf(full, sizeof(full), "%s/%s", SC_DIR, name);
            File* f = storage_file_alloc(app->storage);
            char freq[24] = "n/d";
            char proto[40] = "n/d";
            if(storage_file_open(f, full, FSAM_READ, FSOM_OPEN_EXISTING)) {
                char buf[512];
                size_t n = storage_file_read(f, buf, sizeof(buf) - 1);
                buf[n] = 0;
                sc_find_field(buf, "Frequency:", freq, sizeof(freq));
                sc_find_field(buf, "Protocol:", proto, sizeof(proto));
                storage_file_close(f);
            }
            storage_file_free(f);

            bool roll = sc_is_rolling(proto);
            if(roll)
                rolling++;
            else
                fixed++;
            total++;

            if(out_ok) {
                FuriString* row = furi_string_alloc();
                furi_string_printf(
                    row,
                    "| %s | %s Hz | %s | %s |\n",
                    name,
                    freq,
                    proto,
                    roll ? "RODANTE (no replicable)" : "fijo");
                storage_file_write(out, furi_string_get_cstr(row), furi_string_size(row));
                furi_string_free(row);
            }
        }
        storage_dir_close(dir);
    }
    storage_file_free(dir);
    if(out_ok) {
        storage_file_close(out);
    }
    storage_file_free(out);

    FuriString* s = furi_string_alloc();
    if(total == 0) {
        furi_string_cat_printf(s, "\e#Sin .sub\e#\nNo hay capturas en\n%s", SC_DIR);
        notification_message(app->notifications, &sequence_blink_yellow_100);
    } else {
        furi_string_cat_printf(s, "\e#Catalogo listo\e#\n");
        furi_string_cat_printf(s, "Ficheros: %lu\n", (unsigned long)total);
        furi_string_cat_printf(s, "Fijos: %lu\n", (unsigned long)fixed);
        furi_string_cat_printf(s, "Rodantes: %lu\n\n", (unsigned long)rolling);
        furi_string_cat_printf(s, "Guardado:\n%s", out_ok ? out_path : "(no se pudo escribir)");
        notification_message(app->notifications, &sequence_success);
    }
    widget_reset(app->result);
    widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void sc_menu_cb(void* context, uint32_t index) {
    ScApp* app = context;
    if(index == ScMenuScan) {
        sc_scan(app);
    } else {
        widget_reset(app->result);
        widget_add_text_scroll_element(
            app->result,
            0,
            0,
            128,
            64,
            "\e#Sub Catalog\e#\nIndexa los .sub de\n/ext/subghz y marca\ncuales son rodantes\n(no replicables).\nSolo lectura.");
    }
    sc_switch(app, ScViewResult);
}

static void sc_build_menu(ScApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Sub Catalog");
    submenu_add_item(app->menu, "Generar indice", ScMenuScan, sc_menu_cb, app);
    submenu_add_item(app->menu, "Acerca de", ScMenuAbout, sc_menu_cb, app);
}

static bool sc_navigation_cb(void* context) {
    ScApp* app = context;
    if(app->current_view == ScViewMenu) return false;
    sc_switch(app, ScViewMenu);
    return true;
}

int32_t sub_catalog_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(SC_TAG, "Sub_Catalog iniciado");

    ScApp* app = malloc(sizeof(ScApp));
    memset(app, 0, sizeof(ScApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = ScViewMenu;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, sc_navigation_cb);

    app->menu = submenu_alloc();
    app->result = widget_alloc();
    sc_build_menu(app);
    view_dispatcher_add_view(app->view_dispatcher, ScViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, ScViewResult, widget_get_view(app->result));

    sc_switch(app, ScViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, ScViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, ScViewResult);
    submenu_free(app->menu);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
