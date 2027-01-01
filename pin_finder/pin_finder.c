/**
 * @file pin_finder.c
 * Pin_Finder - Familia Hardware/GPIO.
 * Diagnostico de SOLO LECTURA del header GPIO: muestrea cada pin externo y
 * estima su funcion por el nivel logico (ALTO=posible VCC, BAJO=posible GND,
 * CAMBIA=actividad/datos, posible TX). Ayuda a identificar puntos de prueba en
 * bring-up de hardware. No escribe en ningun pin.
 * Firmware objetivo: Momentum dev. Uso exclusivo bajo contrato / RoE.
 */

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_gpio.h>
#include <furi_hal_resources.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/widget.h>

#define PF_TAG "PinFinder"
#define PF_VIEW 0
#define PF_SAMPLES 12

typedef struct {
    const char* label; /* numero de pin del header + senal */
    const GpioPin* pin;
} PfPin;

/* Pines externos del header GPIO del Flipper (los seguros de muestrear) */
static const PfPin pf_pins[] = {
    {"2 PA7", &gpio_ext_pa7},
    {"3 PA6", &gpio_ext_pa6},
    {"4 PA4", &gpio_ext_pa4},
    {"5 PB3", &gpio_ext_pb3},
    {"6 PB2", &gpio_ext_pb2},
    {"7 PC3", &gpio_ext_pc3},
    {"13 TX", &gpio_usart_tx},
    {"14 RX", &gpio_usart_rx},
    {"15 PC1", &gpio_ext_pc1},
    {"16 PC0", &gpio_ext_pc0},
};
#define PF_PIN_COUNT (sizeof(pf_pins) / sizeof(pf_pins[0]))

typedef struct {
    Gui* gui;
    ViewDispatcher* view_dispatcher;
    Widget* widget;
} PfApp;

/* Clasifica un pin: 0=BAJO estable, 1=ALTO estable, 2=cambia (actividad) */
static int pf_sample_pin(const GpioPin* pin) {
    furi_hal_gpio_init(pin, GpioModeInput, GpioPullNo, GpioSpeedLow);
    bool first = furi_hal_gpio_read(pin);
    bool changed = false;
    for(int i = 0; i < PF_SAMPLES; i++) {
        furi_delay_ms(1);
        if(furi_hal_gpio_read(pin) != first) {
            changed = true;
            break;
        }
    }
    /* Dejar el pin en analogico (estado seguro, alta impedancia) */
    furi_hal_gpio_init(pin, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
    if(changed) return 2;
    return first ? 1 : 0;
}

static void pf_refresh(PfApp* app) {
    FuriString* s = furi_string_alloc();
    furi_string_cat_printf(s, "\e#Pin Finder\e#  (solo lectura)\n");
    for(size_t i = 0; i < PF_PIN_COUNT; i++) {
        int st = pf_sample_pin(pf_pins[i].pin);
        const char* txt = st == 2 ? "CAMBIA (TX/datos?)" : (st == 1 ? "ALTO (VCC?)" : "BAJO (GND?)");
        furi_string_cat_printf(s, "%-7s %s\n", pf_pins[i].label, txt);
    }
    furi_string_cat_printf(s, "\nActualiza solo. Atras: salir");

    widget_reset(app->widget);
    widget_add_text_scroll_element(app->widget, 0, 0, 128, 64, furi_string_get_cstr(s));
    furi_string_free(s);
}

static void pf_tick(void* context) {
    pf_refresh((PfApp*)context);
}

static bool pf_navigation_cb(void* context) {
    UNUSED(context);
    return false; /* salir */
}

int32_t pin_finder_app(void* p) {
    UNUSED(p);
    FURI_LOG_I(PF_TAG, "Pin_Finder iniciado");

    PfApp* app = malloc(sizeof(PfApp));
    app->gui = furi_record_open(RECORD_GUI);
    app->widget = widget_alloc();

    app->view_dispatcher = view_dispatcher_alloc();
    view_dispatcher_attach_to_gui(app->view_dispatcher, app->gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_set_event_callback_context(app->view_dispatcher, app);
    view_dispatcher_set_navigation_event_callback(app->view_dispatcher, pf_navigation_cb);
    view_dispatcher_set_tick_event_callback(app->view_dispatcher, pf_tick, 500);
    view_dispatcher_add_view(app->view_dispatcher, PF_VIEW, widget_get_view(app->widget));

    pf_refresh(app);
    view_dispatcher_switch_to_view(app->view_dispatcher, PF_VIEW);
    view_dispatcher_run(app->view_dispatcher);

    view_dispatcher_remove_view(app->view_dispatcher, PF_VIEW);
    widget_free(app->widget);
    view_dispatcher_free(app->view_dispatcher);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
