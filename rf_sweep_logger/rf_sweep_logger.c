/**
 * @file rf_sweep_logger.c
 * RF_Sweep_Logger - Familia Sub-GHz.
 * Barrido CONTINUO de RSSI en las bandas ISM EU y volcado a CSV
 * (rf_sweep_<fecha>.csv) en la carpeta de la auditoria, para el informe.
 * SOLO RECEPCION. Firmware objetivo: Momentum dev. Uso bajo contrato / RoE.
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
#include <lib/subghz/devices/devices.h>

#define RS_TAG "RFSweepLogger"

static const uint32_t rs_freqs[] = {433420000, 433920000, 434775000, 868350000, 868950000};
#define RS_FREQ_COUNT (sizeof(rs_freqs) / sizeof(rs_freqs[0]))

typedef enum { RsViewMenu, RsViewRun } RsView;
typedef enum { RsMenuStart, RsMenuAbout } RsMenuItem;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* menu;
    Widget* run;
    const SubGhzDevice* dev;
    bool radio_ok;
    File* csv;
    bool logging;
    uint32_t rows;
    char path[ROE_FOLDER_LEN + 40];
    float rssi[RS_FREQ_COUNT];
    RsView current_view;
    RoeState state;
} RsApp;

static void rs_switch(RsApp* app, RsView v) {
    app->current_view = v;
    view_dispatcher_switch_to_view(app->view_dispatcher, v);
}

static void rs_scan(RsApp* app) {
    if(!app->radio_ok) return;
    for(size_t i = 0; i < RS_FREQ_COUNT; i++) {
        if(!subghz_devices_is_frequency_valid(app->dev, rs_freqs[i])) {
            app->rssi[i] = 0;
            continue;
        }
        subghz_devices_set_frequency(app->dev, rs_freqs[i]);
        subghz_devices_set_rx(app->dev);
        furi_delay_ms(4);
        app->rssi[i] = subghz_devices_get_rssi(app->dev);
        subghz_devices_idle(app->dev);
    }
}

static void rs_render(RsApp* app) {
    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Barrido (CSV)\e#\n");
    for(size_t i = 0; i < RS_FREQ_COUNT; i++) {
        furi_string_cat_printf(
            s,
            "%lu.%02lu: %d dBm\n",
            (unsigned long)(rs_freqs[i] / 1000000),
            (unsigned long)((rs_freqs[i] % 1000000) / 10000),
            (int)app->rssi[i]);
    }
    furi_string_cat_printf(s, "\nFilas: %lu  Atras: parar", (unsigned long)app->rows);
    widget_reset(app->run);
    widget_add_text_scroll_element(app->run, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void rs_tick(void* context) {
    RsApp* app = context;
    if(app->current_view != RsViewRun || !app->logging) return;
    rs_scan(app);
    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);
    FuriString* line = furi_string_alloc();
    for(size_t i = 0; i < RS_FREQ_COUNT; i++) {
        furi_string_printf(
            line,
            "%02u:%02u:%02u,%lu,%d\n",
            dt.hour,
            dt.minute,
            dt.second,
            (unsigned long)rs_freqs[i],
            (int)app->rssi[i]);
        storage_file_write(app->csv, furi_string_get_cstr(line), furi_string_size(line));
    }
    furi_string_free(line);
    app->rows++;
    rs_render(app);
}

static void rs_open_csv(RsApp* app) {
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
        "%s/rf_sweep_%04u%02u%02u_%02u%02u.csv",
        base,
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute);
    app->csv = storage_file_alloc(app->storage);
    if(storage_file_open(app->csv, app->path, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        const char* hdr = "hora,frecuencia_hz,rssi_dbm\n";
        storage_file_write(app->csv, hdr, strlen(hdr));
        app->logging = true;
        app->rows = 0;
    }
}

static void rs_close_csv(RsApp* app) {
    if(app->logging) {
        storage_file_close(app->csv);
        storage_file_free(app->csv);
        app->logging = false;
    }
}

static void rs_menu_cb(void* context, uint32_t index) {
    RsApp* app = context;
    if(index == RsMenuStart) {
        if(!app->radio_ok) {
            widget_reset(app->run);
            widget_add_text_scroll_element(
                app->run, 0, 0, 128, 64, "Radio no disponible.\nCierra apps Sub-GHz.");
            rs_switch(app, RsViewRun);
            return;
        }
        rs_open_csv(app);
        notification_message(app->notifications, &sequence_single_vibro);
        rs_render(app);
        rs_switch(app, RsViewRun);
    } else {
        widget_reset(app->run);
        widget_add_text_scroll_element(
            app->run,
            0,
            0,
            128,
            64,
            "\e#RF Sweep Logger\e#\nRegistra RSSI de las\nbandas EU a un CSV en\nla carpeta del cliente.\nSolo RX.");
        rs_switch(app, RsViewRun);
    }
}

static void rs_build_menu(RsApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "RF Sweep Logger");
    submenu_add_item(app->menu, "Iniciar barrido (CSV)", RsMenuStart, rs_menu_cb, app);
    submenu_add_item(app->menu, "Acerca de", RsMenuAbout, rs_menu_cb, app);
}

static bool rs_navigation_cb(void* context) {
    RsApp* app = context;
    if(app->current_view == RsViewMenu) return false;
    rs_close_csv(app);
    rs_switch(app, RsViewMenu);
    return true;
}

int32_t rf_sweep_logger_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(RS_TAG, "RF_Sweep_Logger iniciado");

    RsApp* app = malloc(sizeof(RsApp));
    memset(app, 0, sizeof(RsApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = RsViewMenu;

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
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, rs_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, rs_tick, 500);

    app->menu = submenu_alloc();
    app->run = widget_alloc();
    rs_build_menu(app);
    view_dispatcher_add_view(app->view_dispatcher, RsViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, RsViewRun, widget_get_view(app->run));

    rs_switch(app, RsViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    rs_close_csv(app);
    if(app->radio_ok) {
        subghz_devices_idle(app->dev);
        subghz_devices_sleep(app->dev);
        subghz_devices_end(app->dev);
    }
    subghz_devices_deinit();

    view_dispatcher_remove_view(app->view_dispatcher, RsViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, RsViewRun);
    submenu_free(app->menu);
    widget_free(app->run);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
