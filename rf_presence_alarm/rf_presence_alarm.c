/**
 * @file rf_presence_alarm.c
 * RF_Presence_Alarm - Familia Sub-GHz.
 * Vigila UNA frecuencia ISM. Calcula un ruido de fondo (baseline) durante
 * unos segundos y luego avisa (LED rojo + vibracion) cuando el RSSI sube por
 * encima de baseline + margen: alguien ha transmitido cerca.
 * SOLO RECEPCION. No transmite nada. Momentum dev. Uso bajo contrato / RoE.
 */

#include "roe_shared.h"
#include <string.h>

#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <lib/subghz/devices/devices.h>

#define PA_TAG "RFPresenceAlarm"
#define PA_MARGIN_DBM 12.0f /* cuanto hay que superar el ruido para avisar */
#define PA_CALIB_CYCLES 20 /* ciclos de calibracion del ruido de fondo */

typedef struct {
    const char* label;
    uint32_t freq;
} PaFreq;

static const PaFreq pa_freqs[] = {
    {"433.92 MHz (mandos)", 433920000},
    {"434.775 MHz", 434775000},
    {"868.35 MHz", 868350000},
    {"868.95 MHz", 868950000},
};
#define PA_FREQ_COUNT (sizeof(pa_freqs) / sizeof(pa_freqs[0]))

typedef enum { PaViewMenu, PaViewRun } PaView;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Submenu* menu;
    Widget* run;
    const SubGhzDevice* dev;
    bool radio_ok;
    bool watching;
    uint32_t freq;
    const char* freq_label;
    float baseline;
    uint32_t calib_left;
    float last_rssi;
    uint32_t events;
    bool alarm_on;
    PaView current_view;
} PaApp;

static void pa_switch(PaApp* app, PaView v) {
    app->current_view = v;
    view_dispatcher_switch_to_view(app->view_dispatcher, v);
}

static void pa_render(PaApp* app) {
    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Vigilancia RF\e#\n%s\n", app->freq_label);
    if(app->calib_left > 0) {
        furi_string_cat_printf(s, "\nCalibrando ruido... %lu", (unsigned long)app->calib_left);
    } else {
        furi_string_cat_printf(s, "\nRuido: %d dBm\n", (int)app->baseline);
        furi_string_cat_printf(s, "Ahora: %d dBm\n", (int)app->last_rssi);
        furi_string_cat_printf(
            s, "%s  Avisos: %lu", app->alarm_on ? "** ACTIVIDAD **" : "en calma", (unsigned long)app->events);
    }
    furi_string_cat_printf(s, "\nAtras: parar");
    widget_reset(app->run);
    widget_add_text_scroll_element(app->run, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void pa_tick(void* context) {
    PaApp* app = context;
    if(app->current_view != PaViewRun || !app->watching || !app->radio_ok) return;

    subghz_devices_set_frequency(app->dev, app->freq);
    subghz_devices_set_rx(app->dev);
    furi_delay_ms(6);
    float rssi = subghz_devices_get_rssi(app->dev);
    subghz_devices_idle(app->dev);
    app->last_rssi = rssi;

    if(app->calib_left > 0) {
        /* media movil simple del ruido de fondo */
        app->baseline = (app->baseline * 0.8f) + (rssi * 0.2f);
        app->calib_left--;
        pa_render(app);
        return;
    }

    bool active = rssi > (app->baseline + PA_MARGIN_DBM);
    if(active && !app->alarm_on) {
        app->alarm_on = true;
        app->events++;
        notification_message(app->notifications, &sequence_error); /* LED rojo + vibro */
    } else if(!active && app->alarm_on) {
        app->alarm_on = false;
    }
    pa_render(app);
}

static void pa_menu_cb(void* context, uint32_t index) {
    PaApp* app = context;
    if(!app->radio_ok) {
        widget_reset(app->run);
        widget_add_text_scroll_element(
            app->run, 0, 0, 128, 64, "Radio no disponible.\nCierra apps Sub-GHz.");
        pa_switch(app, PaViewRun);
        return;
    }
    app->freq = pa_freqs[index].freq;
    app->freq_label = pa_freqs[index].label;
    app->baseline = -90.0f;
    app->calib_left = PA_CALIB_CYCLES;
    app->last_rssi = -90.0f;
    app->events = 0;
    app->alarm_on = false;
    app->watching = true;
    notification_message(app->notifications, &sequence_single_vibro);
    pa_render(app);
    pa_switch(app, PaViewRun);
}

static void pa_build_menu(PaApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Vigilar frecuencia");
    for(size_t i = 0; i < PA_FREQ_COUNT; i++) {
        submenu_add_item(app->menu, pa_freqs[i].label, i, pa_menu_cb, app);
    }
}

static bool pa_navigation_cb(void* context) {
    PaApp* app = context;
    if(app->current_view == PaViewMenu) return false;
    app->watching = false;
    pa_switch(app, PaViewMenu);
    return true;
}

int32_t rf_presence_alarm_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(PA_TAG, "RF_Presence_Alarm iniciado");

    PaApp* app = malloc(sizeof(PaApp));
    memset(app, 0, sizeof(PaApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->current_view = PaViewMenu;

    subghz_devices_init();
    app->dev = subghz_devices_get_by_name("cc1101_int");
    if(app->dev && subghz_devices_begin(app->dev)) {
        subghz_devices_reset(app->dev);
        subghz_devices_load_preset(app->dev, FuriHalSubGhzPresetOok650Async, NULL);
        app->radio_ok = true;
    }

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, pa_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, pa_tick, 300);

    app->menu = submenu_alloc();
    app->run = widget_alloc();
    pa_build_menu(app);
    view_dispatcher_add_view(app->view_dispatcher, PaViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, PaViewRun, widget_get_view(app->run));

    pa_switch(app, PaViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    if(app->radio_ok) {
        subghz_devices_idle(app->dev);
        subghz_devices_sleep(app->dev);
        subghz_devices_end(app->dev);
    }
    subghz_devices_deinit();

    view_dispatcher_remove_view(app->view_dispatcher, PaViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, PaViewRun);
    submenu_free(app->menu);
    widget_free(app->run);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
