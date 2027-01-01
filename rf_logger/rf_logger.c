/**
 * @file rf_logger.c
 * RF_Logger - Familia Sub-GHz.
 * Escaneo EN VIVO de RSSI en las bandas ISM europeas (433/868 MHz) para ver
 * dónde hay actividad RF. SOLO RECEPCION: configura la radio en RX y lee el
 * nivel de señal; nunca transmite.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/widget.h>

#include <lib/subghz/devices/devices.h>

#define RL_TAG "RFLogger"
#define RL_VIEW 0

/* Frecuencias ISM habituales en Europa (Hz) */
static const uint32_t rl_freqs[] = {
    433920000,
    434775000,
    868350000,
    868950000,
};
#define RL_FREQ_COUNT (sizeof(rl_freqs) / sizeof(rl_freqs[0]))

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Widget* widget;
    const SubGhzDevice* dev;
    bool radio_ok;
    float rssi[RL_FREQ_COUNT];
} RlApp;

static void rl_scan(RlApp* app) {
    if(!app->radio_ok) return;
    for(size_t i = 0; i < RL_FREQ_COUNT; i++) {
        if(!subghz_devices_is_frequency_valid(app->dev, rl_freqs[i])) {
            app->rssi[i] = 0.0f;
            continue;
        }
        subghz_devices_set_frequency(app->dev, rl_freqs[i]);
        subghz_devices_set_rx(app->dev);
        furi_delay_ms(4);
        app->rssi[i] = subghz_devices_get_rssi(app->dev);
        subghz_devices_idle(app->dev);
    }
}

static void rl_render(RlApp* app) {
    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#RF Logger\e#  (solo RX)\n");

    if(!app->radio_ok) {
        furi_string_cat_printf(s, "\nNo se pudo iniciar la\nradio. Cierra otras apps\nSub-GHz y reintenta.");
    } else {
        /* localizar el pico */
        size_t peak = 0;
        for(size_t i = 1; i < RL_FREQ_COUNT; i++) {
            if(app->rssi[i] > app->rssi[peak]) peak = i;
        }
        for(size_t i = 0; i < RL_FREQ_COUNT; i++) {
            furi_string_cat_printf(
                s,
                "%s%lu.%02lu MHz: %d dBm\n",
                (i == peak) ? ">" : " ",
                (unsigned long)(rl_freqs[i] / 1000000),
                (unsigned long)((rl_freqs[i] % 1000000) / 10000),
                (int)app->rssi[i]);
        }
        furi_string_cat_printf(s, "\n> = banda mas activa");
    }

    widget_reset(app->widget);
    widget_add_text_scroll_element(app->widget, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void rl_tick(void* context) {
    RlApp* app = context;
    rl_scan(app);
    rl_render(app);
}

static bool rl_navigation_cb(void* context) {
    UNUSED(context);
    return false;
}

int32_t rf_logger_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(RL_TAG, "RF_Logger iniciado");

    RlApp* app = malloc(sizeof(RlApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->widget = widget_alloc();
    for(size_t i = 0; i < RL_FREQ_COUNT; i++) app->rssi[i] = 0.0f;

    /* Inicializar la radio interna CC1101 via la API de dispositivos */
    subghz_devices_init();
    app->dev = subghz_devices_get_by_name("cc1101_int");
    app->radio_ok = false;
    if(app->dev && subghz_devices_begin(app->dev)) {
        subghz_devices_reset(app->dev);
        subghz_devices_load_preset(app->dev, FuriHalSubGhzPresetOok650Async, NULL);
        app->radio_ok = true;
    }

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, rl_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, rl_tick, 300);
    view_dispatcher_add_view(app->view_dispatcher, RL_VIEW, widget_get_view(app->widget));

    rl_render(app);
    view_dispatcher_switch_to_view(app->view_dispatcher, RL_VIEW);
    view_dispatcher_run(app->view_dispatcher);

    if(app->radio_ok) {
        subghz_devices_idle(app->dev);
        subghz_devices_sleep(app->dev);
        subghz_devices_end(app->dev);
    }
    subghz_devices_deinit();

    view_dispatcher_remove_view(app->view_dispatcher, RL_VIEW);
    widget_free(app->widget);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
