/**
 * @file voltage_alert.c
 * Voltage_Alert - Familia Hardware/GPIO.  (version 0.9 - VERIFICAR EN BANCO)
 *
 * Lee el voltaje de un pin GPIO por ADC y avisa (LED) si supera un umbral.
 *
 * AVISOS IMPORTANTES (por eso es 0.9 y no 1.0):
 *  - El mapa pin->canal ADC del STM32WB55 esta puesto por defecto a
 *    PC0 (pin 16) = canal 1. CONFIRMA este mapa con una fuente conocida
 *    (p. ej. 1.80 V de referencia) antes de fiarte de la lectura.
 *  - El ADC mide como maximo ~3.3 V directos. Para 5 V o mas necesitas un
 *    divisor resistivo externo; sin el, un sobrevoltaje puede danar el pin.
 *    Esta app NO protege el hardware: solo informa de 0-3.3 V.
 *
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_gpio.h>
#include <furi_hal_resources.h>
#include <furi_hal_adc.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/widget.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>

#define VA_TAG "VoltageAlert"
#define VA_VIEW 0

/* AJUSTAR TRAS VERIFICAR EN BANCO: pin medido y su canal ADC */
#define VA_PIN (&gpio_ext_pc0) /* pin 16 */
#define VA_CHANNEL FuriHalAdcChannel1
#define VA_THRESHOLD_V 3.0f /* umbral de aviso */

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    NotificationApp* notifications;
    Widget* widget;
    FuriHalAdcHandle* adc;
    float voltage;
} VaApp;

static void va_render(VaApp* app) {
    widget_reset(app->widget);
    widget_add_string_element(
        app->widget, 64, 0, AlignCenter, AlignTop, FontPrimary, "Voltage Alert");

    FuriString* s = furi_string_alloc();
    int mv = (int)(app->voltage * 1000.0f);
    furi_string_cat_printf(s, "Pin 16 (PC0): %d mV\n", mv);
    if(app->voltage >= VA_THRESHOLD_V) {
        furi_string_cat_printf(s, "\e#>%d.%d V: ALTO\e#\n", (int)VA_THRESHOLD_V, 0);
    } else {
        furi_string_cat_printf(s, "Dentro de rango\n");
    }
    furi_string_cat_printf(
        s, "\n0.9: canal ADC y calibr.\nA CONFIRMAR en banco.\nMax 3.3V directo.");
    widget_add_text_box_element(
        app->widget, 0, 13, 128, 51, AlignLeft, AlignTop, furi_string_get_cstr(s), false);
    furi_string_free(s);
}

static void va_tick(void* context) {
    VaApp* app = context;
    uint16_t raw = furi_hal_adc_read(app->adc, VA_CHANNEL);
    app->voltage = furi_hal_adc_convert_to_voltage(app->adc, raw);
    if(app->voltage >= VA_THRESHOLD_V) {
        notification_message(app->notifications, &sequence_blink_red_100);
    }
    va_render(app);
}

static bool va_navigation_cb(void* context) {
    UNUSED(context);
    return false;
}

int32_t voltage_alert_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(VA_TAG, "Voltage_Alert iniciado (0.9)");

    VaApp* app = malloc(sizeof(VaApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->notifications = furi_record_open(RECORD_NOTIFICATION);
    app->voltage = 0.0f;

    /* Pin en modo analogico para medir */
    furi_hal_gpio_init(VA_PIN, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
    app->adc = furi_hal_adc_acquire();
    furi_hal_adc_configure(app->adc);

    app->widget = widget_alloc();
    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, va_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, va_tick, 400);
    view_dispatcher_add_view(app->view_dispatcher, VA_VIEW, widget_get_view(app->widget));

    va_render(app);
    view_dispatcher_switch_to_view(app->view_dispatcher, VA_VIEW);
    view_dispatcher_run(app->view_dispatcher);

    furi_hal_adc_release(app->adc);
    furi_hal_gpio_init(VA_PIN, GpioModeAnalog, GpioPullNo, GpioSpeedLow);

    view_dispatcher_remove_view(app->view_dispatcher, VA_VIEW);
    widget_free(app->widget);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_NOTIFICATION);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
