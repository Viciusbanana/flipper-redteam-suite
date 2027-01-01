/**
 * @file field_notes.c
 * Field_Notes - Familia Utilidades.
 * Notas de campo del operador con sello de hora, guardadas en
 * /ext/audits/<cliente>/field_notes.txt (o en el almacen de la suite si no hay
 * engagement activo). Teclado libre o notas rapidas predefinidas.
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
#include <gui/modules/text_input.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>

#define FN_TAG "FieldNotes"
#define FN_TEXT_LEN 96

typedef enum {
    FnViewMenu,
    FnViewText,
    FnViewQuick,
    FnViewResult,
} FnView;

typedef enum {
    FnMenuFree,
    FnMenuQuick,
} FnMenuItem;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* menu;
    Submenu* quick;
    TextInput* text_input;
    Widget* result;
    RoeState state;
    FnView current_view;
    char text_buf[FN_TEXT_LEN];
} FnApp;

static const char* const quick_notes[] = {
    "Acceso conseguido",
    "Credencial clonada",
    "Puesto desbloqueado",
    "Objetivo fuera de alcance",
    "Incidencia: detener",
};
#define QUICK_COUNT (sizeof(quick_notes) / sizeof(quick_notes[0]))

static void fn_switch(FnApp* app, FnView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

/* Devuelve la ruta del fichero de notas segun haya engagement o no */
static void fn_notes_path(FnApp* app, FuriString* out) {
    roe_load(app->storage, &app->state);
    if(app->state.armed && app->state.folder[0]) {
        furi_string_printf(out, "%s/field_notes.txt", app->state.folder);
    } else {
        storage_simply_mkdir(app->storage, ROE_DIR);
        furi_string_printf(out, "%s/field_notes.txt", ROE_DIR);
    }
}

static bool fn_append(FnApp* app, const char* text) {
    FuriString* path = furi_string_alloc();
    fn_notes_path(app, path);

    File* file = storage_file_alloc(app->storage);
    bool ok = false;
    if(storage_file_open(file, furi_string_get_cstr(path), FSAM_WRITE, FSOM_OPEN_APPEND)) {
        DateTime dt;
        furi_hal_rtc_get_datetime(&dt);
        FuriString* line = furi_string_alloc();
        furi_string_printf(
            line,
            "[%04u-%02u-%02u %02u:%02u] %s\n",
            dt.year,
            dt.month,
            dt.day,
            dt.hour,
            dt.minute,
            text);
        ok = storage_file_write(file, furi_string_get_cstr(line), furi_string_size(line)) ==
             furi_string_size(line);
        furi_string_free(line);
    }
    storage_file_close(file);
    storage_file_free(file);
    furi_string_free(path);
    return ok;
}

static void fn_show_result(FnApp* app, bool ok) {
    widget_reset(app->result);
    if(ok) {
        notification_message(app->notifications, &sequence_success);
        widget_add_string_element(
            app->result, 64, 10, AlignCenter, AlignCenter, FontPrimary, "Nota guardada");
        widget_add_text_box_element(
            app->result,
            0,
            28,
            128,
            34,
            AlignCenter,
            AlignTop,
            "Anadida a field_notes.txt\nde la auditoria.",
            false);
    } else {
        notification_message(app->notifications, &sequence_error);
        widget_add_string_element(
            app->result, 64, 10, AlignCenter, AlignCenter, FontPrimary, "Error");
        widget_add_text_box_element(
            app->result, 0, 28, 128, 34, AlignCenter, AlignTop, "No se pudo guardar.", false);
    }
    fn_switch(app, FnViewResult);
}

/* --- Nota libre (teclado) --- */
static void fn_text_done(void* context) {
    FnApp* app = context;
    bool ok = (app->text_buf[0] != '\0') && fn_append(app, app->text_buf);
    fn_show_result(app, ok);
}

/* --- Nota rapida --- */
static void fn_quick_cb(void* context, uint32_t index) {
    FnApp* app = context;
    if(index < QUICK_COUNT) {
        bool ok = fn_append(app, quick_notes[index]);
        fn_show_result(app, ok);
    }
}

static void fn_build_quick(FnApp* app) {
    submenu_reset(app->quick);
    submenu_set_header(app->quick, "Nota rapida");
    for(size_t i = 0; i < QUICK_COUNT; i++) {
        submenu_add_item(app->quick, quick_notes[i], i, fn_quick_cb, app);
    }
}

/* --- Menu --- */
static void fn_menu_cb(void* context, uint32_t index) {
    FnApp* app = context;
    if(index == FnMenuFree) {
        app->text_buf[0] = '\0';
        text_input_reset(app->text_input);
        text_input_set_header_text(app->text_input, "Nota de campo");
        text_input_set_result_callback(
            app->text_input, fn_text_done, app, app->text_buf, FN_TEXT_LEN, true);
        fn_switch(app, FnViewText);
    } else if(index == FnMenuQuick) {
        fn_build_quick(app);
        fn_switch(app, FnViewQuick);
    }
}

static void fn_build_menu(FnApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Field Notes");
    submenu_add_item(app->menu, "Nota libre (teclado)", FnMenuFree, fn_menu_cb, app);
    submenu_add_item(app->menu, "Nota rapida", FnMenuQuick, fn_menu_cb, app);
}

static bool fn_navigation_cb(void* context) {
    FnApp* app = context;
    if(app->current_view == FnViewMenu) return false;
    fn_switch(app, FnViewMenu);
    return true;
}

int32_t field_notes_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(FN_TAG, "Field_Notes iniciado");

    FnApp* app = malloc(sizeof(FnApp));
    memset(app, 0, sizeof(FnApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = FnViewMenu;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, fn_navigation_cb);

    app->menu = submenu_alloc();
    app->quick = submenu_alloc();
    app->text_input = text_input_alloc();
    app->result = widget_alloc();
    fn_build_menu(app);

    view_dispatcher_add_view(app->view_dispatcher, FnViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, FnViewText, text_input_get_view(app->text_input));
    view_dispatcher_add_view(app->view_dispatcher, FnViewQuick, submenu_get_view(app->quick));
    view_dispatcher_add_view(app->view_dispatcher, FnViewResult, widget_get_view(app->result));

    fn_switch(app, FnViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, FnViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, FnViewText);
    view_dispatcher_remove_view(app->view_dispatcher, FnViewQuick);
    view_dispatcher_remove_view(app->view_dispatcher, FnViewResult);
    submenu_free(app->menu);
    submenu_free(app->quick);
    text_input_free(app->text_input);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
