/**
 * @file parking_tag_reader.c
 * Parking_Tag_Reader - Familia Acceso NFC/RFID (enfoque parkings ES).
 * Lee e identifica tarjetas/llaveros 125 kHz (LF) tipicos de parkings y controla
 * de acceso, muestra el UID y valora el riesgo de clonado. SOLO LECTURA.
 * Para el clonado/emulacion como PoC, usar Badge_Risk_Scorer (gated por RoE).
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include "roe_shared.h"
#include <string.h>

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_rtc.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>

#include <lfrfid/lfrfid_worker.h>
#include <lfrfid/protocols/lfrfid_protocols.h>
#include <toolbox/protocols/protocol_dict.h>

#define PT_TAG "ParkingTagReader"
#define PT_VIEW 0
#define PT_EVT_READ 1

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Widget* widget;
    ProtocolDict* dict;
    LFRFIDWorker* worker;
    bool reading;
    ProtocolId protocol;
    RoeState state;
} PtApp;

static void pt_log(PtApp* app, const char* msg) {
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
            line, "[%02u:%02u:%02u] Parking_Tag_Reader: %s\n", dt.hour, dt.minute, dt.second, msg);
        storage_file_write(f, furi_string_get_cstr(line), furi_string_size(line));
        furi_string_free(line);
    }
    storage_file_close(f);
    storage_file_free(f);
    furi_string_free(path);
}

static void pt_read_cb(LFRFIDWorkerReadResult result, ProtocolId protocol, void* context) {
    PtApp* app = context;
    if(result == LFRFIDWorkerReadDone) {
        app->protocol = protocol;
        view_dispatcher_send_custom_event(app->view_dispatcher, PT_EVT_READ);
    }
}

static void pt_render_scan(PtApp* app) {
    widget_reset(app->widget);
    widget_add_string_element(
        app->widget, 64, 8, AlignCenter, AlignTop, FontPrimary, "Parking Tag");
    widget_add_text_box_element(
        app->widget,
        0,
        26,
        128,
        38,
        AlignCenter,
        AlignTop,
        "Acerca el tag 125 kHz\nal lateral del Flipper.\nAtras: salir",
        false);
}

static void pt_render_result(PtApp* app) {
    const char* name = protocol_dict_get_name(app->dict, app->protocol);
    uint8_t data[16];
    size_t n = protocol_dict_get_data_size(app->dict, app->protocol);
    if(n > sizeof(data)) n = sizeof(data);
    protocol_dict_get_data(app->dict, app->protocol, data, n);

    char uid[40];
    size_t pos = 0;
    size_t show = n > 8 ? 8 : n;
    uid[0] = '\0';
    for(size_t i = 0; i < show && pos < sizeof(uid) - 4; i++) {
        pos += snprintf(uid + pos, sizeof(uid) - pos, "%02X ", data[i]);
    }

    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Riesgo: ALTO\e#\n");
    furi_string_cat_printf(s, "Tec: %s\n", name ? name : "LF");
    furi_string_cat_printf(s, "UID: %s\n", uid);
    furi_string_cat_printf(
        s, "\n125 kHz por UID fijo:\nclonable. Prueba el\nclonado en Badge_Risk_\nScorer (gated RoE).");

    widget_reset(app->widget);
    widget_add_text_scroll_element(app->widget, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);

    FuriString* logm = furi_string_alloc();
    furi_string_printf(logm, "Lectura parking %s UID %s", name ? name : "LF", uid);
    pt_log(app, furi_string_get_cstr(logm));
    furi_string_free(logm);
}

static void pt_start(PtApp* app) {
    if(app->reading) return;
    lfrfid_worker_read_start(app->worker, LFRFIDWorkerReadTypeAuto, pt_read_cb, app);
    app->reading = true;
}
static void pt_stop(PtApp* app) {
    if(app->reading) {
        lfrfid_worker_stop(app->worker);
        app->reading = false;
    }
}

static bool pt_custom_cb(void* context, uint32_t event) {
    PtApp* app = context;
    if(event == PT_EVT_READ) {
        pt_stop(app);
        notification_message(app->notifications, &sequence_success);
        pt_render_result(app);
        return true;
    }
    return false;
}

static bool pt_navigation_cb(void* context) {
    PtApp* app = context;
    pt_stop(app);
    return false; /* salir */
}

int32_t parking_tag_reader_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(PT_TAG, "Parking_Tag_Reader iniciado");

    PtApp* app = malloc(sizeof(PtApp));
    memset(app, 0, sizeof(PtApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);

    app->dict = protocol_dict_alloc(lfrfid_protocols, LFRFIDProtocolMax);
    app->worker = lfrfid_worker_alloc(app->dict);
    lfrfid_worker_start_thread(app->worker);

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, pt_navigation_cb);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, pt_custom_cb);

    app->widget = widget_alloc();
    pt_render_scan(app);
    view_dispatcher_add_view(app->view_dispatcher, PT_VIEW, widget_get_view(app->widget));

    view_dispatcher_switch_to_view(app->view_dispatcher, PT_VIEW);
    pt_start(app);
    view_dispatcher_run(app->view_dispatcher);

    pt_stop(app);
    lfrfid_worker_stop_thread(app->worker);
    lfrfid_worker_free(app->worker);
    protocol_dict_free(app->dict);

    view_dispatcher_remove_view(app->view_dispatcher, PT_VIEW);
    widget_free(app->widget);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
