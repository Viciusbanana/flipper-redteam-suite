/**
 * @file roe_guard.h
 * RoE_Guard - Guardian de autorizacion de la suite de pentest.
 * Estado de la app.
 */
#pragma once

#include "roe_shared.h"

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_rtc.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/variable_item_list.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>

#define RG_TAG "RoE_Guard"

typedef enum {
    RgViewList,
    RgViewConfirm,
    RgViewInfo,
} RgView;

/* Que esta esperando confirmar el dialogo */
typedef enum {
    RgPendingNone,
    RgPendingPhaseActive, /* pasar a fase ACTIVA         */
    RgPendingFamily, /* habilitar una familia (PoC) */
} RgPendingKind;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;

    VariableItemList* list;
    DialogEx* dialog;
    Widget* info;

    RoeState state;

    RgView current_view;
    RgPendingKind pending_kind;
    RoeFamily pending_family;
} RgApp;
