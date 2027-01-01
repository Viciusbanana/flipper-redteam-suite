/**
 * @file engagement_timeline.c
 * Engagement_Timeline - Familia Utilidades.
 * Lee la carpeta de la auditoria activa (state.folder) y reune engagement.log
 * y field_notes.txt en un unico timeline_<fecha>.md con dos secciones
 * (Eventos y Notas), listo para el informe. SOLO LECTURA de logs existentes.
 * Momentum dev. Uso bajo contrato / RoE.
 */

#include "roe_shared.h"
#include <string.h>

#include <furi.h>
#include <furi_hal_rtc.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>

#define ET_TAG "EngTimeline"

typedef enum { EtViewMenu, EtViewResult } EtView;
typedef enum { EtMenuBuild, EtMenuAbout } EtMenuItem;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* menu;
    Widget* result;
    EtView current_view;
    RoeState state;
} EtApp;

static void et_switch(EtApp* app, EtView v) {
    app->current_view = v;
    view_dispatcher_switch_to_view(app->view_dispatcher, v);
}

/* Copia el contenido de src (si existe) al fichero abierto dst. Devuelve
 * cuantas lineas (aprox, por saltos de linea) se copiaron. */
static uint32_t et_append_file(EtApp* app, File* dst, const char* src_path) {
    uint32_t lines = 0;
    File* src = storage_file_alloc(app->storage);
    if(storage_file_open(src, src_path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        char buf[256];
        size_t n;
        while((n = storage_file_read(src, buf, sizeof(buf))) > 0) {
            storage_file_write(dst, buf, n);
            for(size_t i = 0; i < n; i++)
                if(buf[i] == '\n') lines++;
        }
        storage_file_close(src);
    }
    storage_file_free(src);
    return lines;
}

static void et_build(EtApp* app) {
    roe_load(app->storage, &app->state);
    if(!app->state.armed || !app->state.folder[0]) {
        widget_reset(app->result);
        widget_add_text_scroll_element(
            app->result,
            0,
            0,
            128,
            64,
            "\e#Sin engagement\e#\nArma primero una\nsesion con\nEngagement_Mode para\ntener carpeta de\ncliente.");
        notification_message(app->notifications, &sequence_blink_yellow_100);
        et_switch(app, EtViewResult);
        return;
    }

    char log_path[ROE_FOLDER_LEN + 24];
    char notes_path[ROE_FOLDER_LEN + 24];
    char out_path[ROE_FOLDER_LEN + 40];
    snprintf(log_path, sizeof(log_path), "%s/engagement.log", app->state.folder);
    snprintf(notes_path, sizeof(notes_path), "%s/field_notes.txt", app->state.folder);

    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);
    snprintf(
        out_path,
        sizeof(out_path),
        "%s/timeline_%04u%02u%02u_%02u%02u.md",
        app->state.folder,
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute);

    File* out = storage_file_alloc(app->storage);
    uint32_t ev = 0, nt = 0;
    bool out_ok = storage_file_open(out, out_path, FSAM_WRITE, FSOM_CREATE_ALWAYS);
    if(out_ok) {
        FuriString* hdr = furi_string_alloc();
        furi_string_printf(
            hdr,
            "# Timeline de la auditoria\n\nCliente: %s\nGenerado: %04u-%02u-%02u %02u:%02u\n\n## Eventos (engagement.log)\n\n```\n",
            app->state.client,
            dt.year,
            dt.month,
            dt.day,
            dt.hour,
            dt.minute);
        storage_file_write(out, furi_string_get_cstr(hdr), furi_string_size(hdr));
        furi_string_free(hdr);

        ev = et_append_file(app, out, log_path);

        const char* mid = "```\n\n## Notas de campo (field_notes.txt)\n\n```\n";
        storage_file_write(out, mid, strlen(mid));

        nt = et_append_file(app, out, notes_path);

        const char* tail = "```\n";
        storage_file_write(out, tail, strlen(tail));
        storage_file_close(out);
    }
    storage_file_free(out);

    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Timeline listo\e#\n");
    furi_string_cat_printf(s, "Cliente: %s\n", app->state.client);
    furi_string_cat_printf(s, "Eventos: ~%lu lineas\n", (unsigned long)ev);
    furi_string_cat_printf(s, "Notas: ~%lu lineas\n\n", (unsigned long)nt);
    furi_string_cat_printf(s, "Guardado:\n%s", out_ok ? out_path : "(no se pudo escribir)");
    notification_message(app->notifications, out_ok ? &sequence_success : &sequence_error);
    widget_reset(app->result);
    widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void et_menu_cb(void* context, uint32_t index) {
    EtApp* app = context;
    if(index == EtMenuBuild) {
        et_build(app);
    } else {
        widget_reset(app->result);
        widget_add_text_scroll_element(
            app->result,
            0,
            0,
            128,
            64,
            "\e#Engagement Timeline\e#\nReune engagement.log y\nfield_notes.txt del\ncliente en un unico\ntimeline .md.\nSolo lectura.");
    }
    et_switch(app, EtViewResult);
}

static void et_build_menu(EtApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Engagement Timeline");
    submenu_add_item(app->menu, "Generar timeline", EtMenuBuild, et_menu_cb, app);
    submenu_add_item(app->menu, "Acerca de", EtMenuAbout, et_menu_cb, app);
}

static bool et_navigation_cb(void* context) {
    EtApp* app = context;
    if(app->current_view == EtViewMenu) return false;
    et_switch(app, EtViewMenu);
    return true;
}

int32_t engagement_timeline_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(ET_TAG, "Engagement_Timeline iniciado");

    EtApp* app = malloc(sizeof(EtApp));
    memset(app, 0, sizeof(EtApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = EtViewMenu;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, et_navigation_cb);

    app->menu = submenu_alloc();
    app->result = widget_alloc();
    et_build_menu(app);
    view_dispatcher_add_view(app->view_dispatcher, EtViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, EtViewResult, widget_get_view(app->result));

    et_switch(app, EtViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, EtViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, EtViewResult);
    submenu_free(app->menu);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
