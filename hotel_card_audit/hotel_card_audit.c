/**
 * @file hotel_card_audit.c
 * Hotel_Card_Audit - Familia Acceso NFC/RFID (enfoque hoteles ES).
 * Las llaves de hotel suelen ser MIFARE 13.56 MHz, aunque algunas cadenas usan
 * 125 kHz. Esta app:
 *   - Lee 125 kHz (LF) y clasifica la credencial (solo lectura).
 *   - Para 13.56 MHz, lanza la app NFC nativa (probada) para leer/clasificar
 *     MIFARE y detectar claves por defecto.
 * No reimplementa el stack MIFARE. Uso exclusivo bajo contrato / RoE.
 * Firmware objetivo: Momentum dev.
 */

#include "roe_shared.h"
#include <string.h>

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_rtc.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <loader/loader.h>

#include <lfrfid/lfrfid_worker.h>
#include <lfrfid/protocols/lfrfid_protocols.h>
#include <toolbox/protocols/protocol_dict.h>

#define HC_TAG "HotelCardAudit"
#define HC_EVT_READ 1

typedef enum {
    HcViewMenu,
    HcViewScan,
    HcViewResult,
} HcView;

typedef enum {
    HcMenuLf,
    HcMenuNfc,
    HcMenuAbout,
} HcMenuItem;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* menu;
    Widget* scan;
    Widget* result;
    ProtocolDict* dict;
    LFRFIDWorker* worker;
    bool reading;
    ProtocolId protocol;
    HcView current_view;
    RoeState state;
} HcApp;

static void hc_switch(HcApp* app, HcView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

static void hc_log(HcApp* app, const char* msg) {
    roe_load(app->storage, &app->state);
    if(!app->state.armed || app->state.folder[0] == '\0') return;
    FuriString* path = furi_string_alloc();
    furi_string_printf(path, "%s/engagement.log", app->state.folder);
    File* f = storage_file_alloc(app->storage);
    if(storage_file_open(f, furi_string_get_cstr(path), FSAM_WRITE, FSOM_OPEN_APPEND)) {
        DateTime dt;
        furi_hal_rtc_get_datetime(&dt);
        FuriString* line = furi_string_alloc();
        furi_string_printf(
            line, "[%02u:%02u:%02u] Hotel_Card_Audit: %s\n", dt.hour, dt.minute, dt.second, msg);
        storage_file_write(f, furi_string_get_cstr(line), furi_string_size(line));
        furi_string_free(line);
    }
    storage_file_close(f);
    storage_file_free(f);
    furi_string_free(path);
}

static void hc_read_cb(LFRFIDWorkerReadResult result, ProtocolId protocol, void* context) {
    HcApp* app = context;
    if(result == LFRFIDWorkerReadDone) {
        app->protocol = protocol;
        view_dispatcher_send_custom_event(app->view_dispatcher, HC_EVT_READ);
    }
}

static void hc_render_scan(HcApp* app) {
    widget_reset(app->scan);
    widget_add_string_element(app->scan, 64, 8, AlignCenter, AlignTop, FontPrimary, "Leyendo LF");
    widget_add_text_box_element(
        app->scan,
        0,
        26,
        128,
        38,
        AlignCenter,
        AlignTop,
        "Acerca la llave 125 kHz.\nSi es MIFARE, usa\n'Analizar MIFARE'.\nAtras: volver",
        false);
}

static void hc_render_result(HcApp* app) {
    const char* name = protocol_dict_get_name(app->dict, app->protocol);
    uint8_t data[16];
    size_t n = protocol_dict_get_data_size(app->dict, app->protocol);
    if(n > sizeof(data)) n = sizeof(data);
    protocol_dict_get_data(app->dict, app->protocol, data, n);
    char uid[40];
    size_t pos = 0, show = n > 8 ? 8 : n;
    uid[0] = '\0';
    for(size_t i = 0; i < show && pos < sizeof(uid) - 4; i++)
        pos += snprintf(uid + pos, sizeof(uid) - pos, "%02X ", data[i]);

    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Llave LF detectada\e#\n");
    furi_string_cat_printf(s, "Tec: %s\n", name ? name : "LF");
    furi_string_cat_printf(s, "UID: %s\n", uid);
    furi_string_cat_printf(s, "\nLF por UID: clonable.\nRiesgo: ALTO.");
    widget_reset(app->result);
    widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);

    FuriString* logm = furi_string_alloc();
    furi_string_printf(logm, "Llave hotel LF %s UID %s", name ? name : "LF", uid);
    hc_log(app, furi_string_get_cstr(logm));
    furi_string_free(logm);

    hc_switch(app, HcViewResult);
}

static void hc_start_lf(HcApp* app) {
    if(!app->reading) {
        lfrfid_worker_read_start(app->worker, LFRFIDWorkerReadTypeAuto, hc_read_cb, app);
        app->reading = true;
    }
}
static void hc_stop_lf(HcApp* app) {
    if(app->reading) {
        lfrfid_worker_stop(app->worker);
        app->reading = false;
    }
}

static void hc_menu_cb(void* context, uint32_t index) {
    HcApp* app = context;
    if(index == HcMenuLf) {
        hc_render_scan(app);
        hc_switch(app, HcViewScan);
        hc_start_lf(app);
    } else if(index == HcMenuNfc) {
        hc_log(app, "Handoff a app NFC nativa (MIFARE)");
        notification_message(app->notifications, &sequence_single_vibro);
        Loader* loader = furi_record_open(RECORD_LOADER);
        loader_enqueue_launch(loader, "NFC", NULL, LoaderDeferredLaunchFlagGui);
        furi_record_close(RECORD_LOADER);
        view_dispatcher_stop(app->view_dispatcher);
    } else if(index == HcMenuAbout) {
        widget_reset(app->result);
        widget_add_text_scroll_element(
            app->result,
            0,
            0,
            128,
            64,
            "\e#Hotel Card Audit\e#\n\nLee 125 kHz (LF) o lanza\nla app NFC nativa para\nMIFARE 13.56. La mayoria\nde llaves de hotel son\nMIFARE: usa esa opcion.\nSolo lectura/analisis.");
        hc_switch(app, HcViewResult);
    }
}

static void hc_build_menu(HcApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Hotel Card Audit");
    submenu_add_item(app->menu, "Leer 125 kHz (LF)", HcMenuLf, hc_menu_cb, app);
    submenu_add_item(app->menu, "Analizar MIFARE (NFC)", HcMenuNfc, hc_menu_cb, app);
    submenu_add_item(app->menu, "Acerca de", HcMenuAbout, hc_menu_cb, app);
}

static bool hc_custom_cb(void* context, uint32_t event) {
    HcApp* app = context;
    if(event == HC_EVT_READ) {
        hc_stop_lf(app);
        notification_message(app->notifications, &sequence_success);
        hc_render_result(app);
        return true;
    }
    return false;
}

static bool hc_navigation_cb(void* context) {
    HcApp* app = context;
    if(app->current_view == HcViewMenu) return false;
    hc_stop_lf(app);
    hc_switch(app, HcViewMenu);
    return true;
}

int32_t hotel_card_audit_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(HC_TAG, "Hotel_Card_Audit iniciado");

    HcApp* app = malloc(sizeof(HcApp));
    memset(app, 0, sizeof(HcApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = HcViewMenu;

    app->dict = protocol_dict_alloc(lfrfid_protocols, LFRFIDProtocolMax);
    app->worker = lfrfid_worker_alloc(app->dict);
    lfrfid_worker_start_thread(app->worker);

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, hc_navigation_cb);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, hc_custom_cb);

    app->menu = submenu_alloc();
    app->scan = widget_alloc();
    app->result = widget_alloc();
    hc_build_menu(app);

    view_dispatcher_add_view(app->view_dispatcher, HcViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, HcViewScan, widget_get_view(app->scan));
    view_dispatcher_add_view(app->view_dispatcher, HcViewResult, widget_get_view(app->result));

    hc_switch(app, HcViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    hc_stop_lf(app);
    lfrfid_worker_stop_thread(app->worker);
    lfrfid_worker_free(app->worker);
    protocol_dict_free(app->dict);

    view_dispatcher_remove_view(app->view_dispatcher, HcViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, HcViewScan);
    view_dispatcher_remove_view(app->view_dispatcher, HcViewResult);
    submenu_free(app->menu);
    widget_free(app->scan);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
