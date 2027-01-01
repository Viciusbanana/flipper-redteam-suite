/**
 * @file red_team_hub.h
 * RedTeam_Hub - Lanzador unico de la suite de pentest fisico.
 * Menu en espanol con las 6 familias; lanza apps propias (.fap) y nativas de
 * Momentum via loader. Firmware: Momentum dev.
 * Uso exclusivo bajo contrato / Rules of Engagement.
 */
#pragma once

#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>
#include <loader/loader.h>

#define HUB_TAG "RedTeamHub"

typedef enum {
    HubViewMain,
    HubViewFamily,
    HubViewMsg,
} HubView;

/* Una entrada lanzable: app nativa (por nombre) o .fap propia (por appid,
 * se busca su ruta real en /ext/apps/<cat>/<appid>.fap). target vacio = sin
 * accion (placeholder, p. ej. requiere hardware externo). */
typedef struct {
    const char* label;
    bool native;
    const char* target;
} HubEntry;

/* Una familia: nombre + tabla de entradas */
typedef struct {
    const char* name;
    const HubEntry* entries;
    size_t count;
} HubFamily;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;

    Submenu* main_menu;
    Submenu* family_menu;
    Widget* msg;

    HubView current_view;
    size_t current_family;
} HubApp;
