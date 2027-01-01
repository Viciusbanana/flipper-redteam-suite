/**
 * @file engagement_mode.c
 * Engagement Mode - Suite de pentest fisico autorizado (Flipper Zero)
 * Firmware objetivo: Momentum-Firmware canal dev (mntm-012).
 *
 * Esta app NO ejecuta ataques. Es el "modo marco" de la suite:
 *  - Registra los parametros del engagement (cliente, tipo, fecha).
 *  - Crea y aisla la carpeta de la auditoria en /ext/audits/YYYY-MM-DD_Cliente.
 *  - Inicia un engagement.log con la cabecera de autorizacion (RoE).
 *  - Da feedback claro con LED (verde=OK, amarillo=aviso, rojo=riesgo) y vibracion.
 *
 * Uso exclusivo bajo contrato / Rules of Engagement.
 */

#include "engagement_mode.h"
#include "roe_shared.h"
#include <string.h>

/* ------------------------------------------------------------------ */
/* Datos de configuracion (presets)                                    */
/* ------------------------------------------------------------------ */

static const char* const client_names[] = {
    "Generico",
    "Cliente_A",
    "Cliente_B",
    "Demo_RoE",
};
#define CLIENT_COUNT (sizeof(client_names) / sizeof(client_names[0]))

static const char* const type_names[] = {
    "RedTeam fisico",
    "Auditoria NFC",
    "Auditoria SubGHz",
    "Pentest interno",
};
#define TYPE_COUNT (sizeof(type_names) / sizeof(type_names[0]))

static const char* const onoff_names[] = {"No", "Si"};

/* Prototipos (las vistas se construyen en secciones posteriores) */
static void eng_build_confirm(EngApp* app);
static void eng_build_status(EngApp* app);
static void eng_switch_view(EngApp* app, EngView view);

/* ------------------------------------------------------------------ */
/* Helpers de feedback (LED + vibracion)                               */
/* ------------------------------------------------------------------ */

static void eng_feedback_ok(EngApp* app) {
    /* Verde + vibracion corta + beep de exito */
    notification_message(app->notifications, &sequence_success);
}

static void eng_feedback_warn(EngApp* app) {
    /* Amarillo parpadeo + vibracion simple */
    notification_message(app->notifications, &sequence_blink_yellow_100);
    notification_message(app->notifications, &sequence_single_vibro);
}

static void eng_feedback_risk(EngApp* app) {
    /* Rojo + patron de error */
    notification_message(app->notifications, &sequence_error);
}

/* ------------------------------------------------------------------ */
/* Logica de negocio: fecha, rutas, armado                             */
/* ------------------------------------------------------------------ */

static void eng_build_date(EngApp* app) {
    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);
    snprintf(app->date_str, ENG_DATE_LEN, "%04u-%02u-%02u", dt.year, dt.month, dt.day);
}

static void eng_build_folder(EngApp* app) {
    eng_build_date(app);
    snprintf(
        app->folder_path,
        ENG_PATH_LEN,
        "%s/%s_%s",
        ENG_AUDITS_ROOT,
        app->date_str,
        client_names[app->client_idx]);
}

/* Crea la estructura de carpetas y escribe la cabecera del log.
 * Devuelve true si todo fue bien. */
static bool eng_arm(EngApp* app) {
    eng_build_folder(app);

    /* 1. Asegurar /ext/audits y la carpeta del cliente */
    if(!storage_simply_mkdir(app->storage, ENG_AUDITS_ROOT)) {
        /* storage_simply_mkdir devuelve true si ya existe; false solo en fallo real */
        FURI_LOG_E(ENG_TAG, "No se pudo crear %s", ENG_AUDITS_ROOT);
        return false;
    }
    if(!storage_simply_mkdir(app->storage, app->folder_path)) {
        FURI_LOG_E(ENG_TAG, "No se pudo crear %s", app->folder_path);
        return false;
    }

    /* 2. Escribir engagement.log (si el registro esta activo) */
    if(app->logging) {
        FuriString* log_path = furi_string_alloc();
        furi_string_printf(log_path, "%s/engagement.log", app->folder_path);

        File* file = storage_file_alloc(app->storage);
        bool opened = storage_file_open(
            file, furi_string_get_cstr(log_path), FSAM_WRITE, FSOM_OPEN_APPEND);

        if(opened) {
            DateTime dt;
            furi_hal_rtc_get_datetime(&dt);
            FuriString* header = furi_string_alloc();
            furi_string_printf(
                header,
                "=====================================\n"
                "ENGAGEMENT INICIADO\n"
                "Fecha/hora : %04u-%02u-%02u %02u:%02u:%02u\n"
                "Cliente    : %s\n"
                "Tipo       : %s\n"
                "Autorizacion: Rules of Engagement firmado\n"
                "Operador   : Flipper Zero (Engagement Mode)\n"
                "=====================================\n",
                dt.year,
                dt.month,
                dt.day,
                dt.hour,
                dt.minute,
                dt.second,
                client_names[app->client_idx],
                type_names[app->type_idx]);
            storage_file_write(
                file, furi_string_get_cstr(header), furi_string_size(header));
            furi_string_free(header);
        } else {
            FURI_LOG_E(ENG_TAG, "No se pudo abrir engagement.log");
        }
        storage_file_close(file);
        storage_file_free(file);
        furi_string_free(log_path);

        if(!opened) return false;
    }

    app->armed = true;

    /* Publicar el estado para RoE_Guard y el resto de la suite.
     * Arrancamos SIEMPRE en fase PASIVA: las PoC intrusivas se habilitan
     * despues, explicitamente, desde RoE_Guard. */
    RoeState roe;
    roe_state_default(&roe);
    roe.armed = true;
    roe.phase_active = false;
    strncpy(roe.client, client_names[app->client_idx], ROE_CLIENT_LEN - 1);
    roe.client[ROE_CLIENT_LEN - 1] = '\0';
    strncpy(roe.folder, app->folder_path, ROE_FOLDER_LEN - 1);
    roe.folder[ROE_FOLDER_LEN - 1] = '\0';
    roe_save(app->storage, &roe);

    return true;
}

/* ------------------------------------------------------------------ */
/* Construccion/refresco de vistas                                     */
/* ------------------------------------------------------------------ */

static void eng_switch_view(EngApp* app, EngView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

/* --- Menu principal --- */
static void eng_submenu_callback(void* context, uint32_t index) {
    EngApp* app = context;
    switch(index) {
    case EngMenuArm:
        eng_build_confirm(app); /* refresca cliente/tipo actuales */
        eng_switch_view(app, EngViewConfirm);
        break;
    case EngMenuConfig:
        eng_switch_view(app, EngViewConfig);
        break;
    case EngMenuStatus:
        eng_build_status(app); /* refresca el estado actual */
        eng_switch_view(app, EngViewStatus);
        break;
    case EngMenuAbout:
        eng_switch_view(app, EngViewAbout);
        break;
    default:
        break;
    }
}

static void eng_build_menu(EngApp* app) {
    submenu_reset(app->submenu);
    submenu_set_header(app->submenu, "Engagement Mode");
    submenu_add_item(
        app->submenu, "Iniciar engagement", EngMenuArm, eng_submenu_callback, app);
    submenu_add_item(
        app->submenu, "Configuracion", EngMenuConfig, eng_submenu_callback, app);
    submenu_add_item(app->submenu, "Estado", EngMenuStatus, eng_submenu_callback, app);
    submenu_add_item(app->submenu, "Acerca de / RoE", EngMenuAbout, eng_submenu_callback, app);
}

/* --- Configuracion (VariableItemList) --- */
static void eng_config_client_changed(VariableItem* item) {
    EngApp* app = variable_item_get_context(item);
    uint8_t idx = variable_item_get_current_value_index(item);
    app->client_idx = idx;
    variable_item_set_current_value_text(item, client_names[idx]);
}

static void eng_config_type_changed(VariableItem* item) {
    EngApp* app = variable_item_get_context(item);
    uint8_t idx = variable_item_get_current_value_index(item);
    app->type_idx = idx;
    variable_item_set_current_value_text(item, type_names[idx]);
}

static void eng_config_log_changed(VariableItem* item) {
    EngApp* app = variable_item_get_context(item);
    uint8_t idx = variable_item_get_current_value_index(item);
    app->logging = (idx == 1);
    variable_item_set_current_value_text(item, onoff_names[idx]);
}

static void eng_build_config(EngApp* app) {
    variable_item_list_reset(app->config_list);
    variable_item_list_set_header(app->config_list, "Configuracion");

    VariableItem* it;

    it = variable_item_list_add(
        app->config_list, "Cliente", CLIENT_COUNT, eng_config_client_changed, app);
    variable_item_set_current_value_index(it, app->client_idx);
    variable_item_set_current_value_text(it, client_names[app->client_idx]);

    it = variable_item_list_add(
        app->config_list, "Tipo", TYPE_COUNT, eng_config_type_changed, app);
    variable_item_set_current_value_index(it, app->type_idx);
    variable_item_set_current_value_text(it, type_names[app->type_idx]);

    it = variable_item_list_add(app->config_list, "Registro log", 2, eng_config_log_changed, app);
    variable_item_set_current_value_index(it, app->logging ? 1 : 0);
    variable_item_set_current_value_text(it, onoff_names[app->logging ? 1 : 0]);
}

/* --- Confirmacion (DialogEx) --- */
static void eng_dialog_callback(DialogExResult result, void* context) {
    EngApp* app = context;
    if(result == DialogExResultLeft) {
        /* Cancelar */
        view_dispatcher_send_custom_event(app->view_dispatcher, EngCustomEventDisarm);
    } else if(result == DialogExResultRight) {
        /* Armar */
        view_dispatcher_send_custom_event(app->view_dispatcher, EngCustomEventArm);
    }
}

static void eng_build_confirm(EngApp* app) {
    eng_build_folder(app); /* calcula la ruta para mostrarla */
    dialog_ex_reset(app->dialog);
    dialog_ex_set_context(app->dialog, app);
    dialog_ex_set_result_callback(app->dialog, eng_dialog_callback);
    dialog_ex_set_header(app->dialog, "Confirmar RoE", 64, 4, AlignCenter, AlignTop);

    static char body[ENG_PATH_LEN + 64];
    snprintf(
        body,
        sizeof(body),
        "Cliente: %s\nTipo: %s\nSolo con autorizacion\nfirmada (Rules of Engagement)",
        client_names[app->client_idx],
        type_names[app->type_idx]);
    dialog_ex_set_text(app->dialog, body, 64, 20, AlignCenter, AlignTop);

    dialog_ex_set_left_button_text(app->dialog, "Cancelar");
    dialog_ex_set_right_button_text(app->dialog, "Armar");
}

/* --- Estado (Widget) --- */
static void eng_build_status(EngApp* app) {
    widget_reset(app->widget_status);

    if(app->armed) {
        widget_add_string_element(
            app->widget_status, 64, 2, AlignCenter, AlignTop, FontPrimary, "ENGAGEMENT ACTIVO");
    } else {
        widget_add_string_element(
            app->widget_status, 64, 2, AlignCenter, AlignTop, FontPrimary, "Sin armar");
    }

    static char info[ENG_PATH_LEN + 96];
    snprintf(
        info,
        sizeof(info),
        "\e#Cliente:\e# %s\n"
        "\e#Tipo:\e# %s\n"
        "\e#Fecha:\e# %s\n"
        "\e#Log:\e# %s\n"
        "\e#Ruta:\e#\n%s",
        client_names[app->client_idx],
        type_names[app->type_idx],
        app->date_str[0] ? app->date_str : "(sin fecha)",
        app->logging ? "Si" : "No",
        app->armed ? app->folder_path : "(pendiente)");
    widget_add_text_scroll_element(app->widget_status, 0, 16, 128, 48, info);
}

/* --- Acerca de / RoE (Widget con scroll) --- */
static void eng_build_about(EngApp* app) {
    widget_reset(app->widget_about);
    widget_add_text_scroll_element(
        app->widget_about,
        0,
        0,
        128,
        64,
        "\e#Engagement Mode\e#\n"
        "Suite de pentest fisico\n"
        "autorizado.\n \n"
        "Rules of Engagement:\n"
        "- Solo objetivos dentro\n"
        "  del alcance firmado.\n"
        "- Registro de toda la\n"
        "  actividad en SD.\n"
        "- Logs aislados por\n"
        "  cliente en /ext/audits.\n \n"
        "LED: verde=OK,\n"
        "amarillo=aviso,\n"
        "rojo=riesgo.\n \n"
        "v1.0 - Momentum dev");
}

/* ------------------------------------------------------------------ */
/* Callbacks del ViewDispatcher                                        */
/* ------------------------------------------------------------------ */

static bool eng_navigation_callback(void* context) {
    EngApp* app = context;
    if(app->current_view == EngViewMenu) {
        /* En el menu principal, Atras sale de la app */
        return false;
    }
    /* En cualquier otra vista, Atras vuelve al menu */
    eng_switch_view(app, EngViewMenu);
    return true;
}

static bool eng_custom_event_callback(void* context, uint32_t event) {
    EngApp* app = context;
    switch(event) {
    case EngCustomEventArm:
        if(eng_arm(app)) {
            eng_feedback_ok(app);
            eng_build_status(app);
            eng_switch_view(app, EngViewStatus);
        } else {
            eng_feedback_risk(app);
            eng_switch_view(app, EngViewMenu);
        }
        return true;
    case EngCustomEventDisarm:
        eng_feedback_warn(app);
        eng_switch_view(app, EngViewMenu);
        return true;
    default:
        return false;
    }
}

/* ------------------------------------------------------------------ */
/* Ciclo de vida                                                       */
/* ------------------------------------------------------------------ */

static EngApp* eng_app_alloc(void) {
    EngApp* app = malloc(sizeof(EngApp));

    /* Estado por defecto */
    app->client_idx = 0;
    app->type_idx = 0;
    app->logging = true;
    app->armed = false;
    app->date_str[0] = '\0';
    app->folder_path[0] = '\0';
    app->current_view = EngViewMenu;

    /* Records del sistema */
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);

    /* ViewDispatcher */
    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(
        app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(
        app->view_dispatcher, eng_navigation_callback);
    view_dispatcher_set_custom_event_callback(
        app->view_dispatcher, eng_custom_event_callback);

    /* Modulos de vista */
    app->submenu = submenu_alloc();
    app->config_list = variable_item_list_alloc();
    app->dialog = dialog_ex_alloc();
    app->widget_status = widget_alloc();
    app->widget_about = widget_alloc();

    eng_build_menu(app);
    eng_build_config(app);
    eng_build_about(app);

    view_dispatcher_add_view(
        app->view_dispatcher, EngViewMenu, submenu_get_view(app->submenu));
    view_dispatcher_add_view(
        app->view_dispatcher, EngViewConfig, variable_item_list_get_view(app->config_list));
    view_dispatcher_add_view(
        app->view_dispatcher, EngViewConfirm, dialog_ex_get_view(app->dialog));
    view_dispatcher_add_view(
        app->view_dispatcher, EngViewStatus, widget_get_view(app->widget_status));
    view_dispatcher_add_view(
        app->view_dispatcher, EngViewAbout, widget_get_view(app->widget_about));

    return app;
}

static void eng_app_free(EngApp* app) {
    view_dispatcher_remove_view(app->view_dispatcher, EngViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, EngViewConfig);
    view_dispatcher_remove_view(app->view_dispatcher, EngViewConfirm);
    view_dispatcher_remove_view(app->view_dispatcher, EngViewStatus);
    view_dispatcher_remove_view(app->view_dispatcher, EngViewAbout);

    submenu_free(app->submenu);
    variable_item_list_free(app->config_list);
    dialog_ex_free(app->dialog);
    widget_free(app->widget_status);
    widget_free(app->widget_about);

    view_dispatcher_free(app->view_dispatcher);

    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);

    free(app);
}

/* Punto de entrada declarado en application.fam */
int32_t engagement_mode_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(ENG_TAG, "Engagement Mode iniciado");

    EngApp* app = eng_app_alloc();

    /* Rebuild del menu de confirmacion la primera vez no hace falta;
       se reconstruye al entrar via submenu. Forzamos la vista inicial. */
    eng_build_confirm(app);
    eng_switch_view(app, EngViewMenu);

    view_dispatcher_run(app->view_dispatcher);

    eng_app_free(app);
    return 0;
}
