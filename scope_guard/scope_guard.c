/**
 * @file scope_guard.c
 * Scope_Guard - Familia Utilidades.
 * Panel de SOLO LECTURA del alcance autorizado (Rules of Engagement): muestra
 * cliente, fase y familias PoC habilitadas segun RoE_Guard. Si la fase es
 * ACTIVA, avisa (LED amarillo) de que hay acciones intrusivas habilitadas.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include "roe_shared.h"

#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>

#define SG_TAG "ScopeGuard"
#define SG_VIEW 0

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Widget* widget;
    RoeState state;
} SgApp;

static void sg_refresh(SgApp* app) {
    roe_load(app->storage, &app->state);

    widget_reset(app->widget);

    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Scope Guard\e#\n");
    furi_string_cat_printf(s, "Cliente: %s\n", app->state.client);
    furi_string_cat_printf(s, "Estado: %s\n", app->state.armed ? "ARMADO" : "SIN ARMAR");
    furi_string_cat_printf(
        s, "Fase: %s\n", app->state.phase_active ? "ACTIVA (intrusivo)" : "PASIVA");
    furi_string_cat_printf(s, "\n\e#PoC habilitadas:\e#\n");
    bool any = false;
    for(size_t i = 0; i < RoeFamilyCount; i++) {
        if(app->state.family_enabled[i]) {
            furi_string_cat_printf(s, "- %s\n", roe_family_name(i));
            any = true;
        }
    }
    if(!any) furi_string_cat_printf(s, "(ninguna)\n");

    if(app->state.folder[0]) {
        furi_string_cat_printf(s, "\n\e#Carpeta:\e#\n%s\n", app->state.folder);
    }
    furi_string_cat_printf(s, "\nAtras: salir");

    widget_add_text_scroll_element(app->widget, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);

    /* Aviso visual si hay acciones intrusivas habilitadas */
    if(app->state.armed && app->state.phase_active) {
        notification_message(app->notifications, &sequence_blink_yellow_100);
    } else {
        notification_message(app->notifications, &sequence_blink_green_10);
    }
}

/* El Widget no captura OK por si mismo; usamos el callback de entrada de la
 * View via input: para refrescar basta reentrar. Para mantenerlo simple y sin
 * pantallas muertas, Atras sale y no hay mas vistas. */
static bool sg_navigation_cb(void* context) {
    UNUSED(context);
    return false; /* salir */
}

int32_t scope_guard_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(SG_TAG, "Scope_Guard iniciado");

    SgApp* app = malloc(sizeof(SgApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->widget = widget_alloc();

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, sg_navigation_cb);
    view_dispatcher_add_view(app->view_dispatcher, SG_VIEW, widget_get_view(app->widget));

    sg_refresh(app);
    view_dispatcher_switch_to_view(app->view_dispatcher, SG_VIEW);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, SG_VIEW);
    widget_free(app->widget);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
