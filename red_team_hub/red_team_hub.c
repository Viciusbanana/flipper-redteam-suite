/**
 * @file red_team_hub.c
 * RedTeam_Hub - Lanzador unico de la suite (Opcion A).
 * Firmware objetivo: Momentum-Firmware canal dev.
 *
 * Muestra las 6 familias en un solo menu en espanol. Cada familia lista tanto
 * las apps propias de la suite como las apps nativas de Momentum utiles para
 * esa familia. Al elegir una, se encola su lanzamiento (loader_enqueue_launch)
 * y el Hub se cierra para que arranque; el Flipper ejecuta una app a la vez.
 *
 * Consejo: ancla RedTeam_Hub en Favoritos de Momentum (manten OK sobre la app)
 * o ponlo como Main Menu para tener siempre un unico punto de entrada.
 *
 * Uso exclusivo bajo contrato / Rules of Engagement.
 */

#include "red_team_hub.h"

/* ------------------------------------------------------------------ */
/* Catalogo de familias                                                */
/* ------------------------------------------------------------------ */

/* En cada familia: primero mis apps (detección/registro), luego las nativas
 * del firmware (native=true, se lanzan por nombre) y las bundled de Momentum
 * (native=false, se resuelven por appid en /ext/apps/<categoria>/). Nombres y
 * appids verificados contra Momentum dev y el submódulo Next-Flip/Momentum-Apps. */

static const HubEntry fam_hid[] = {
    {"Ducky PreFlight", false, "ducky_preflight"},
    {"Bad KB (nativo)", true, "Bad KB"},
    {"U2F (nativo)", true, "U2F"},
};

static const HubEntry fam_nfc[] = {
    {"Badge Risk Scorer", false, "badge_risk_scorer"},
    {"Hotel Card Audit", false, "hotel_card_audit"},
    {"Parking Tag Reader", false, "parking_tag_reader"},
    {"NFC Inventory", false, "nfc_inventory"},
    {"Card Diff", false, "card_diff"},
    {"NFC 13.56 (nativo)", true, "NFC"},
    {"125 kHz RFID (nativo)", true, "125 kHz RFID"},
    {"iButton (nativo)", true, "iButton"},
    {"MFKey (Momentum)", false, "mfkey"},
    {"NFC Magic (Momentum)", false, "nfc_magic"},
    {"HID iClass/PicoPass (Momentum)", false, "picopass"},
    {"Seader (Momentum)", false, "seader"},
    {"NFC Maker (Momentum)", false, "nfc_maker"},
};

static const HubEntry fam_subghz[] = {
    {"RF Logger", false, "rf_logger"},
    {"RF Baseline Diff", false, "rf_baseline_diff"},
    {"Rolling Check", false, "rolling_check"},
    {"RF Sweep Logger", false, "rf_sweep_logger"},
    {"RF Presence Alarm", false, "rf_presence_alarm"},
    {"Sub Catalog", false, "sub_catalog"},
    {"Sub-GHz (nativo)", true, "Sub-GHz"},
    {"Sub-GHz Bruteforcer (Momentum)", false, "subghz_bruteforcer"},
    {"Sub-GHz Playlist (Momentum)", false, "subghz_playlist"},
};

static const HubEntry fam_wifi[] = {
    {"AP Inventory (ESP32)", false, "ap_inventory"},
    {"Beacon Audit (ESP32)", false, "beacon_audit"},
    {"WiFi Reporter (ESP32)", false, "wifi_reporter"},
    {"WiFi Marauder (Momentum)", false, "esp32_wifi_marauder"},
    {"WiFi Scanner (Momentum)", false, "wifi_scanner"},
    {"ESP Flasher (Momentum)", false, "esp_flasher"},
};

static const HubEntry fam_hw[] = {
    {"Pin Finder", false, "pin_finder"},
    {"Baud Hunter", false, "baud_hunter"},
    {"Printer Port Probe", false, "printer_port_probe"},
    {"Voltage Alert", false, "voltage_alert"},
    {"GPIO (nativo)", true, "GPIO"},
    {"Infrarrojos (nativo)", true, "Infrared"},
    {"i2c Tools (Momentum)", false, "i2ctools"},
    {"Sentry Safe (Momentum)", false, "gpio_sentry_safe"},
};

static const HubEntry fam_util[] = {
    {"Engagement Mode", false, "engagement_mode"},
    {"RoE Guard", false, "roe_guard"},
    {"Scope Guard", false, "scope_guard"},
    {"Field Notes", false, "field_notes"},
    {"Report Export", false, "report_export"},
    {"Engagement Timeline", false, "engagement_timeline"},
};

#define FAM(arr) arr, (sizeof(arr) / sizeof(arr[0]))

static const HubFamily families[] = {
    {"Puesto / HID", FAM(fam_hid)},
    {"Acceso NFC/RFID", FAM(fam_nfc)},
    {"Sub-GHz", FAM(fam_subghz)},
    {"Wi-Fi / BLE", FAM(fam_wifi)},
    {"Hardware / IoT", FAM(fam_hw)},
    {"Utilidades", FAM(fam_util)},
};
#define FAMILY_COUNT (sizeof(families) / sizeof(families[0]))

/* Directorios candidatos donde puede estar instalada una .fap (propia o
 * bundled de Momentum). El dir = fap_category de la app. Incluye categorias de
 * Momentum-Apps (Sub-GHz, GPIO, GPIO/ESP, GPIO/Debug) y las mias. */
static const char* const candidate_dirs[] = {
    "Utilidades",
    "NFC",
    "SubGHz",
    "Sub-GHz",
    "WiFi",
    "Hardware",
    "GPIO",
    "GPIO/ESP",
    "GPIO/Debug",
    "Tools",
    "USB",
    "Acceso_NFC_RFID",
    "Puesto_HID",
    "WiFi_BLE_ESP32",
    "Hardware_GPIO",
};
#define CANDIDATE_DIR_COUNT (sizeof(candidate_dirs) / sizeof(candidate_dirs[0]))

/* Prototipos */
static void hub_switch(HubApp* app, HubView view);
static void hub_build_family(HubApp* app, size_t family_idx);

/* ------------------------------------------------------------------ */
/* Mensaje                                                             */
/* ------------------------------------------------------------------ */
static void hub_show_msg(HubApp* app, const char* title, const char* text) {
    widget_reset(app->msg);
    widget_add_string_element(app->msg, 64, 6, AlignCenter, AlignTop, FontPrimary, title);
    widget_add_text_box_element(app->msg, 0, 24, 128, 40, AlignCenter, AlignTop, text, false);
    hub_switch(app, HubViewMsg);
}

/* ------------------------------------------------------------------ */
/* Lanzamiento                                                         */
/* ------------------------------------------------------------------ */
static void hub_launch(HubApp* app, const HubEntry* e) {
    if(e->target[0] == '\0') {
        hub_show_msg(
            app,
            "No disponible",
            "Esta familia necesita\nla dev board ESP32\nconectada.");
        return;
    }

    Loader* loader = furi_record_open(RECORD_LOADER);

    if(e->native) {
        loader_enqueue_launch(loader, e->target, NULL, LoaderDeferredLaunchFlagGui);
        furi_record_close(RECORD_LOADER);
        notification_message(app->notifications, &sequence_single_vibro);
        view_dispatcher_stop(app->view_dispatcher);
        return;
    }

    /* App propia: buscar su .fap en los directorios candidatos */
    FuriString* path = furi_string_alloc();
    bool found = false;
    for(size_t i = 0; i < CANDIDATE_DIR_COUNT; i++) {
        furi_string_printf(path, "/ext/apps/%s/%s.fap", candidate_dirs[i], e->target);
        if(storage_file_exists(app->storage, furi_string_get_cstr(path))) {
            found = true;
            break;
        }
    }

    if(found) {
        loader_enqueue_launch(loader, furi_string_get_cstr(path), NULL, LoaderDeferredLaunchFlagGui);
        furi_record_close(RECORD_LOADER);
        furi_string_free(path);
        notification_message(app->notifications, &sequence_single_vibro);
        view_dispatcher_stop(app->view_dispatcher);
        return;
    }

    furi_record_close(RECORD_LOADER);
    furi_string_free(path);

    static char msg[96];
    snprintf(
        msg,
        sizeof(msg),
        "No se encuentra\n%s.fap\nInstala la app con\nufbt.",
        e->target);
    notification_message(app->notifications, &sequence_error);
    hub_show_msg(app, "Falta app", msg);
}

/* ------------------------------------------------------------------ */
/* Submenu de familia                                                  */
/* ------------------------------------------------------------------ */
static void hub_family_cb(void* context, uint32_t index) {
    HubApp* app = context;
    const HubFamily* fam = &families[app->current_family];
    if(index < fam->count) {
        hub_launch(app, &fam->entries[index]);
    }
}

static void hub_build_family(HubApp* app, size_t family_idx) {
    app->current_family = family_idx;
    const HubFamily* fam = &families[family_idx];
    submenu_reset(app->family_menu);
    submenu_set_header(app->family_menu, fam->name);
    for(size_t i = 0; i < fam->count; i++) {
        submenu_add_item(app->family_menu, fam->entries[i].label, i, hub_family_cb, app);
    }
}

/* ------------------------------------------------------------------ */
/* Menu principal                                                      */
/* ------------------------------------------------------------------ */
static void hub_main_cb(void* context, uint32_t index) {
    HubApp* app = context;
    if(index < FAMILY_COUNT) {
        hub_build_family(app, index);
        hub_switch(app, HubViewFamily);
    }
}

static void hub_build_main(HubApp* app) {
    submenu_reset(app->main_menu);
    submenu_set_header(app->main_menu, "RedTeam Hub");
    for(size_t i = 0; i < FAMILY_COUNT; i++) {
        submenu_add_item(app->main_menu, families[i].name, i, hub_main_cb, app);
    }
}

/* ------------------------------------------------------------------ */
/* ViewDispatcher                                                      */
/* ------------------------------------------------------------------ */
static void hub_switch(HubApp* app, HubView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

static bool hub_navigation_cb(void* context) {
    HubApp* app = context;
    if(app->current_view == HubViewMain) {
        return false; /* salir del Hub */
    }
    hub_switch(app, HubViewMain);
    return true;
}

/* ------------------------------------------------------------------ */
/* Ciclo de vida                                                       */
/* ------------------------------------------------------------------ */
static HubApp* hub_app_alloc(void) {
    HubApp* app = malloc(sizeof(HubApp));

    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = HubViewMain;
    app->current_family = 0;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, hub_navigation_cb);

    app->main_menu = submenu_alloc();
    app->family_menu = submenu_alloc();
    app->msg = widget_alloc();

    hub_build_main(app);

    view_dispatcher_add_view(app->view_dispatcher, HubViewMain, submenu_get_view(app->main_menu));
    view_dispatcher_add_view(
        app->view_dispatcher, HubViewFamily, submenu_get_view(app->family_menu));
    view_dispatcher_add_view(app->view_dispatcher, HubViewMsg, widget_get_view(app->msg));

    return app;
}

static void hub_app_free(HubApp* app) {
    view_dispatcher_remove_view(app->view_dispatcher, HubViewMain);
    view_dispatcher_remove_view(app->view_dispatcher, HubViewFamily);
    view_dispatcher_remove_view(app->view_dispatcher, HubViewMsg);

    submenu_free(app->main_menu);
    submenu_free(app->family_menu);
    widget_free(app->msg);
    view_dispatcher_free(app->view_dispatcher);

    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
}

int32_t red_team_hub_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(HUB_TAG, "RedTeam_Hub iniciado");
    HubApp* app = hub_app_alloc();
    hub_switch(app, HubViewMain);
    view_dispatcher_run(app->view_dispatcher);
    hub_app_free(app);
    return 0;
}
