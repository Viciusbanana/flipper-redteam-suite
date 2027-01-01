/**
 * @file printer_port_probe.c
 * Printer_Port_Probe - Familia Hardware/GPIO.
 * Escucha una consola serie expuesta (impresoras, equipos de red, IoT) al
 * baudrate elegido y muestra en pantalla el banner / salida recibida. Util para
 * detectar puertos de consola/debug abiertos en auditoria de infraestructura.
 * SOLO ESCUCHA (no transmite nada).
 * Conexion: TX del objetivo -> RX del Flipper (pin 14), GND comun.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_serial.h>
#include <string.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>

#define PP_TAG "PrinterPortProbe"
#define PP_DISP_LEN 480
#define PP_SB_SIZE 512

typedef enum {
    PpViewMenu,
    PpViewListen,
} PpView;

static const uint32_t pp_bauds[] = {9600, 115200, 57600, 38400, 19200};
#define PP_BAUD_COUNT (sizeof(pp_bauds) / sizeof(pp_bauds[0]))

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Submenu* menu;
    Widget* listen;

    FuriStreamBuffer* sb;
    FuriHalSerialHandle* handle;
    bool listening;
    uint32_t baud;

    PpView current_view;
    char disp[PP_DISP_LEN + 1];
    size_t disp_len;
} PpApp;

static void pp_switch(PpApp* app, PpView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

/* ISR: empuja bytes al stream buffer */
static void pp_rx_isr(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    PpApp* app = context;
    if(event & FuriHalSerialRxEventData) {
        while(furi_hal_serial_async_rx_available(handle)) {
            uint8_t b = furi_hal_serial_async_rx(handle);
            furi_stream_buffer_send(app->sb, &b, 1, 0);
        }
    }
}

/* Anade un caracter al buffer de pantalla (ventana deslizante) */
static void pp_disp_push(PpApp* app, char c) {
    if(app->disp_len >= PP_DISP_LEN) {
        /* desplazar: descartar el primer cuarto para no mover en cada byte */
        size_t drop = PP_DISP_LEN / 4;
        memmove(app->disp, app->disp + drop, app->disp_len - drop);
        app->disp_len -= drop;
    }
    app->disp[app->disp_len++] = c;
    app->disp[app->disp_len] = '\0';
}

static void pp_render(PpApp* app) {
    widget_reset(app->listen);
    FuriString* head = furi_string_alloc();
    furi_string_printf(head, "Escuchando %lu bps", (unsigned long)app->baud);
    widget_add_string_element(
        app->listen, 2, 0, AlignLeft, AlignTop, FontSecondary, furi_string_get_cstr(head));
    furi_string_free(head);
    widget_add_text_box_element(
        app->listen,
        0,
        11,
        128,
        53,
        AlignLeft,
        AlignTop,
        app->disp_len ? app->disp : "(sin datos...)",
        false);
}

static void pp_tick(void* context) {
    PpApp* app = context;
    if(app->current_view != PpViewListen || !app->listening) return;

    uint8_t tmp[64];
    size_t n = furi_stream_buffer_receive(app->sb, tmp, sizeof(tmp), 0);
    if(n == 0) return;
    for(size_t i = 0; i < n; i++) {
        uint8_t b = tmp[i];
        if(b == '\n') {
            pp_disp_push(app, '\n');
        } else if((b >= 0x20 && b <= 0x7E) || b == '\t') {
            pp_disp_push(app, (char)b);
        } else if(b != '\r') {
            pp_disp_push(app, '.');
        }
    }
    pp_render(app);
}

static void pp_start_listen(PpApp* app, uint32_t baud) {
    app->baud = baud;
    app->disp_len = 0;
    app->disp[0] = '\0';
    furi_stream_buffer_reset(app->sb);

    app->handle = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);
    if(!app->handle) {
        app->disp_len = 0;
        const char* msg = "UART ocupado. Cierra\notras apps serie.";
        while(*msg) pp_disp_push(app, *msg++);
        app->listening = false;
        pp_render(app);
        pp_switch(app, PpViewListen);
        return;
    }
    furi_hal_serial_init(app->handle, baud);
    furi_hal_serial_async_rx_start(app->handle, pp_rx_isr, app, false);
    app->listening = true;
    pp_render(app);
    pp_switch(app, PpViewListen);
}

static void pp_stop_listen(PpApp* app) {
    if(app->listening && app->handle) {
        furi_hal_serial_async_rx_stop(app->handle);
        furi_hal_serial_deinit(app->handle);
        furi_hal_serial_control_release(app->handle);
        app->handle = NULL;
    }
    app->listening = false;
}

static void pp_menu_cb(void* context, uint32_t index) {
    PpApp* app = context;
    if(index < PP_BAUD_COUNT) {
        pp_start_listen(app, pp_bauds[index]);
    }
}

static void pp_build_menu(PpApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Printer Port Probe");
    for(size_t i = 0; i < PP_BAUD_COUNT; i++) {
        char lbl[24];
        snprintf(lbl, sizeof(lbl), "Escuchar %lu bps", (unsigned long)pp_bauds[i]);
        submenu_add_item(app->menu, lbl, i, pp_menu_cb, app);
    }
}

static bool pp_navigation_cb(void* context) {
    PpApp* app = context;
    if(app->current_view == PpViewMenu) {
        return false; /* salir */
    }
    pp_stop_listen(app);
    pp_switch(app, PpViewMenu);
    return true;
}

int32_t printer_port_probe_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(PP_TAG, "Printer_Port_Probe iniciado");

    PpApp* app = malloc(sizeof(PpApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->sb = furi_stream_buffer_alloc(PP_SB_SIZE, 1);
    app->handle = NULL;
    app->listening = false;
    app->baud = 0;
    app->current_view = PpViewMenu;
    app->disp_len = 0;
    app->disp[0] = '\0';

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, pp_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, pp_tick, 150);

    app->menu = submenu_alloc();
    app->listen = widget_alloc();
    pp_build_menu(app);

    view_dispatcher_add_view(app->view_dispatcher, PpViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, PpViewListen, widget_get_view(app->listen));

    pp_switch(app, PpViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    pp_stop_listen(app);
    view_dispatcher_remove_view(app->view_dispatcher, PpViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, PpViewListen);
    submenu_free(app->menu);
    widget_free(app->listen);
    view_dispatcher_free(app->view_dispatcher);
    furi_stream_buffer_free(app->sb);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
