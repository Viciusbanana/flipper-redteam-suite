/**
 * @file badge_risk_scorer.h
 * Badge_Risk_Scorer - Familia Acceso Fisico NFC/RFID.
 * Lee credenciales, puntua el riesgo y ejecuta PoC (emular/clonar UID)
 * gobernadas por RoE_Guard. Firmware: Momentum dev.
 * Uso exclusivo bajo contrato / Rules of Engagement.
 */
#pragma once

#include "roe_shared.h"

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_rtc.h>

#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/widget.h>
#include <gui/modules/dialog_ex.h>

#include <notification/notification.h>
#include <notification/notification_messages.h>
#include <storage/storage.h>
#include <loader/loader.h>

#include <lfrfid/lfrfid_worker.h>
#include <lfrfid/protocols/lfrfid_protocols.h>
#include <toolbox/protocols/protocol_dict.h>

#define BRS_TAG "BadgeRiskScorer"
#define BRS_UID_HEX_LEN 48
#define BRS_TECH_LEN 40

typedef enum {
    BViewMenu,
    BViewScan,
    BViewResult,
    BViewConfirm,
    BViewAction,
    BViewInfo,
} BView;

typedef enum {
    BMenuScanLf,
    BMenuNfcNative,
    BMenuAbout,
} BMenuItem;

/* Que PoC espera confirmacion */
typedef enum {
    BPendingNone,
    BPendingEmulate,
    BPendingClone,
    BPendingNfcNative,
} BPending;

/* Eventos desde el hilo del worker */
typedef enum {
    BEvtCardRead = 200,
    BEvtWriteOk,
    BEvtWriteFail,
} BEvt;

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Storage* storage;

    Submenu* submenu;
    Widget* scan;
    Widget* result;
    Widget* action;
    DialogEx* dialog;
    Widget* info;

    /* LF-RFID */
    ProtocolDict* dict;
    LFRFIDWorker* worker;
    bool worker_started;
    bool worker_busy; /* read/emulate/write activo */

    /* Estado de autorizacion */
    RoeState state;

    /* Tarjeta leida */
    bool have_card;
    ProtocolId protocol;
    char tech[BRS_TECH_LEN];
    char uid_hex[BRS_UID_HEX_LEN];
    const char* risk_level; /* "ALTO"/"MEDIO"/"BAJO" */

    BView current_view;
    BPending pending;
} BrsApp;
