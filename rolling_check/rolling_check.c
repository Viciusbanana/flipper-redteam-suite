/**
 * @file rolling_check.c
 * Rolling_Check - Familia Sub-GHz.
 * Analiza un fichero .sub ya capturado (con la app Sub-GHz nativa) y determina
 * si el mando usa CODIGO RODANTE (KeeLoq, Security+ 2.0, etc. -> no reproducible
 * por simple replay) o CODIGO FIJO (Princeton, CAME, etc. -> vulnerable a
 * replay). Pura lectura de ficheros; no toca la radio.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include <furi.h>
#include <string.h>
#include <storage/storage.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>

#define RC_TAG "RollingCheck"
#define RC_DIR "/ext/subghz"
#define RC_MAX_FILES 40
#define RC_NAME_LEN 64

typedef enum {
    RcViewMenu,
    RcViewResult,
} RcView;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Storage* storage;
    Submenu* menu;
    Widget* result;
    RcView current_view;
    char names[RC_MAX_FILES][RC_NAME_LEN];
    size_t count;
} RcApp;

/* Protocolos de codigo RODANTE conocidos (no replay directo) */
static const char* const rolling_protocols[] = {
    "KeeLoq",
    "Security+ 2.0",
    "Star Line",
    "StarLine",
    "Alutech",
    "Nice FloR",
    "CAME Atomo",
    "Hormann",
    "Honeywell",
    "Marantec",
};
#define ROLLING_COUNT (sizeof(rolling_protocols) / sizeof(rolling_protocols[0]))

static void rc_switch(RcApp* app, RcView view) {
    app->current_view = view;
    view_dispatcher_switch_to_view(app->view_dispatcher, view);
}

/* Extrae el valor de "Protocol:" del contenido .sub en out */
static bool rc_extract_protocol(const char* buf, char* out, size_t out_len) {
    const char* p = strstr(buf, "Protocol:");
    if(!p) return false;
    p += strlen("Protocol:");
    while(*p == ' ') p++;
    size_t i = 0;
    while(*p && *p != '\n' && *p != '\r' && i < out_len - 1) {
        out[i++] = *p++;
    }
    out[i] = '\0';
    return true;
}

static void rc_analyze(RcApp* app, const char* fname) {
    FuriString* path = furi_string_alloc();
    furi_string_printf(path, "%s/%s", RC_DIR, fname);

    char proto[40] = {0};
    bool got = false;
    File* file = storage_file_alloc(app->storage);
    if(storage_file_open(file, furi_string_get_cstr(path), FSAM_READ, FSOM_OPEN_EXISTING)) {
        char buf[1024];
        size_t n = storage_file_read(file, buf, sizeof(buf) - 1);
        buf[n] = '\0';
        got = rc_extract_protocol(buf, proto, sizeof(proto));
    }
    storage_file_close(file);
    storage_file_free(file);
    furi_string_free(path);

    const char* verdict;
    const char* detail;
    if(!got) {
        verdict = "Desconocido";
        detail = "No hay campo Protocol.\n¿Es un .sub RAW?\nUsa Read fijo primero.";
    } else {
        bool rolling = false;
        for(size_t i = 0; i < ROLLING_COUNT; i++) {
            if(strstr(proto, rolling_protocols[i]) != NULL) {
                rolling = true;
                break;
            }
        }
        if(rolling) {
            verdict = "RODANTE";
            detail = "Codigo rodante: no se\nreproduce por replay.\nRiesgo replay: BAJO.";
        } else {
            verdict = "FIJO";
            detail = "Codigo fijo: vulnerable\na replay directo.\nRiesgo replay: ALTO.";
        }
    }

    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#%s\e#\n", verdict);
    furi_string_cat_printf(s, "Protocolo: %s\n\n", got ? proto : "(n/d)");
    furi_string_cat_printf(s, "%s", detail);

    widget_reset(app->result);
    widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
    rc_switch(app, RcViewResult);
}

static void rc_menu_cb(void* context, uint32_t index) {
    RcApp* app = context;
    if(index < app->count) {
        rc_analyze(app, app->names[index]);
    }
}

/* Lista los .sub de /ext/subghz */
static void rc_scan_dir(RcApp* app) {
    app->count = 0;
    File* dir = storage_file_alloc(app->storage);
    if(storage_dir_open(dir, RC_DIR)) {
        FileInfo info;
        char name[RC_NAME_LEN];
        while(storage_dir_read(dir, &info, name, sizeof(name)) && app->count < RC_MAX_FILES) {
            if(info.flags & FSF_DIRECTORY) continue;
            size_t len = strlen(name);
            if(len > 4 && strcmp(name + len - 4, ".sub") == 0) {
                strncpy(app->names[app->count], name, RC_NAME_LEN - 1);
                app->names[app->count][RC_NAME_LEN - 1] = '\0';
                app->count++;
            }
        }
    }
    storage_dir_close(dir);
    storage_file_free(dir);
}

static void rc_build_menu(RcApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, "Rolling Check");
    if(app->count == 0) {
        submenu_add_item(app->menu, "(no hay .sub en SD)", 0xFFFF, rc_menu_cb, app);
    } else {
        for(size_t i = 0; i < app->count; i++) {
            submenu_add_item(app->menu, app->names[i], i, rc_menu_cb, app);
        }
    }
}

static bool rc_navigation_cb(void* context) {
    RcApp* app = context;
    if(app->current_view == RcViewMenu) return false;
    rc_switch(app, RcViewMenu);
    return true;
}

int32_t rolling_check_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(RC_TAG, "Rolling_Check iniciado");

    RcApp* app = malloc(sizeof(RcApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = RcViewMenu;
    app->count = 0;

    rc_scan_dir(app);

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, rc_navigation_cb);

    app->menu = submenu_alloc();
    app->result = widget_alloc();
    rc_build_menu(app);

    view_dispatcher_add_view(app->view_dispatcher, RcViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->view_dispatcher, RcViewResult, widget_get_view(app->result));

    rc_switch(app, RcViewMenu);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, RcViewMenu);
    view_dispatcher_remove_view(app->view_dispatcher, RcViewResult);
    submenu_free(app->menu);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
