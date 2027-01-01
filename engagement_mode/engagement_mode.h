/**
 * @file engagement_mode.h
 * Engagement Mode - Suite de pentest fisico autorizado (Flipper Zero / Momentum dev)
 *
 * Define el estado de la aplicacion y las constantes compartidas.
 * Uso exclusivo bajo contrato / Rules of Engagement.
 */
#pragma once

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_rtc.h>

#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/variable_item_list.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/widget.h>

#include <notification/notification.h>
#include <notification/notification_messages.h>

#include <storage/storage.h>

#define ENG_TAG "EngagementMode"

/* Raiz donde se aislan las auditorias en la microSD */
#define ENG_AUDITS_ROOT "/ext/audits"

/* Longitudes de buffers */
#define ENG_PATH_LEN 128
#define ENG_DATE_LEN 16
#define ENG_LABEL_LEN 32

/* Identificadores de vista para el ViewDispatcher */
typedef enum {
    EngViewMenu,
    EngViewConfig,
    EngViewConfirm,
    EngViewStatus,
    EngViewAbout,
} EngView;

/* Entradas del submenu principal (index del callback) */
typedef enum {
    EngMenuArm,
    EngMenuConfig,
    EngMenuStatus,
    EngMenuAbout,
} EngMenuItem;

/* Eventos personalizados del ViewDispatcher */
typedef enum {
    EngCustomEventArm = 100,
    EngCustomEventDisarm,
} EngCustomEvent;

/* Estado global de la aplicacion */
typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;

    Submenu* submenu;
    VariableItemList* config_list;
    DialogEx* dialog;
    Widget* widget_status;
    Widget* widget_about;

    EngView current_view;

    /* Configuracion de la auditoria */
    uint8_t client_idx; /* indice en client_names[] */
    uint8_t type_idx; /* indice en type_names[]   */
    bool logging; /* escribir engagement.log  */
    bool armed; /* sesion iniciada          */

    char date_str[ENG_DATE_LEN]; /* YYYY-MM-DD */
    char folder_path[ENG_PATH_LEN]; /* /ext/audits/YYYY-MM-DD_Cliente */
} EngApp;
