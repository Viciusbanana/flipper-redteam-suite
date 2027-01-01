/**
 * @file baud_hunter.c
 * Baud_Hunter - Familia Hardware/GPIO.
 * Escucha la linea serie (UART, pin 14 = RX del Flipper) y prueba varias
 * velocidades; para cada una cuenta bytes recibidos y cuantos son imprimibles,
 * y estima el baudrate mas probable. SOLO ESCUCHA (no transmite).
 * Conexion: TX del objetivo -> RX del Flipper (pin 14) y GND comun.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_serial.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>

#define BH_TAG "BaudHunter"
#define BH_SAMPLE_MS 350

typedef enum {
    BhViewMenu,
    BhViewResult,
} BhView;

typedef enum {
    BhMenuScan,
    BhMenuAbout,
} BhMenuItem;

static const uint32_t bh_bauds[] = {9600, 115200, 57600, 38400, 19200, 4800, 2400};
#define BH_BAUD_COUNT (sizeof(bh_bauds) / sizeof(bh_bauds[0]))

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Submenu* menu;
    Widget* result;
    BhView current_view;

    /* contadores actualizados desde ISR */
    volatile uint32_t total;
    volatile uint32_t printable;
} BhApp;

/* Callback de RX en contexto de interrupcion: contar bytes */
static void bh_rx_isr(FuriHalSerialHandle* handle, FuriHalSerialRxEvent event, void* context) {
    BhApp* app = context;
    if(event & FuriHalSerialRxEventData) {
        while(furi_hal_serial_async_rx_available(handle)) {
            uint8_t b = furi_hal_serial_async_rx(handle);
            app->total++;
            if((b >= 0x20 && b <= 0x7E) || b == '\r' || b == '\n' || b == '\t') {
                app->printable++;
            }
        }
    }
}

static void bh_switch(BhApp* app, BhView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

static void bh_scan(BhApp* app) {
    FuriHalSerialHandle* handle = furi_hal_serial_control_acquire(FuriHalSerialIdUsart);

    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Baud Hunter\e#\n(TX objetivo -> pin 14)\n\n");

    if(!handle) {
        furi_string_cat_printf(s, "UART ocupado.\nCierra otras apps que\nusen el puerto serie.");
        widget_reset(app->result);
        widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
        furi_string_free(s);
        notification_message(app->notifications, &sequence_error);
        bh_switch(app, BhViewResult);
        return;
    }

    uint32_t best_baud = 0;
    uint32_t best_printable = 0;

    for(size_t i = 0; i < BH_BAUD_COUNT; i++) {
        app->total = 0;
        app->printable = 0;

        furi_hal_serial_init(handle, bh_bauds[i]);
        furi_hal_serial_async_rx_start(handle, bh_rx_isr, app, false);
        furi_delay_ms(BH_SAMPLE_MS);
        furi_hal_serial_async_rx_stop(handle);
        furi_hal_serial_deinit(handle);

        uint32_t tot = app->total;
        uint32_t prt = app->printable;
        furi_string_cat_printf(s, "%6lu: %lu B, %lu impr.\n",
            (unsigned long)bh_bauds[i], (unsigned long)tot, (unsigned long)prt);

        /* mejor candidato: mas bytes imprimibles (con algo de trafico) */
        if(tot >= 3 && prt > best_printable) {
            best_printable = prt;
            best_baud = bh_bauds[i];
        }
    }

    furi_hal_serial_control_release(handle);

    if(best_baud) {
        furi_string_cat_printf(s, "\n\e#Probable: %lu\e#", (unsigned long)best_baud);
        notification_message(app->notifications, &sequence_success);
    } else {
        furi_string_cat_printf(s, "\nSin trafico claro.\nRevisa cableado/GND.");
        notification_message(app->notifications, &sequence_blink_yellow_100);
    }

    widget_reset(app->result);
    widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
    bh_switch(app, BhViewResult);
}

static void bh_menu_cb(void* context, uint32_t index) {
    BhApp* app = context;
    if(index == BhMenuScan) {
        bh_scan(app); /* bloquea ~2.5s mientras muestrea */
    } else if(index == BhMenuAbout) {
        widget_reset(app->result);
        widget_add_text_scroll_element(
            app->result,
            0,
            0,
            128,
            64,
            "\e#Baud Hunter\e#\n\nConecta:\nTX objetivo -> pin 14\nGND -> GND\n\nPulsa Buscar y espera\n~2,5 s. Solo escucha,\nno transmite.");
        bh_switch(app, BhViewResult);
    }
}

static void bh_build_menu(BhApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Baud Hunter");
    submenu_add_item(app->menu, "Buscar baudrate", BhMenuScan, bh_menu_cb, app);
    submenu_add_item(app->menu, "Acerca de", BhMenuAbout, bh_menu_cb, app);
}

static bool bh_navigation_cb(void* context) {
    BhApp* app = context;
    if(app->current_view == BhViewMenu) return false;
    bh_switch(app, BhViewMenu);
    return true;
}

int32_t baud_hunter_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(BH_TAG, "Baud_Hunter iniciado");

    BhApp* app = malloc(sizeof(BhApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->current_view = BhViewMenu;
    app->total = 0;
    app->printable = 0;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, bh_navigation_cb);

    app->menu = submenu_alloc();
    app->result = widget_alloc();
    bh_build_menu(app);

    view_dispatcher_add_view(app->view_dispatcher, BhViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, BhViewResult, widget_get_view(app->result));

    bh_switch(app, BhViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, BhViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, BhViewResult);
    submenu_free(app->menu);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
