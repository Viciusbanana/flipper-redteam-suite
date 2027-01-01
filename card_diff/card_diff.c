/**
 * @file card_diff.c
 * Card_Diff - Familia Acceso NFC/RFID.
 * Compara DOS capturas ya guardadas (.nfc de /ext/nfc o .sub de /ext/subghz)
 * linea a linea y resume cuantas coinciden y cuantas cambian, mostrando las
 * primeras diferencias. Util para ver que cambia entre dos lecturas del mismo
 * objetivo (p.ej. un contador que avanza). SOLO LECTURA de ficheros guardados.
 * Momentum dev. Uso bajo contrato / RoE.
 */

#include "roe_shared.h"
#include <string.h>

#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>

#define CD_TAG "CardDiff"
#define CD_MAX_FILES 120
#define CD_BUF 8192

typedef enum { CdViewPickA, CdViewPickB, CdViewResult } CdView;

typedef struct {
    char display[72]; /* p.ej. nfc/foo.nfc */
    char path[160]; /* ruta absoluta */
} CdEntry;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* pick_a;
    Submenu* pick_b;
    Widget* result;
    CdView current_view;
    CdEntry files[CD_MAX_FILES];
    uint32_t file_count;
    uint32_t sel_a;
} CdApp;

static void cd_switch(CdApp* app, CdView v) {
    app->current_view = v;
    view_dispatcher_switch_to_view(app->view_dispatcher, v);
}

static void cd_scan_dir(CdApp* app, const char* dir_path, const char* label, const char* ext) {
    File* dir = storage_file_alloc(app->storage);
    if(storage_dir_open(dir, dir_path)) {
        FileInfo info;
        char name[128];
        while(storage_dir_read(dir, &info, name, sizeof(name)) && app->file_count < CD_MAX_FILES) {
            if(info.flags & FSF_DIRECTORY) continue;
            size_t nl = strlen(name);
            if(nl < 5 || strcmp(name + nl - 4, ext) != 0) continue;
            CdEntry* e = &app->files[app->file_count];
            snprintf(e->display, sizeof(e->display), "%s/%.60s", label, name);
            snprintf(e->path, sizeof(e->path), "%s/%s", dir_path, name);
            app->file_count++;
        }
        storage_dir_close(dir);
    }
    storage_file_free(dir);
}

/* Lee un fichero (hasta CD_BUF-1 bytes) a buf. Devuelve bytes leidos. */
static size_t cd_read(CdApp* app, const char* path, char* buf) {
    size_t n = 0;
    File* f = storage_file_alloc(app->storage);
    if(storage_file_open(f, path, FSAM_READ, FSOM_OPEN_EXISTING)) {
        n = storage_file_read(f, buf, CD_BUF - 1);
        storage_file_close(f);
    }
    storage_file_free(f);
    buf[n] = 0;
    return n;
}

/* Extrae la linea 'idx' (0-based) de un buffer a out (sin \r). Devuelve false
 * si no hay tantas lineas. */
static bool cd_line(const char* buf, uint32_t idx, char* out, size_t out_len) {
    const char* p = buf;
    uint32_t cur = 0;
    while(*p) {
        const char* eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        if(cur == idx) {
            while(len > 0 && (p[len - 1] == '\r')) len--;
            size_t cl = len < out_len - 1 ? len : out_len - 1;
            memcpy(out, p, cl);
            out[cl] = 0;
            return true;
        }
        cur++;
        if(!eol) break;
        p = eol + 1;
    }
    return false;
}

static uint32_t cd_count_lines(const char* buf) {
    uint32_t c = 0;
    const char* p = buf;
    while(*p) {
        c++;
        const char* eol = strchr(p, '\n');
        if(!eol) break;
        p = eol + 1;
    }
    return c;
}

static void cd_do_diff(CdApp* app, uint32_t ia, uint32_t ib) {
    char* a = malloc(CD_BUF);
    char* b = malloc(CD_BUF);
    cd_read(app, app->files[ia].path, a);
    cd_read(app, app->files[ib].path, b);

    uint32_t la = cd_count_lines(a);
    uint32_t lb = cd_count_lines(b);
    uint32_t maxl = la > lb ? la : lb;

    uint32_t equal = 0, diff = 0;
    FuriString* first = furi_string_alloc();
    uint32_t shown = 0;
    char lineA[160], lineB[160];
    for(uint32_t i = 0; i < maxl; i++) {
        bool hasA = cd_line(a, i, lineA, sizeof(lineA));
        bool hasB = cd_line(b, i, lineB, sizeof(lineB));
        bool same = hasA && hasB && strcmp(lineA, lineB) == 0;
        if(same) {
            equal++;
        } else {
            diff++;
            if(shown < 3) {
                furi_string_cat_printf(
                    first,
                    "L%lu:\n A: %.40s\n B: %.40s\n",
                    (unsigned long)(i + 1),
                    hasA ? lineA : "(falta)",
                    hasB ? lineB : "(falta)");
                shown++;
            }
        }
    }
    free(a);
    free(b);

    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Diff\e#\n");
    furi_string_cat_printf(s, "A: %s (%lu)\n", app->files[ia].display, (unsigned long)la);
    furi_string_cat_printf(s, "B: %s (%lu)\n", app->files[ib].display, (unsigned long)lb);
    furi_string_cat_printf(
        s, "Iguales: %lu  Distintas: %lu\n\n", (unsigned long)equal, (unsigned long)diff);
    if(diff == 0)
        furi_string_cat_printf(s, "Ficheros identicos.");
    else
        furi_string_cat_printf(s, "%s", furi_string_get_cstr(first));
    furi_string_free(first);

    notification_message(app->notifications, diff ? &sequence_blink_yellow_100 : &sequence_success);
    widget_reset(app->result);
    widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void cd_pick_a_cb(void* context, uint32_t index) {
    CdApp* app = context;
    if(index >= app->file_count) return;
    app->sel_a = index;
    cd_switch(app, CdViewPickB);
}

static void cd_pick_b_cb(void* context, uint32_t index) {
    CdApp* app = context;
    if(index >= app->file_count) return;
    cd_do_diff(app, app->sel_a, index);
    cd_switch(app, CdViewResult);
}

static void cd_build_menus(CdApp* app) {
    submenu_reset(app->pick_a);
    submenu_set_header(app->pick_a, "Fichero A");
    submenu_reset(app->pick_b);
    submenu_set_header(app->pick_b, "Fichero B");
    if(app->file_count == 0) {
        submenu_add_item(app->pick_a, "(sin .nfc ni .sub)", 0xFFFF, cd_pick_a_cb, app);
        submenu_add_item(app->pick_b, "(sin .nfc ni .sub)", 0xFFFF, cd_pick_b_cb, app);
        return;
    }
    for(uint32_t i = 0; i < app->file_count; i++) {
        submenu_add_item(app->pick_a, app->files[i].display, i, cd_pick_a_cb, app);
        submenu_add_item(app->pick_b, app->files[i].display, i, cd_pick_b_cb, app);
    }
}

static bool cd_navigation_cb(void* context) {
    CdApp* app = context;
    if(app->current_view == CdViewPickA) return false;
    if(app->current_view == CdViewPickB) {
        cd_switch(app, CdViewPickA);
        return true;
    }
    cd_switch(app, CdViewPickB);
    return true;
}

int32_t card_diff_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(CD_TAG, "Card_Diff iniciado");

    CdApp* app = malloc(sizeof(CdApp));
    memset(app, 0, sizeof(CdApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = CdViewPickA;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, cd_navigation_cb);

    app->pick_a = submenu_alloc();
    app->pick_b = submenu_alloc();
    app->result = widget_alloc();
    cd_scan_dir(app, "/ext/nfc", "nfc", ".nfc");
    cd_scan_dir(app, "/ext/subghz", "sub", ".sub");
    cd_build_menus(app);
    view_dispatcher_add_view(app->view_dispatcher, CdViewPickA, submenu_get_view(app->pick_a));
    view_dispatcher_add_view(app->view_dispatcher, CdViewPickB, submenu_get_view(app->pick_b));
    view_dispatcher_add_view(app->view_dispatcher, CdViewResult, widget_get_view(app->result));

    cd_switch(app, CdViewPickA);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, CdViewPickA);
    view_dispatcher_remove_view(app->view_dispatcher, CdViewPickB);
    view_dispatcher_remove_view(app->view_dispatcher, CdViewResult);
    submenu_free(app->pick_a);
    submenu_free(app->pick_b);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
