/**
 * @file ducky_preflight.c
 * Ducky_PreFlight - Familia Puesto / HID (USB).
 * VALIDA un script BadUSB (.txt de /ext/badusb) ANTES de ejecutarlo en un
 * objetivo autorizado. NO teclea ni emula nada: solo lee el fichero y resume
 *   - numero de lineas / comandos reconocidos / desconocidos,
 *   - retardo total declarado,
 *   - que acciones potentes contiene (Run, powershell, descargas, etc.)
 * para que el operador sepa exactamente que hara el script y no lo lance a
 * ciegas. SOLO LECTURA. Momentum dev. Uso bajo contrato / RoE.
 */

#include "roe_shared.h"
#include <string.h>
#include <stdlib.h>

#include <furi.h>
#include <furi_hal_rtc.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>

#define DP_TAG "DuckyPreFlight"
#define DP_DIR "/ext/badusb"
#define DP_MAX_FILES 60
#define DP_BUF 8192

/* Comandos DuckyScript reconocidos (primer token de la linea) */
static const char* dp_known[] = {
    "REM",       "REM_BLOCK", "END_REM",      "STRING",   "STRINGLN", "DELAY",
    "DEFAULTDELAY", "DEFAULT_DELAY", "STRINGDELAY", "STRING_DELAY",
    "ENTER",     "GUI",       "WINDOWS",      "CTRL",     "CONTROL",  "ALT",
    "SHIFT",     "TAB",       "ESC",          "ESCAPE",   "SPACE",    "BACKSPACE",
    "DELETE",    "END",       "HOME",         "INSERT",   "PAGEUP",   "PAGEDOWN",
    "UP",        "DOWN",      "LEFT",         "RIGHT",    "UPARROW",  "DOWNARROW",
    "LEFTARROW", "RIGHTARROW","CAPSLOCK",     "PRINTSCREEN","MENU",   "APP",
    "F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12",
    "REPEAT",    "HOLD",      "RELEASE",      "ALTCHAR",  "ALTSTRING","ALTCODE",
    "WAIT_FOR_BUTTON_PRESS", "ID", "LED", "SYSRQ", "NUMLOCK", "SCROLLLOCK",
};
#define DP_KNOWN_COUNT (sizeof(dp_known) / sizeof(dp_known[0]))

/* Cadenas "potentes" a destacar si aparecen en lineas STRING */
static const char* dp_notable[] = {
    "powershell", "cmd", "-enc", "-e ", "Invoke", "IEX", "iex", "http://",
    "https://", "bitsadmin", "certutil", "mshta", "regsvr32", "rundll32",
    "curl", "wget", "nc ", "ncat", "base64", "FromBase64",
};
#define DP_NOTABLE_COUNT (sizeof(dp_notable) / sizeof(dp_notable[0]))

typedef enum { DpViewPick, DpViewResult } DpView;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;
    Submenu* pick;
    Widget* result;
    DpView current_view;
    char files[DP_MAX_FILES][96];
    uint32_t file_count;
} DpApp;

static void dp_switch(DpApp* app, DpView v) {
    app->current_view = v;
    view_dispatcher_switch_to_view(app->view_dispatcher, v);
}

/* Primer token (mayusculas) de una linea -> out */
static void dp_first_token(const char* line, char* out, size_t out_len) {
    while(*line == ' ' || *line == '\t') line++;
    size_t i = 0;
    while(*line && *line != ' ' && *line != '\t' && *line != '\r' && *line != '\n' &&
          i < out_len - 1) {
        char c = *line++;
        if(c >= 'a' && c <= 'z') c = c - 'a' + 'A';
        out[i++] = c;
    }
    out[i] = 0;
}

static bool dp_is_known(const char* tok) {
    for(size_t i = 0; i < DP_KNOWN_COUNT; i++)
        if(strcmp(tok, dp_known[i]) == 0) return true;
    return false;
}

static void dp_analyze(DpApp* app, const char* name) {
    char full[160];
    snprintf(full, sizeof(full), "%s/%s", DP_DIR, name);

    char* buf = malloc(DP_BUF);
    size_t n = 0;
    bool truncated = false;
    File* f = storage_file_alloc(app->storage);
    if(storage_file_open(f, full, FSAM_READ, FSOM_OPEN_EXISTING)) {
        n = storage_file_read(f, buf, DP_BUF - 1);
        if(!storage_file_eof(f)) truncated = true;
        storage_file_close(f);
    }
    storage_file_free(f);
    buf[n] = 0;

    uint32_t lines = 0, known = 0, unknown = 0, strings = 0;
    uint32_t delay_total = 0, notable = 0;
    char first_unknown[32] = "";

    char* p = buf;
    while(*p) {
        char* eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char line[256];
        size_t cl = len < sizeof(line) - 1 ? len : sizeof(line) - 1;
        memcpy(line, p, cl);
        line[cl] = 0;

        /* linea no vacia */
        char* t = line;
        while(*t == ' ' || *t == '\t' || *t == '\r') t++;
        if(*t) {
            lines++;
            char tok[32];
            dp_first_token(line, tok, sizeof(tok));
            if(dp_is_known(tok)) {
                known++;
                if(strcmp(tok, "STRING") == 0 || strcmp(tok, "STRINGLN") == 0) {
                    strings++;
                    for(size_t k = 0; k < DP_NOTABLE_COUNT; k++)
                        if(strstr(line, dp_notable[k])) {
                            notable++;
                            break;
                        }
                } else if(strcmp(tok, "DELAY") == 0) {
                    const char* num = line + 5;
                    while(*num == ' ') num++;
                    delay_total += (uint32_t)atoi(num);
                }
            } else {
                unknown++;
                if(!first_unknown[0]) strncpy(first_unknown, tok, sizeof(first_unknown) - 1);
            }
        }
        if(!eol) break;
        p = eol + 1;
    }
    free(buf);

    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#%s\e#\n", name);
    if(n == 0) {
        furi_string_cat_printf(s, "Vacio o no se pudo leer.");
        notification_message(app->notifications, &sequence_error);
    } else {
        furi_string_cat_printf(s, "Lineas: %lu\n", (unsigned long)lines);
        furi_string_cat_printf(s, "Comandos OK: %lu\n", (unsigned long)known);
        furi_string_cat_printf(s, "Desconocidos: %lu", (unsigned long)unknown);
        if(unknown) furi_string_cat_printf(s, " (1o: %s)", first_unknown);
        furi_string_cat_printf(s, "\nSTRING: %lu\n", (unsigned long)strings);
        furi_string_cat_printf(s, "Retardo decl.: %lu ms\n", (unsigned long)delay_total);
        furi_string_cat_printf(s, "Acciones potentes: %lu\n", (unsigned long)notable);
        if(truncated) furi_string_cat_printf(s, "(script > 8KB: revisado parcial)\n");
        furi_string_cat_printf(
            s,
            "\n%s",
            (unknown || notable) ?
                "REVISAR antes de usar." :
                "Sintaxis basica OK.");
        notification_message(
            app->notifications,
            (unknown || notable) ? &sequence_blink_yellow_100 : &sequence_success);
    }
    widget_reset(app->result);
    widget_add_text_scroll_element(app->result, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void dp_pick_cb(void* context, uint32_t index) {
    DpApp* app = context;
    if(index < app->file_count) {
        dp_analyze(app, app->files[index]);
        dp_switch(app, DpViewResult);
    }
}

static void dp_scan_files(DpApp* app) {
    app->file_count = 0;
    File* dir = storage_file_alloc(app->storage);
    if(storage_dir_open(dir, DP_DIR)) {
        FileInfo info;
        char name[128];
        while(storage_dir_read(dir, &info, name, sizeof(name)) && app->file_count < DP_MAX_FILES) {
            if(info.flags & FSF_DIRECTORY) continue;
            size_t nl = strlen(name);
            if(nl < 5 || strcmp(name + nl - 4, ".txt") != 0) continue;
            strncpy(app->files[app->file_count], name, sizeof(app->files[0]) - 1);
            app->file_count++;
        }
        storage_dir_close(dir);
    }
    storage_file_free(dir);
}

static void dp_build_pick(DpApp* app) {
    submenu_reset(app->pick);
    submenu_set_header(app->pick, "Elegir script (.txt)");
    if(app->file_count == 0) {
        submenu_add_item(app->pick, "(no hay .txt en /ext/badusb)", 0xFFFF, dp_pick_cb, app);
    } else {
        for(uint32_t i = 0; i < app->file_count; i++)
            submenu_add_item(app->pick, app->files[i], i, dp_pick_cb, app);
    }
}

static bool dp_navigation_cb(void* context) {
    DpApp* app = context;
    if(app->current_view == DpViewPick) return false;
    dp_switch(app, DpViewPick);
    return true;
}

int32_t ducky_preflight_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(DP_TAG, "Ducky_PreFlight iniciado");

    DpApp* app = malloc(sizeof(DpApp));
    memset(app, 0, sizeof(DpApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->storage = furi_record_open(RECORD_STORAGE);
    app->current_view = DpViewPick;

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, dp_navigation_cb);

    app->pick = submenu_alloc();
    app->result = widget_alloc();
    dp_scan_files(app);
    dp_build_pick(app);
    view_dispatcher_add_view(app->view_dispatcher, DpViewPick, submenu_get_view(app->pick));
    view_dispatcher_add_view(app->view_dispatcher, DpViewResult, widget_get_view(app->result));

    dp_switch(app, DpViewPick);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, DpViewPick);
    view_dispatcher_remove_view(app->view_dispatcher, DpViewResult);
    submenu_free(app->pick);
    widget_free(app->result);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_STORAGE);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
