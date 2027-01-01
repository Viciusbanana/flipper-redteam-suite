/**
 * @file badge_risk_scorer.c
 * Badge_Risk_Scorer - Familia Acceso Fisico NFC/RFID.
 * Firmware objetivo: Momentum-Firmware canal dev.
 *
 * Flujo guiado en espanol:
 *   1. Escanear credencial 125 kHz (LF): lee, identifica tecnologia y
 *      PUNTUA EL RIESGO (las credenciales LF por UID/codigo fijo son
 *      clonables -> riesgo ALTO para control de acceso).
 *   2. PoC inmediata desde la misma pantalla, SIEMPRE gobernada por RoE_Guard
 *      (roe_action_allowed) + confirmacion "¿Objetivo autorizado en RoE?":
 *        - Emular el UID al instante.
 *        - Clonar a una tarjeta T5577.
 *   3. Para 13.56 MHz (MIFARE: volcado de sectores / MFKey32 / emulacion) se
 *      hace handoff a la app NFC nativa (probada) via loader, tambien gated.
 *
 * Toda PoC se registra en el engagement.log del cliente.
 * Uso exclusivo bajo contrato / Rules of Engagement.
 */

#include "badge_risk_scorer.h"
#include <string.h>

/* Prototipos de builders usados antes de su definicion */
static void brs_switch(BrsApp* app, BView view);
static void brs_build_result(BrsApp* app);
static void brs_build_confirm(BrsApp* app);
static void brs_show_blocked(BrsApp* app);
static void brs_build_action(BrsApp* app, const char* title, const char* msg);
static void brs_build_info(BrsApp* app);

/* ------------------------------------------------------------------ */
/* Feedback                                                            */
/* ------------------------------------------------------------------ */
static void brs_fb_ok(BrsApp* app) {
    notification_message(app->notifications, &sequence_success);
}
static void brs_fb_warn(BrsApp* app) {
    notification_message(app->notifications, &sequence_blink_yellow_100);
    notification_message(app->notifications, &sequence_single_vibro);
}
static void brs_fb_risk(BrsApp* app) {
    notification_message(app->notifications, &sequence_error);
}

/* ------------------------------------------------------------------ */
/* Log                                                                 */
/* ------------------------------------------------------------------ */
static void brs_log(BrsApp* app, const char* msg) {
    if(!app->state.armed || app->state.folder[0] == '\0') return;
    FuriString* path = furi_string_alloc();
    furi_string_printf(path, "%s/engagement.log", app->state.folder);
    File* file = storage_file_alloc(app->storage);
    if(storage_file_open(file, furi_string_get_cstr(path), FSAM_WRITE, FSOM_OPEN_APPEND)) {
        DateTime dt;
        furi_hal_rtc_get_datetime(&dt);
        FuriString* line = furi_string_alloc();
        furi_string_printf(
            line, "[%02u:%02u:%02u] Badge_Risk_Scorer: %s\n", dt.hour, dt.minute, dt.second, msg);
        storage_file_write(file, furi_string_get_cstr(line), furi_string_size(line));
        furi_string_free(line);
    }
    storage_file_close(file);
    storage_file_free(file);
    furi_string_free(path);
}

/* ------------------------------------------------------------------ */
/* Worker LF                                                           */
/* ------------------------------------------------------------------ */
static void brs_worker_stop(BrsApp* app) {
    if(app->worker_busy) {
        lfrfid_worker_stop(app->worker);
        app->worker_busy = false;
    }
}

/* Callback de lectura (hilo del worker) */
static void brs_read_cb(LFRFIDWorkerReadResult result, ProtocolId protocol, void* context) {
    BrsApp* app = context;
    if(result == LFRFIDWorkerReadDone) {
        app->protocol = protocol;
        view_dispatcher_send_custom_event(app->view_dispatcher, BEvtCardRead);
    }
}

/* Callback de escritura/clonado (hilo del worker) */
static void brs_write_cb(LFRFIDWorkerWriteResult result, void* context) {
    BrsApp* app = context;
    view_dispatcher_send_custom_event(
        app->view_dispatcher, result == LFRFIDWorkerWriteOK ? BEvtWriteOk : BEvtWriteFail);
}

/* Formatea el UID/datos leidos en hex */
static void brs_format_uid(BrsApp* app) {
    uint8_t data[32];
    size_t n = protocol_dict_get_data_size(app->dict, app->protocol);
    if(n > sizeof(data)) n = sizeof(data);
    protocol_dict_get_data(app->dict, app->protocol, data, n);

    size_t display = n > 10 ? 10 : n; /* mostrar hasta 10 bytes */
    app->uid_hex[0] = '\0';
    size_t pos = 0;
    for(size_t i = 0; i < display && pos < BRS_UID_HEX_LEN - 4; i++) {
        pos += snprintf(app->uid_hex + pos, BRS_UID_HEX_LEN - pos, "%02X ", data[i]);
    }
    if(display < n && pos < BRS_UID_HEX_LEN - 4) {
        snprintf(app->uid_hex + pos, BRS_UID_HEX_LEN - pos, "...");
    }
}

/* Puntua el riesgo segun la tecnologia */
static void brs_score(BrsApp* app) {
    const char* name = protocol_dict_get_name(app->dict, app->protocol);
    strncpy(app->tech, name ? name : "LF desconocido", BRS_TECH_LEN - 1);
    app->tech[BRS_TECH_LEN - 1] = '\0';
    /* Las credenciales 125 kHz identifican por UID / codigo fijo y no llevan
     * criptografia: son clonables -> riesgo ALTO para control de acceso. */
    app->risk_level = "ALTO";
}

/* ------------------------------------------------------------------ */
/* Menu                                                                */
/* ------------------------------------------------------------------ */
static void brs_start_scan(BrsApp* app) {
    brs_worker_stop(app);
    lfrfid_worker_read_start(app->worker, LFRFIDWorkerReadTypeAuto, brs_read_cb, app);
    app->worker_busy = true;
}

static void brs_request_poc(BrsApp* app, BPending pending) {
    /* Releer el estado por si se cambio en RoE_Guard mientras tanto */
    roe_load(app->storage, &app->state);
    if(!roe_action_allowed(&app->state, RoeFamilyNfc)) {
        app->pending = BPendingNone;
        brs_fb_warn(app);
        brs_show_blocked(app);
        return;
    }
    app->pending = pending;
    brs_build_confirm(app);
    brs_switch(app, BViewConfirm);
}

static void brs_submenu_cb(void* context, uint32_t index) {
    BrsApp* app = context;
    switch(index) {
    case BMenuScanLf:
        brs_switch(app, BViewScan);
        brs_start_scan(app);
        break;
    case BMenuNfcNative:
        brs_request_poc(app, BPendingNfcNative);
        break;
    case BMenuAbout:
        brs_build_info(app);
        brs_switch(app, BViewInfo);
        break;
    default:
        break;
    }
}

static void brs_build_menu(BrsApp* app) {
    submenu_reset(app->submenu);
    submenu_set_header(app->submenu, "Acceso NFC/RFID");
    submenu_add_item(app->submenu, "Escanear 125 kHz (LF)", BMenuScanLf, brs_submenu_cb, app);
    submenu_add_item(
        app->submenu, "NFC 13.56 (dump/MFKey32)", BMenuNfcNative, brs_submenu_cb, app);
    submenu_add_item(app->submenu, "Acerca de", BMenuAbout, brs_submenu_cb, app);
}

/* ------------------------------------------------------------------ */
/* Scan                                                                */
/* ------------------------------------------------------------------ */
static void brs_build_scan(BrsApp* app) {
    widget_reset(app->scan);
    widget_add_string_element(
        app->scan, 64, 6, AlignCenter, AlignTop, FontPrimary, "Leyendo 125 kHz");
    widget_add_text_box_element(
        app->scan,
        0,
        24,
        128,
        40,
        AlignCenter,
        AlignTop,
        "Acerca la credencial\nal lateral del Flipper.\nAtras para cancelar.",
        false);
}

/* ------------------------------------------------------------------ */
/* Resultado + botones PoC                                             */
/* ------------------------------------------------------------------ */
static void brs_btn_emulate(GuiButtonType type, InputType input, void* context) {
    UNUSED(type);
    if(input != InputTypeShort) return;
    brs_request_poc((BrsApp*)context, BPendingEmulate);
}
static void brs_btn_clone(GuiButtonType type, InputType input, void* context) {
    UNUSED(type);
    if(input != InputTypeShort) return;
    brs_request_poc((BrsApp*)context, BPendingClone);
}

static void brs_build_result(BrsApp* app) {
    widget_reset(app->result);

    static char head[32];
    snprintf(head, sizeof(head), "Riesgo: %s", app->risk_level ? app->risk_level : "?");
    widget_add_string_element(app->result, 64, 0, AlignCenter, AlignTop, FontPrimary, head);

    static char body[128];
    snprintf(
        body,
        sizeof(body),
        "Tec: %.20s\nUID: %.24s\nCredencial LF clonable\n(control de acceso).",
        app->tech,
        app->uid_hex);
    widget_add_text_box_element(app->result, 0, 13, 128, 36, AlignLeft, AlignTop, body, false);

    widget_add_button_element(app->result, GuiButtonTypeLeft, "Emular", brs_btn_emulate, app);
    widget_add_button_element(app->result, GuiButtonTypeRight, "Clonar", brs_btn_clone, app);
}

/* ------------------------------------------------------------------ */
/* Mensaje de bloqueo RoE                                              */
/* ------------------------------------------------------------------ */
static void brs_show_blocked(BrsApp* app) {
    widget_reset(app->info);
    widget_add_text_scroll_element(
        app->info,
        0,
        0,
        128,
        64,
        "\e#PoC bloqueada\e#\n \n"
        "RoE_Guard no autoriza\n"
        "acciones NFC ahora.\n \n"
        "Abre RoE_Guard y pon:\n"
        "- Fase: ACTIVA\n"
        "- Familia Acceso\n"
        "  NFC/RFID: Si\n \n"
        "(requiere engagement\n"
        "armado y RoE firmado)");
    brs_switch(app, BViewInfo);
}

/* ------------------------------------------------------------------ */
/* Confirmacion                                                        */
/* ------------------------------------------------------------------ */
static void brs_dialog_cb(DialogExResult result, void* context) {
    BrsApp* app = context;

    if(result == DialogExResultRight) {
        switch(app->pending) {
        case BPendingEmulate:
            brs_worker_stop(app);
            lfrfid_worker_emulate_start(app->worker, (LFRFIDProtocol)app->protocol);
            app->worker_busy = true;
            brs_log(app, "PoC: emulando UID");
            brs_fb_ok(app);
            brs_build_action(app, "Emulando UID", "El Flipper emula la\ncredencial. Atras para\nparar.");
            brs_switch(app, BViewAction);
            break;
        case BPendingClone:
            brs_worker_stop(app);
            lfrfid_worker_write_start(
                app->worker, (LFRFIDProtocol)app->protocol, brs_write_cb, app);
            app->worker_busy = true;
            brs_log(app, "PoC: clonando a T5577");
            brs_fb_ok(app);
            brs_build_action(
                app, "Clonando", "Acerca una tarjeta\nT5577 en blanco.\nAtras para cancelar.");
            brs_switch(app, BViewAction);
            break;
        case BPendingNfcNative: {
            brs_log(app, "PoC: handoff a app NFC nativa (dump/MFKey32)");
            brs_fb_ok(app);
            Loader* loader = furi_record_open(RECORD_LOADER);
            loader_enqueue_launch(loader, "NFC", NULL, LoaderDeferredLaunchFlagGui);
            furi_record_close(RECORD_LOADER);
            app->pending = BPendingNone;
            view_dispatcher_stop(app->view_dispatcher); /* salir -> arranca NFC nativa */
            return;
        }
        default:
            break;
        }
    } else if(result == DialogExResultLeft) {
        brs_fb_warn(app);
    }

    app->pending = BPendingNone;
    if(app->have_card) {
        brs_build_result(app);
        brs_switch(app, BViewResult);
    } else {
        brs_switch(app, BViewMenu);
    }
}

static void brs_build_confirm(BrsApp* app) {
    dialog_ex_reset(app->dialog);
    dialog_ex_set_context(app->dialog, app);
    dialog_ex_set_result_callback(app->dialog, brs_dialog_cb);
    dialog_ex_set_header(app->dialog, "Autorizacion RoE", 64, 4, AlignCenter, AlignTop);

    static char body[160];
    const char* accion = "accion";
    if(app->pending == BPendingEmulate)
        accion = "Emular UID";
    else if(app->pending == BPendingClone)
        accion = "Clonar a T5577";
    else if(app->pending == BPendingNfcNative)
        accion = "Dump/MFKey32 (NFC)";

    snprintf(
        body,
        sizeof(body),
        "Accion: %s\nCliente: %s\n¿Objetivo autorizado\nen RoE?",
        accion,
        app->state.client);
    dialog_ex_set_text(app->dialog, body, 64, 22, AlignCenter, AlignTop);
    dialog_ex_set_left_button_text(app->dialog, "No");
    dialog_ex_set_right_button_text(app->dialog, "Si");
}

/* ------------------------------------------------------------------ */
/* Vista de accion en curso                                            */
/* ------------------------------------------------------------------ */
static void brs_build_action(BrsApp* app, const char* title, const char* msg) {
    widget_reset(app->action);
    widget_add_string_element(app->action, 64, 6, AlignCenter, AlignTop, FontPrimary, title);
    widget_add_text_box_element(app->action, 0, 24, 128, 40, AlignCenter, AlignTop, msg, false);
}

/* ------------------------------------------------------------------ */
/* Info                                                                */
/* ------------------------------------------------------------------ */
static void brs_build_info(BrsApp* app) {
    widget_reset(app->info);
    widget_add_text_scroll_element(
        app->info,
        0,
        0,
        128,
        64,
        "\e#Badge_Risk_Scorer\e#\n"
        "Familia Acceso NFC/RFID.\n \n"
        "Lee la credencial,\n"
        "puntua su riesgo y\n"
        "permite PoC inmediata:\n"
        "emular/clonar el UID\n"
        "(125 kHz) o volcado\n"
        "MIFARE via app nativa.\n \n"
        "Toda PoC exige fase\n"
        "ACTIVA + familia NFC en\n"
        "RoE_Guard y confirmacion\n"
        "RoE. Se registra en el\n"
        "engagement.log.\n \n"
        "Uso solo bajo contrato.");
}

/* ------------------------------------------------------------------ */
/* ViewDispatcher                                                      */
/* ------------------------------------------------------------------ */
static void brs_switch(BrsApp* app, BView view) {
    /* Las vistas Result, Confirm, Action e Info las construye el llamante
     * antes de conmutar (contenido dinamico). Menu y Scan se refrescan aqui. */
    if(view == BViewMenu)
        brs_build_menu(app);
    else if(view == BViewScan)
        brs_build_scan(app);
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

static bool brs_custom_event_cb(void* context, uint32_t event) {
    BrsApp* app = context;
    switch(event) {
    case BEvtCardRead:
        brs_worker_stop(app);
        brs_format_uid(app);
        brs_score(app);
        app->have_card = true;
        brs_fb_ok(app);
        {
            FuriString* m = furi_string_alloc();
            furi_string_printf(m, "Lectura LF %s UID %s", app->tech, app->uid_hex);
            brs_log(app, furi_string_get_cstr(m));
            furi_string_free(m);
        }
        brs_build_result(app);
        brs_switch(app, BViewResult);
        return true;
    case BEvtWriteOk:
        brs_worker_stop(app);
        brs_fb_ok(app);
        brs_log(app, "Clonado a T5577: OK");
        brs_build_action(app, "Clonado OK", "Tarjeta T5577 escrita.\nAtras para volver.");
        app->current_view = BViewAction;
        view_dispatcher_switch_to_view(app->view_dispatcher, BViewAction);
        return true;
    case BEvtWriteFail:
        brs_worker_stop(app);
        brs_fb_risk(app);
        brs_log(app, "Clonado a T5577: fallo");
        brs_build_action(
            app, "Fallo clonado", "No se pudo escribir.\n¿Es una T5577?\nAtras para volver.");
        app->current_view = BViewAction;
        view_dispatcher_switch_to_view(app->view_dispatcher, BViewAction);
        return true;
    default:
        return false;
    }
}

static bool brs_navigation_cb(void* context) {
    BrsApp* app = context;
    switch(app->current_view) {
    case BViewMenu:
        return false; /* salir */
    case BViewScan:
        brs_worker_stop(app);
        brs_switch(app, BViewMenu);
        return true;
    case BViewAction:
        brs_worker_stop(app); /* parar emulacion/escritura */
        if(app->have_card) {
            brs_build_result(app);
            brs_switch(app, BViewResult);
        } else {
            brs_switch(app, BViewMenu);
        }
        return true;
    case BViewResult:
    case BViewConfirm:
    case BViewInfo:
    default:
        app->pending = BPendingNone;
        brs_switch(app, BViewMenu);
        return true;
    }
}

/* ------------------------------------------------------------------ */
/* Ciclo de vida                                                       */
/* ------------------------------------------------------------------ */
static BrsApp* brs_app_alloc(void) {
    BrsApp* app = malloc(sizeof(BrsApp));
    memset(app, 0, sizeof(BrsApp));

    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);

    app->current_view = BViewMenu;
    app->pending = BPendingNone;
    app->have_card = false;
    app->risk_level = "?";

    roe_load(app->storage, &app->state);

    /* LF-RFID worker */
    app->dict = protocol_dict_alloc(lfrfid_protocols, LFRFIDProtocolMax);
    app->worker = lfrfid_worker_alloc(app->dict);
    lfrfid_worker_start_thread(app->worker);
    app->worker_started = true;
    app->worker_busy = false;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, brs_navigation_cb);
    view_dispatcher_set_custom_event_callback(app->view_dispatcher, brs_custom_event_cb);

    app->submenu = submenu_alloc();
    app->scan = widget_alloc();
    app->result = widget_alloc();
    app->action = widget_alloc();
    app->dialog = dialog_ex_alloc();
    app->info = widget_alloc();

    brs_build_menu(app);
    brs_build_info(app);

    view_dispatcher_add_view(app->view_dispatcher, BViewMenu, submenu_get_view(app->submenu));
    view_dispatcher_add_view(app->view_dispatcher, BViewScan, widget_get_view(app->scan));
    view_dispatcher_add_view(app->view_dispatcher, BViewResult, widget_get_view(app->result));
    view_dispatcher_add_view(app->view_dispatcher, BViewConfirm, dialog_ex_get_view(app->dialog));
    view_dispatcher_add_view(app->view_dispatcher, BViewAction, widget_get_view(app->action));
    view_dispatcher_add_view(app->view_dispatcher, BViewInfo, widget_get_view(app->info));

    return app;
}

static void brs_app_free(BrsApp* app) {
    brs_worker_stop(app);
    if(app->worker_started) {
        lfrfid_worker_stop_thread(app->worker);
    }
    lfrfid_worker_free(app->worker);
    protocol_dict_free(app->dict);

    view_dispatcher_remove_view(app->view_dispatcher, BViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, BViewScan);
    view_dispatcher_remove_view(app->view_dispatcher, BViewResult);
    view_dispatcher_remove_view(app->view_dispatcher, BViewConfirm);
    view_dispatcher_remove_view(app->view_dispatcher, BViewAction);
    view_dispatcher_remove_view(app->view_dispatcher, BViewInfo);

    submenu_free(app->submenu);
    widget_free(app->scan);
    widget_free(app->result);
    widget_free(app->action);
    dialog_ex_free(app->dialog);
    widget_free(app->info);
    view_dispatcher_free(app->view_dispatcher);

    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
}

int32_t badge_risk_scorer_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(BRS_TAG, "Badge_Risk_Scorer iniciado");
    BrsApp* app = brs_app_alloc();
    brs_switch(app, BViewMenu);
    view_dispatcher_run(app->view_dispatcher);
    brs_app_free(app);
    return 0;
}
