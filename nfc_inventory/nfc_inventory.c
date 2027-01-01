/**
 * @file nfc_inventory.c
 * NFC_Inventory - Familia Acceso NFC/RFID.
 * Recorre /ext/nfc, lee cada .nfc y extrae "Device type" y "UID".
 * Genera un indice markdown (nfc_inventory_<fecha>.md) en la carpeta de la
 * auditoria para el informe. SOLO LECTURA de ficheros ya guardados.
 * Momentum dev. Uso bajo contrato / RoE.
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

#define NI_TAG "NfcInventory"
#define NI_DIR "/ext/nfc"
#define NI_MAX_FILES 300

typedef enum { NiViewMenu, NiViewResult } NiView;
typedef enum { NiMenuScan, NiMenuAbout } NiMenuItem;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* menu;
    Widget* result;
    NiView current_view;
    RoeState state;
} NiApp;

static void ni_switch(NiApp* app, NiView v) {
    app->current_view = v;
    view_dispatcher_switch_to_view(app->view_dispatcher, v);
}

static bool ni_find_field(const char* buf, const char* key, char* out, size_t out_len) {
    const char* p = strstr(buf, key);
    if(!p) return false;
    p += strlen(key);
    while(*p == ' ') p++;
    size_t i = 0;
    while(*p && *p != '\n' && *p != '\r' && i < out_len - 1) out[i++] = *p++;
    out[i] = 0;
    return i > 0;
}

static void ni_scan(NiApp* app) {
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
        "%s/nfc_inventory_%04u%02u%02u_%02u%02u.md",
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
            "# Inventario NFC\n\nCarpeta origen: %s\n\n| Fichero | Tipo | UID |\n|---|---|---|\n",
            NI_DIR);
        storage_file_write(out, furi_string_get_cstr(hdr), furi_string_size(hdr));
        furi_string_free(hdr);
    }

    uint32_t total = 0;
    File* dir = storage_file_alloc(app->storage);
    if(storage_dir_open(dir, NI_DIR)) {
        FileInfo info;
        char name[128];
        while(storage_dir_read(dir, &info, name, sizeof(name)) && total < NI_MAX_FILES) {
            if(info.flags & FSF_DIRECTORY) continue;
            size_t nl = strlen(name);
            if(nl < 5 || strcmp(name + nl - 4, ".nfc") != 0) continue;

            char full[160];
            snprintf(full, sizeof(full), "%s/%s", NI_DIR, name);
            File* f = storage_file_alloc(app->storage);
            char type[40] = "n/d";
            char uid[48] = "n/d";
            if(storage_file_open(f, full, FSAM_READ, FSOM_OPEN_EXISTING)) {
                char buf[512];
                size_t n = storage_file_read(f, buf, sizeof(buf) - 1);
                buf[n] = 0;
                ni_find_field(buf, "Device type:", type, sizeof(type));
                ni_find_field(buf, "UID:", uid, sizeof(uid));
                storage_file_close(f);
            }
            storage_file_free(f);
            total++;

            if(out_ok) {
                FuriString* row = furi_string_alloc();
                furi_string_printf(row, "| %s | %s | %s |\n", name, type, uid);
                storage_file_write(out, furi_string_get_cstr(row), furi_string_size(row));
                furi_string_free(row);
            }
        }
        storage_dir_close(dir);
    }
    storage_file_free(dir);
    if(out_ok) storage_file_close(out);
    storage_file_free(out);

    FuriString* s = furi_string_alloc();
    if(total == 0) {
        furi_string_cat_printf(s, "\e#Sin .nfc\e#\nNo hay tarjetas en\n%s", NI_DIR);
        notification_message(app->notifications, &sequence_blink_yellow_100);
    } else {
        furi_string_cat_printf(s, "\e#Inventario listo\e#\n");
        furi_string_cat_printf(s, "Tarjetas: %lu\n\n", (unsigned long)total);
        furi_string_cat_printf(s, "Guardado:\n%s", out_ok ? out_path : "(no se pudo escribir)");
        notification_message(app->notifications, &sequence_success);
    }
    widget_reset(app->result);
    widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void ni_menu_cb(void* context, uint32_t index) {
    NiApp* app = context;
    if(index == NiMenuScan) {
        ni_scan(app);
    } else {
        widget_reset(app->result);
        widget_add_text_scroll_element(
            app->result,
            0,
            0,
            128,
            64,
            "\e#NFC Inventory\e#\nCataloga los .nfc de\n/ext/nfc (tipo y UID)\nen un indice .md.\nSolo lectura.");
    }
    ni_switch(app, NiViewResult);
}

static void ni_build_menu(NiApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "NFC Inventory");
    submenu_add_item(app->menu, "Generar inventario", NiMenuScan, ni_menu_cb, app);
    submenu_add_item(app->menu, "Acerca de", NiMenuAbout, ni_menu_cb, app);
}

static bool ni_navigation_cb(void* context) {
    NiApp* app = context;
    if(app->current_view == NiViewMenu) return false;
    ni_switch(app, NiViewMenu);
    return true;
}

int32_t nfc_inventory_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(NI_TAG, "NFC_Inventory iniciado");

    NiApp* app = malloc(sizeof(NiApp));
    memset(app, 0, sizeof(NiApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = NiViewMenu;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, ni_navigation_cb);

    app->menu = submenu_alloc();
    app->result = widget_alloc();
    ni_build_menu(app);
    view_dispatcher_add_view(app->view_dispatcher, NiViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, NiViewResult, widget_get_view(app->result));

    ni_switch(app, NiViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, NiViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, NiViewResult);
    submenu_free(app->menu);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
