/**
 * @file report_export.c
 * Report_Export - Familia Utilidades.
 * Consolida el engagement.log (y field_notes.txt si existe) de la auditoria
 * activa en un informe Markdown dentro de /ext/audits/<cliente>/.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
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

#define RE_TAG "ReportExport"

typedef enum {
    ReViewMenu,
    ReViewResult,
} ReView;

typedef enum {
    ReMenuGenerate,
    ReMenuAbout,
} ReMenuItem;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* menu;
    Widget* result;
    RoeState state;
    ReView current_view;
} ReApp;

static void re_switch(ReApp* app, ReView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

/* Copia el contenido de un fichero de texto al informe (si existe) */
static size_t re_append_file(Storage* storage, File* out, const char* path, const char* section) {
    if(!storage_file_exists(storage, path)) return 0;
    File* in = storage_file_alloc(storage);
    size_t total = 0;
    if(storage_file_open(in, path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        if(section) storage_file_write(out, section, strlen(section));
        uint8_t buf[256];
        size_t n;
        while((n = storage_file_read(in, buf, sizeof(buf))) > 0) {
            storage_file_write(out, buf, n);
            total += n;
            if(n < sizeof(buf)) break;
        }
    }
    storage_file_close(in);
    storage_file_free(in);
    return total;
}

/* Genera el informe. Devuelve true y rellena out_path en exito. */
static bool re_generate(ReApp* app, char* out_path, size_t out_path_len, size_t* bytes) {
    roe_load(app->storage, &app->state);
    if(!app->state.armed || app->state.folder[0] == '\0') return false;

    DateTime dt;
    furi_hal_rtc_get_datetime(&dt);
    snprintf(
        out_path,
        out_path_len,
        "%s/report_%04u%02u%02u_%02u%02u.md",
        app->state.folder,
        dt.year,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute);

    File* out = storage_file_alloc(app->storage);
    bool ok = false;
    size_t total = 0;
    if(storage_file_open(out, out_path, FSAM_WRITE, FSOM_CREATE_ALWAYS)) {
        FuriString* head = furi_string_alloc();
        furi_string_printf(
            head,
            "# Informe de auditoria\n\n"
            "- Cliente: %s\n"
            "- Generado: %04u-%02u-%02u %02u:%02u:%02u\n"
            "- Carpeta: %s\n\n"
            "> Actividad realizada bajo Rules of Engagement firmadas.\n\n",
            app->state.client,
            dt.year,
            dt.month,
            dt.day,
            dt.hour,
            dt.minute,
            dt.second,
            app->state.folder);
        storage_file_write(out, furi_string_get_cstr(head), furi_string_size(head));
        furi_string_free(head);

        FuriString* p = furi_string_alloc();

        furi_string_printf(p, "%s/engagement.log", app->state.folder);
        total += re_append_file(
            app->storage, out, furi_string_get_cstr(p), "\n## Registro de actividad\n\n```\n");
        storage_file_write(out, "```\n", 4);

        furi_string_printf(p, "%s/field_notes.txt", app->state.folder);
        total += re_append_file(
            app->storage, out, furi_string_get_cstr(p), "\n## Notas de campo\n\n```\n");
        storage_file_write(out, "```\n", 4);

        furi_string_free(p);
        ok = true;
    }
    storage_file_close(out);
    storage_file_free(out);

    if(bytes) *bytes = total;
    return ok;
}

static void re_show_result(ReApp* app, const char* title, const char* body) {
    widget_reset(app->result);
    widget_add_string_element(app->result, 64, 4, AlignCenter, AlignTop, FontPrimary, title);
    widget_add_text_scroll_element(app->result, 0, 18, 128, 46, body);
    re_switch(app, ReViewResult);
}

static void re_menu_cb(void* context, uint32_t index) {
    ReApp* app = context;
    if(index == ReMenuGenerate) {
        char path[ROE_FOLDER_LEN + 40];
        size_t bytes = 0;
        if(re_generate(app, path, sizeof(path), &bytes)) {
            notification_message(app->notifications, &sequence_success);
            static char msg[ROE_FOLDER_LEN + 80];
            snprintf(msg, sizeof(msg), "Informe creado.\n%u bytes de logs.\n\n%s", (unsigned)bytes, path);
            re_show_result(app, "Informe OK", msg);
        } else {
            notification_message(app->notifications, &sequence_error);
            re_show_result(
                app,
                "Sin engagement",
                "No hay auditoria activa.\nArma una en\nEngagement_Mode\nantes de exportar.");
        }
    } else if(index == ReMenuAbout) {
        re_show_result(
            app,
            "Report Export",
            "Consolida el\nengagement.log y las\nnotas del cliente en un\n.md dentro de la carpeta\nde la auditoria.");
    }
}

static void re_build_menu(ReApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Report Export");
    submenu_add_item(app->menu, "Generar informe", ReMenuGenerate, re_menu_cb, app);
    submenu_add_item(app->menu, "Acerca de", ReMenuAbout, re_menu_cb, app);
}

static bool re_navigation_cb(void* context) {
    ReApp* app = context;
    if(app->current_view == ReViewMenu) return false;
    re_switch(app, ReViewMenu);
    return true;
}

int32_t report_export_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(RE_TAG, "Report_Export iniciado");

    ReApp* app = malloc(sizeof(ReApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = ReViewMenu;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, re_navigation_cb);

    app->menu = submenu_alloc();
    app->result = widget_alloc();
    re_build_menu(app);

    view_dispatcher_add_view(app->view_dispatcher, ReViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, ReViewResult, widget_get_view(app->result));

    re_switch(app, ReViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, ReViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, ReViewResult);
    submenu_free(app->menu);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
