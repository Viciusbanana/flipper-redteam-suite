/**
 * @file rf_baseline_diff.c
 * RF_Baseline_Diff - Familia Sub-GHz.
 * Captura una linea base de RSSI por banda ISM EU (433/868 MHz) y luego muestra
 * en vivo el INCREMENTO respecto a esa base, para detectar actividad RF nueva
 * durante la auditoria. SOLO RECEPCION, no transmite.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>

#include <lib/subghz/devices/devices.h>

#define RB_TAG "RFBaselineDiff"

static const uint32_t rb_freqs[] = {433920000, 434775000, 868350000, 868950000};
#define RB_FREQ_COUNT (sizeof(rb_freqs) / sizeof(rb_freqs[0]))

typedef enum {
    RbViewMenu,
    RbViewDiff,
    RbViewMsg,
} RbView;

typedef enum {
    RbMenuBaseline,
    RbMenuDiff,
    RbMenuAbout,
} RbMenuItem;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Submenu* menu;
    Widget* diff;
    Widget* msg;
    const SubGhzDevice* dev;
    bool radio_ok;
    bool baseline_taken;
    float baseline[RB_FREQ_COUNT];
    float live[RB_FREQ_COUNT];
    RbView current_view;
} RbApp;

static void rb_switch(RbApp* app, RbView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

static void rb_scan(RbApp* app, float* out) {
    if(!app->radio_ok) return;
    for(size_t i = 0; i < RB_FREQ_COUNT; i++) {
        if(!subghz_devices_is_frequency_valid(app->dev, rb_freqs[i])) {
            out[i] = 0.0f;
            continue;
        }
        subghz_devices_set_frequency(app->dev, rb_freqs[i]);
        subghz_devices_set_rx(app->dev);
        furi_delay_ms(4);
        out[i] = subghz_devices_get_rssi(app->dev);
        subghz_devices_idle(app->dev);
    }
}

static void rb_show_msg(RbApp* app, const char* title, const char* text) {
    widget_reset(app->msg);
    widget_add_string_element(app->msg, 64, 8, AlignCenter, AlignTop, FontPrimary, title);
    widget_add_text_box_element(app->msg, 0, 26, 128, 38, AlignCenter, AlignTop, text, false);
    rb_switch(app, RbViewMsg);
}

static void rb_render_diff(RbApp* app) {
    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Diff vs baseline\e#\n");
    for(size_t i = 0; i < RB_FREQ_COUNT; i++) {
        int d = (int)(app->live[i] - app->baseline[i]);
        furi_string_cat_printf(
            s,
            "%lu.%02lu MHz: %+d dB %s\n",
            (unsigned long)(rb_freqs[i] / 1000000),
            (unsigned long)((rb_freqs[i] % 1000000) / 10000),
            d,
            (d >= 6) ? "<-- NUEVO" : "");
    }
    furi_string_cat_printf(s, "\n+6 dB o mas = actividad");
    widget_reset(app->diff);
    widget_add_text_scroll_element(app->diff, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void rb_tick(void* context) {
    RbApp* app = context;
    if(app->current_view != RbViewDiff) return;
    rb_scan(app, app->live);
    rb_render_diff(app);
}

static void rb_menu_cb(void* context, uint32_t index) {
    RbApp* app = context;
    if(!app->radio_ok) {
        rb_show_msg(app, "Radio KO", "No se inicio la radio.\nCierra apps Sub-GHz.");
        return;
    }
    if(index == RbMenuBaseline) {
        rb_scan(app, app->baseline);
        app->baseline_taken = true;
        notification_message(app->notifications, &sequence_success);
        rb_show_msg(app, "Baseline OK", "Linea base capturada.\nAbre 'Diff en vivo'.");
    } else if(index == RbMenuDiff) {
        if(!app->baseline_taken) {
            for(size_t i = 0; i < RB_FREQ_COUNT; i++) app->baseline[i] = 0.0f;
        }
        rb_scan(app, app->live);
        rb_render_diff(app);
        rb_switch(app, RbViewDiff);
    } else if(index == RbMenuAbout) {
        rb_show_msg(
            app, "RF Baseline Diff", "Captura baseline y vigila\nincrementos de RSSI.\nSolo RX.");
    }
}

static void rb_build_menu(RbApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "RF Baseline Diff");
    submenu_add_item(app->menu, "Capturar baseline", RbMenuBaseline, rb_menu_cb, app);
    submenu_add_item(app->menu, "Diff en vivo", RbMenuDiff, rb_menu_cb, app);
    submenu_add_item(app->menu, "Acerca de", RbMenuAbout, rb_menu_cb, app);
}

static bool rb_navigation_cb(void* context) {
    RbApp* app = context;
    if(app->current_view == RbViewMenu) return false;
    rb_switch(app, RbViewMenu);
    return true;
}

int32_t rf_baseline_diff_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(RB_TAG, "RF_Baseline_Diff iniciado");

    RbApp* app = malloc(sizeof(RbApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->baseline_taken = false;
    app->current_view = RbViewMenu;
    for(size_t i = 0; i < RB_FREQ_COUNT; i++) {
        app->baseline[i] = 0.0f;
        app->live[i] = 0.0f;
    }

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
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, rb_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, rb_tick, 300);

    app->menu = submenu_alloc();
    app->diff = widget_alloc();
    app->msg = widget_alloc();
    rb_build_menu(app);

    view_dispatcher_add_view(app->view_dispatcher, RbViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, RbViewDiff, widget_get_view(app->diff));
    view_dispatcher_add_view(app->view_dispatcher, RbViewMsg, widget_get_view(app->msg));

    rb_switch(app, RbViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    if(app->radio_ok) {
        subghz_devices_idle(app->dev);
        subghz_devices_sleep(app->dev);
        subghz_devices_end(app->dev);
    }
    subghz_devices_deinit();

    view_dispatcher_remove_view(app->view_dispatcher, RbViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, RbViewDiff);
    view_dispatcher_remove_view(app->view_dispatcher, RbViewMsg);
    submenu_free(app->menu);
    widget_free(app->diff);
    widget_free(app->msg);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
