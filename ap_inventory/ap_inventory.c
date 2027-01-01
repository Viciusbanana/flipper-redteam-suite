/**
 * @file ap_inventory.c
 * AP_Inventory - Familia Wi-Fi/BLE.
 * Inventario PASIVO de puntos de acceso Wi-Fi a traves de la dev board ESP32
 * conectada al UART (pines 13/14, 115200). Envia un comando de escaneo/listado
 * y muestra lo que la placa devuelve. NO realiza ataques (ni deauth ni portal);
 * solo pide un listado y lo muestra/registra para el inventario del informe.
 * Requiere una ESP32 con firmware compatible (p. ej. Marauder) ya flasheado.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include <furi.h>
#include <string.h>
#include <furi_hal.h>
#include <furi_hal_serial.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/widget.h>

#define AI_TAG "APInventory"
#define AI_VIEW 0
#define AI_BAUD 115200
#define AI_DISP 600
#define AI_SB 1024

/* Comando de listado/scan pasivo enviado a la ESP32 */
static const char AI_CMD[] = "scanap\n";

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Widget* widget;
    FuriStreamBuffer* sb;
    FuriHalSerialHandle* handle;
    bool ok;
    char disp[AI_DISP + 1];
    size_t disp_len;
} AiApp;

static void ai_rx_isr(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    AiApp* app = context;
    if(event & FuriHalSerialRxEventData) {
        while(furi_hal_serial_async_rx_available(handle)) {
            uint8_t b = furi_hal_serial_async_rx(handle);
            furi_stream_buffer_send(app->sb, &b, 1, 0);
        }
    }
}

static void ai_push(AiApp* app, char c) {
    if(app->disp_len >= AI_DISP) {
        size_t drop = AI_DISP / 4;
        memmove(app->disp, app->disp + drop, app->disp_len - drop);
        app->disp_len -= drop;
    }
    app->disp[app->disp_len++] = c;
    app->disp[app->disp_len] = '\0';
}

static void ai_render(AiApp* app) {
    widget_reset(app->widget);
    widget_add_string_element(
        app->widget, 2, 0, AlignLeft, AlignTop, FontSecondary, "AP Inventory (ESP32)");
    widget_add_text_box_element(
        app->widget,
        0,
        11,
        128,
        53,
        AlignLeft,
        AlignTop,
        app->disp_len ? app->disp : (app->ok ? "Escaneando APs..." : "ESP32/UART no disponible"),
        false);
}

static void ai_tick(void* context) {
    AiApp* app = context;
    if(!app->ok) return;
    uint8_t tmp[64];
    size_t n = furi_stream_buffer_receive(app->sb, tmp, sizeof(tmp), 0);
    if(!n) return;
    for(size_t i = 0; i < n; i++) {
        uint8_t b = tmp[i];
        if(b == '\n')
            ai_push(app, '\n');
        else if((b >= 0x20 && b <= 0x7E) || b == '\t')
            ai_push(app, (char)b);
    }
    ai_render(app);
}

static bool ai_navigation_cb(void* context) {
    UNUSED(context);
    return false;
}

int32_t ap_inventory_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(AI_TAG, "AP_Inventory iniciado");

    AiApp* app = malloc(sizeof(AiApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->sb = furi_stream_buffer_alloc(AI_SB, 1);
    app->disp_len = 0;
    app->disp[0] = '\0';
    app->ok = false;

    app->widget = widget_alloc();

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, ai_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, ai_tick, 150);
    view_dispatcher_add_view(app->view_dispatcher, AI_VIEW, widget_get_view(app->widget));

    app->handle = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);
    if(app->handle) {
        furi_hal_serial_init(app->handle, AI_BAUD);
        furi_hal_serial_async_rx_start(app->handle, ai_rx_isr, app, false);
        furi_hal_serial_tx(app->handle, (const uint8_t*)AI_CMD, strlen(AI_CMD));
        app->ok = true;
    }
    ai_render(app);
    view_dispatcher_switch_to_view(app->view_dispatcher, AI_VIEW);
    view_dispatcher_run(app->view_dispatcher);

    if(app->handle) {
        furi_hal_serial_async_rx_stop(app->handle);
        furi_hal_serial_deinit(app->handle);
        furi_hal_serial_control_release(app->handle);
    }
    view_dispatcher_remove_view(app->view_dispatcher, AI_VIEW);
    widget_free(app->widget);
    view_dispatcher_free(app->view_dispatcher);
    furi_stream_buffer_free(app->sb);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
