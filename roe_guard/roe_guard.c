/**
 * @file roe_guard.c
 * RoE_Guard - Guardian de autorizacion de la suite de pentest fisico.
 * Firmware objetivo: Momentum-Firmware canal dev.
 *
 * Es el panel de control que decide, para toda la suite, que acciones PoC
 * intrusivas estan permitidas en cada momento:
 *   - Lee el engagement activo (armado por Engagement_Mode).
 *   - Permite alternar FASE: PASIVA (solo deteccion) <-> ACTIVA (PoC).
 *   - Habilita/deshabilita por familia la ejecucion de PoC, siempre tras una
 *     confirmacion "¿Objetivo autorizado en RoE?".
 *   - Persiste el estado en /ext/apps_data/redteam_suite/roe.conf para que el
 *     resto de apps lo consulten antes de cualquier accion intrusiva.
 *
 * Uso exclusivo bajo contrato / Rules of Engagement.
 */

#include "roe_guard.h"
#include <string.h>

/* Layout de items del listado */
#define RG_IDX_ESTADO 0
#define RG_IDX_FASE 1
#define RG_IDX_FAMILY_BASE 2
#define RG_IDX_HELP (RG_IDX_FAMILY_BASE + RoeFamilyCount)

static const char* const onoff[] = {"No", "Si"};
static const char* const phase_names[] = {"PASIVA", "ACTIVA"};

/* Una sola instancia: guardamos los punteros de item de familia para saber
 * cual cambio en el callback. */
static VariableItem* s_family_items[RoeFamilyCount];

/* Prototipos */
static void rg_build_list(RgApp* app);
static void rg_switch(RgApp* app, RgView view);

/* ------------------------------------------------------------------ */
/* Feedback                                                            */
/* ------------------------------------------------------------------ */
static void rg_fb_ok(RgApp* app) {
    notification_message(app->notifications, &sequence_success);
}
static void rg_fb_warn(RgApp* app) {
    notification_message(app->notifications, &sequence_blink_yellow_100);
    notification_message(app->notifications, &sequence_single_vibro);
}

/* ------------------------------------------------------------------ */
/* Log en la carpeta del engagement                                    */
/* ------------------------------------------------------------------ */
static void rg_log(RgApp* app, const char* msg) {
    if(!app->state.armed || app->state.folder[0] == '\0') return;

    FuriString* path = furi_string_alloc();
    furi_string_printf(path, "%s/engagement.log", app->state.folder);

    File* file = storage_file_alloc(app->storage);
    if(storage_file_open(file, furi_string_get_cstr(path), FSAM_WRITE, FSOM_OPEN_APPEND)) {
        DateTime dt;
        furi_hal_rtc_get_datetime(&dt);
        FuriString* line = furi_string_alloc();
        furi_string_printf(
            line,
            "[%02u:%02u:%02u] RoE_Guard: %s\n",
            dt.hour,
            dt.minute,
            dt.second,
            msg);
        storage_file_write(file, furi_string_get_cstr(line), furi_string_size(line));
        furi_string_free(line);
    }
    storage_file_close(file);
    storage_file_free(file);
    furi_string_free(path);
}

/* ------------------------------------------------------------------ */
/* Callbacks del listado                                               */
/* ------------------------------------------------------------------ */

/* Cambio de FASE */
static void rg_phase_changed(VariableItem* item) {
    RgApp* app = variable_item_get_context(item);
    uint8_t idx = variable_item_get_current_value_index(item);

    if(idx == 1) {
        /* Intento de pasar a ACTIVA: requiere confirmacion RoE */
        if(!app->state.armed) {
            /* no deberia ocurrir (item bloqueado), pero por seguridad */
            variable_item_set_current_value_index(item, 0);
            variable_item_set_current_value_text(item, phase_names[0]);
            rg_fb_warn(app);
            return;
        }
        /* revertimos visualmente hasta confirmar */
        variable_item_set_current_value_index(item, 0);
        variable_item_set_current_value_text(item, phase_names[0]);
        app->pending_kind = RgPendingPhaseActive;
        rg_switch(app, RgViewConfirm);
    } else {
        /* Pasar a PASIVA: siempre permitido y ademas desactiva todo (seguro) */
        app->state.phase_active = false;
        for(size_t i = 0; i < RoeFamilyCount; i++) {
            app->state.family_enabled[i] = false;
        }
        roe_save(app->storage, &app->state);
        rg_log(app, "Fase PASIVA (todas las PoC deshabilitadas)");
        rg_fb_warn(app);
        rg_build_list(app); /* refresca bloqueos */
    }
}

/* Cambio de una familia (habilitar/deshabilitar PoC) */
static void rg_family_changed(VariableItem* item) {
    RgApp* app = variable_item_get_context(item);

    /* localizar que familia es */
    RoeFamily fam = RoeFamilyCount;
    for(size_t i = 0; i < RoeFamilyCount; i++) {
        if(s_family_items[i] == item) {
            fam = (RoeFamily)i;
            break;
        }
    }
    if(fam == RoeFamilyCount) return;

    uint8_t idx = variable_item_get_current_value_index(item);
    if(idx == 1) {
        /* habilitar PoC: exige fase ACTIVA + confirmacion */
        if(!app->state.armed || !app->state.phase_active) {
            variable_item_set_current_value_index(item, 0);
            variable_item_set_current_value_text(item, onoff[0]);
            rg_fb_warn(app);
            return;
        }
        variable_item_set_current_value_index(item, 0);
        variable_item_set_current_value_text(item, onoff[0]);
        app->pending_kind = RgPendingFamily;
        app->pending_family = fam;
        rg_switch(app, RgViewConfirm);
    } else {
        /* deshabilitar: direccion segura, inmediato */
        app->state.family_enabled[fam] = false;
        roe_save(app->storage, &app->state);
        FuriString* m = furi_string_alloc();
        furi_string_printf(m, "PoC deshabilitada: %s", roe_family_name(fam));
        rg_log(app, furi_string_get_cstr(m));
        furi_string_free(m);
        rg_fb_warn(app);
    }
}

/* OK sobre un item (solo nos interesa "Ayuda / RoE") */
static void rg_enter_callback(void* context, uint32_t index) {
    RgApp* app = context;
    if(index == RG_IDX_HELP) {
        rg_switch(app, RgViewInfo);
    }
}

/* ------------------------------------------------------------------ */
/* Construccion del listado                                            */
/* ------------------------------------------------------------------ */
static void rg_build_list(RgApp* app) {
    variable_item_list_reset(app->list);
    variable_item_list_set_header(app->list, "RoE_Guard");

    VariableItem* it;

    /* Estado (solo lectura) */
    it = variable_item_list_add(app->list, "Estado", 1, NULL, app);
    variable_item_set_current_value_text(it, app->state.armed ? "ARMADO" : "SIN ARMAR");

    /* Fase */
    VariableItem* phase_it = variable_item_list_add(app->list, "Fase", 2, rg_phase_changed, app);
    variable_item_set_current_value_index(phase_it, app->state.phase_active ? 1 : 0);
    variable_item_set_current_value_text(phase_it, phase_names[app->state.phase_active ? 1 : 0]);
    if(!app->state.armed) {
        variable_item_set_locked(phase_it, true, "Inicia el\nengagement\nprimero");
    }

    /* Familias */
    for(size_t i = 0; i < RoeFamilyCount; i++) {
        s_family_items[i] =
            variable_item_list_add(app->list, roe_family_name(i), 2, rg_family_changed, app);
        variable_item_set_current_value_index(
            s_family_items[i], app->state.family_enabled[i] ? 1 : 0);
        variable_item_set_current_value_text(
            s_family_items[i], onoff[app->state.family_enabled[i] ? 1 : 0]);
        if(!app->state.armed) {
            variable_item_set_locked(s_family_items[i], true, "Inicia el\nengagement");
        } else if(!app->state.phase_active) {
            variable_item_set_locked(
                s_family_items[i], true, "Fase PASIVA:\nPoC intrusiva\ndeshabilitada");
        }
    }

    /* Ayuda / RoE */
    it = variable_item_list_add(app->list, "Ayuda / RoE", 1, NULL, app);
    variable_item_set_current_value_text(it, ">");

    variable_item_list_set_enter_callback(app->list, rg_enter_callback, app);
}

/* ------------------------------------------------------------------ */
/* Dialogo de confirmacion                                             */
/* ------------------------------------------------------------------ */
static void rg_dialog_callback(DialogExResult result, void* context) {
    RgApp* app = context;

    if(result == DialogExResultRight) {
        /* Si, autorizado */
        if(app->pending_kind == RgPendingPhaseActive) {
            app->state.phase_active = true;
            roe_save(app->storage, &app->state);
            rg_log(app, "Fase ACTIVA habilitada (RoE confirmado)");
            rg_fb_ok(app);
        } else if(app->pending_kind == RgPendingFamily) {
            app->state.family_enabled[app->pending_family] = true;
            roe_save(app->storage, &app->state);
            FuriString* m = furi_string_alloc();
            furi_string_printf(
                m, "PoC habilitada: %s (RoE confirmado)", roe_family_name(app->pending_family));
            rg_log(app, furi_string_get_cstr(m));
            furi_string_free(m);
            rg_fb_ok(app);
        }
    } else if(result == DialogExResultLeft) {
        /* No: no se cambia nada */
        rg_fb_warn(app);
    }

    app->pending_kind = RgPendingNone;
    rg_build_list(app);
    rg_switch(app, RgViewList);
}

static void rg_build_confirm(RgApp* app) {
    dialog_ex_reset(app->dialog);
    dialog_ex_set_context(app->dialog, app);
    dialog_ex_set_result_callback(app->dialog, rg_dialog_callback);
    dialog_ex_set_header(app->dialog, "Autorizacion RoE", 64, 4, AlignCenter, AlignTop);

    static char body[192];
    if(app->pending_kind == RgPendingPhaseActive) {
        snprintf(
            body,
            sizeof(body),
            "Vas a habilitar FASE ACTIVA\n(acciones intrusivas).\n"
            "Cliente: %s\n¿Objetivo autorizado en RoE?",
            app->state.client);
    } else if(app->pending_kind == RgPendingFamily) {
        snprintf(
            body,
            sizeof(body),
            "Habilitar PoC intrusiva:\n%s\nCliente: %s\n¿Objetivo autorizado en RoE?",
            roe_family_name(app->pending_family),
            app->state.client);
    } else {
        snprintf(body, sizeof(body), "¿Objetivo autorizado en RoE?");
    }
    dialog_ex_set_text(app->dialog, body, 64, 22, AlignCenter, AlignTop);
    dialog_ex_set_left_button_text(app->dialog, "No");
    dialog_ex_set_right_button_text(app->dialog, "Si");
}

/* ------------------------------------------------------------------ */
/* Info / Ayuda                                                        */
/* ------------------------------------------------------------------ */
static void rg_build_info(RgApp* app) {
    widget_reset(app->info);
    widget_add_text_scroll_element(
        app->info,
        0,
        0,
        128,
        64,
        "\e#RoE_Guard\e#\n"
        "Gobierna las acciones\n"
        "PoC de toda la suite.\n \n"
        "FASE PASIVA: solo\n"
        "deteccion y lectura.\n"
        "FASE ACTIVA: permite\n"
        "PoC intrusivas, familia\n"
        "a familia y con\n"
        "confirmacion RoE.\n \n"
        "Pasar a PASIVA apaga\n"
        "TODAS las PoC al\n"
        "instante (parada segura).\n \n"
        "Estado compartido en\n"
        "/ext/apps_data/\n"
        "redteam_suite/roe.conf\n \n"
        "Uso solo bajo contrato\n"
        "y RoE firmadas.");
}

/* ------------------------------------------------------------------ */
/* ViewDispatcher                                                      */
/* ------------------------------------------------------------------ */
static void rg_switch(RgApp* app, RgView view) {
    if(view == RgViewConfirm) {
        rg_build_confirm(app);
    } else if(view == RgViewInfo) {
        rg_build_info(app);
    }
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

static bool rg_navigation_callback(void* context) {
    RgApp* app = context;
    if(app->current_view == RgViewList) {
        return false; /* salir */
    }
    app->pending_kind = RgPendingNone;
    rg_build_list(app);
    rg_switch(app, RgViewList);
    return true;
}

/* ------------------------------------------------------------------ */
/* Ciclo de vida                                                       */
/* ------------------------------------------------------------------ */
static RgApp* rg_app_alloc(void) {
    RgApp* app = malloc(sizeof(RgApp));

    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);

    app->current_view = RgViewList;
    app->pending_kind = RgPendingNone;
    app->pending_family = RoeFamilyNfc;

    /* Cargar estado vigente (lo publica Engagement_Mode al armar) */
    roe_load(app->storage, &app->state);

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, rg_navigation_callback);

    app->list = variable_item_list_alloc();
    app->dialog = dialog_ex_alloc();
    app->info = widget_alloc();

    rg_build_list(app);

    view_dispatcher_add_view(app->view_dispatcher, RgViewList, variable_item_list_get_view(app->list));
    view_dispatcher_add_view(app->view_dispatcher, RgViewConfirm, dialog_ex_get_view(app->dialog));
    view_dispatcher_add_view(app->view_dispatcher, RgViewInfo, widget_get_view(app->info));

    return app;
}

static void rg_app_free(RgApp* app) {
    view_dispatcher_remove_view(app->view_dispatcher, RgViewList);
    view_dispatcher_remove_view(app->view_dispatcher, RgViewConfirm);
    view_dispatcher_remove_view(app->view_dispatcher, RgViewInfo);

    variable_item_list_free(app->list);
    dialog_ex_free(app->dialog);
    widget_free(app->info);
    view_dispatcher_free(app->view_dispatcher);

    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
}

int32_t roe_guard_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(RG_TAG, "RoE_Guard iniciado");

    RgApp* app = rg_app_alloc();
    rg_switch(app, RgViewList);
    view_dispatcher_run(app->view_dispatcher);
    rg_app_free(app);

    return 0;
}
