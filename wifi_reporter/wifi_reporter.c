/**
 * @file wifi_reporter.c
 * WiFi_Reporter - Familia Wi-Fi/BLE.
 * Lee la salida de escaneo Wi-Fi de la dev board ESP32 por UART (115200) y la
 * VUELCA A FICHERO en la carpeta de la auditoria (wifi_<fecha>.txt), para
 * adjuntarla al informe. Envia un comando de listado pasivo. Solo escucha,
 * no ataca. Requiere ESP32 compatible (p. ej. Marauder).
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include "roe_shared.h"
#include <string.h>

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_rtc.h>
#include <furi_hal_serial.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/widget.h>

#define WR_TAG "WiFiReporter"
#define WR_VIEW 0
#define WR_BAUD 115200
#define WR_SB 1024

static const char WR_CMD[] = "scanap\n";

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Storage* storage;
    Widget* widget;
    FuriStreamBuffer* sb;
    FuriHalSerialHandle* handle;
    File* out;
    bool ok;
    uint32_t bytes;
    char path[ROE_FOLDER_LEN + 32];
    RoeState state;
} WrApp;

static void wr_rx_isr(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    WrApp* app = context;
    if(event & FuriHalSerialRxEventData) {
        while(furi_hal_serial_async_rx_available(handle)) {
            uint8_t b = furi_hal_serial_async_rx(handle);
            furi_stream_buffer_send(app->sb, &b, 1, 0);
        }
    }
}

static void wr_build_path(WrApp* app) {
    roe_load(app->storage, &app->state);
    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);
    const char* base;
    if(app->state.armed && app->state.folder[0]) {
        base = app->state.folder;
    } else {
        base = ROE_DIR;
        storage_simply_mkdir(app->storage, ROE_DIR);
    }
    snprintf(
        app->path,
        sizeof(app->path),
        "%s/wifi_%04u%02u%02u_%02u%02u.txt",
        base,
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute);
}

static void wr_render(WrApp* app) {
    widget_reset(app->widget);
    widget_add_string_element(
        app->widget, 2, 0, AlignLeft, AlignTop, FontSecondary, "WiFi Reporter");
    FuriString* s = furi_string_alloc();
    if(!app->ok) {
        furi_string_cat_printf(s, "ESP32/UART no disponible\no fichero no abierto.");
    } else {
        furi_string_cat_printf(s, "Guardando en:\n%s\n\nRecibido: %lu bytes\nAtras: finalizar", app->path, (unsigned long)app->bytes);
    }
    widget_add_text_box_element(
        app->widget, 0, 12, 128, 52, AlignLeft, AlignTop, furi_string_get_cstr(s), false);
    furi_string_free(s);
}

static void wr_tick(void* context) {
    WrApp* app = context;
    if(!app->ok) return;
    uint8_t tmp[64];
    size_t n = furi_stream_buffer_receive(app->sb, tmp, sizeof(tmp), 0);
    if(!n) return;
    storage_file_write(app->out, tmp, n);
    app->bytes += n;
    wr_render(app);
}

static bool wr_navigation_cb(void* context) {
    UNUSED(context);
    return false;
}

int32_t wifi_reporter_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(WR_TAG, "WiFi_Reporter iniciado");

    WrApp* app = malloc(sizeof(WrApp));
    memset(app, 0, sizeof(WrApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->sb = furi_stream_buffer_alloc(WR_SB, 1);
    app->bytes = 0;
    app->ok = false;

    wr_build_path(app);
    app->out = storage_file_alloc(app->storage);
    bool file_ok = storage_file_open(app->out, app->path, FSAM_WRITE, FSOM_CREATE_ALWAYS);

    app->widget = widget_alloc();
    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, wr_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, wr_tick, 150);
    view_dispatcher_add_view(app->view_dispatcher, WR_VIEW, widget_get_view(app->widget));

    app->handle = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);
    if(app->handle && file_ok) {
        furi_hal_serial_init(app->handle, WR_BAUD);
        furi_hal_serial_async_rx_start(app->handle, wr_rx_isr, app, false);
        furi_hal_serial_tx(app->handle, (const uint8_t*)WR_CMD, strlen(WR_CMD));
        app->ok = true;
    }
    wr_render(app);
    view_dispatcher_switch_to_view(app->view_dispatcher, WR_VIEW);
    view_dispatcher_run(app->view_dispatcher);

    if(app->handle) {
        furi_hal_serial_async_rx_stop(app->handle);
        furi_hal_serial_deinit(app->handle);
        furi_hal_serial_control_release(app->handle);
    }
    storage_file_close(app->out);
    storage_file_free(app->out);

    view_dispatcher_remove_view(app->view_dispatcher, WR_VIEW);
    widget_free(app->widget);
    view_dispatcher_free(app->view_dispatcher);
    furi_stream_buffer_free(app->sb);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
