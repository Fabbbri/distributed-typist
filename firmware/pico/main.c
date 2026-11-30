#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/pwm.h"
#include "armControl.h"
#include "statusProtocol.h"
#include "typistArmCalibration.h"
#include "tusb.h"

#include <string.h>

#define PWM_TICK_HZ 1000000
#define SERVO_PERIOD_US 20000
#define SERVO_MIN_PULSE_US 1000
#define SERVO_MAX_PULSE_US 2000

static ArmController arm;
static bool pwmReady;
// initializeServoSignals deja los tres comparadores a cero antes de habilitar PWM.
static unsigned int appliedPulses[3];
static const unsigned int servoPins[3] = {
    TYPIST_ARM_BASE_PIN, TYPIST_ARM_SHOULDER_PIN, TYPIST_ARM_ELBOW_PIN
};

/**
 * @brief Actualiza solo los pulsos modificados, conservando el paro de la máquina de estados.
 */
static void applyServoSignals(void) {
    if (!pwmReady) {
        return;
    }
    // Un nivel cero suprime los pulsos; no desconecta la alimentación externa de los servos.
    for (unsigned int axis = 0; axis < 3; axis++) {
        unsigned int pulse = arm.enabled[axis] ? SERVO_MIN_PULSE_US +
            (unsigned int)arm.positions[axis] *
            (SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US) / 180 : 0;

        // Como en el demo, una consigna estable no vuelve a escribir el comparador.
        // El periférico mantiene el tren de pulsos sin intervención del bucle USB.
        if (pulse != appliedPulses[axis]) {
            pwm_set_gpio_level(servoPins[axis], pulse);
            appliedPulses[axis] = pulse;
        }
    }
}

/**
 * @brief Configura PWM de 50 Hz sin emitir pulsos, respetando el bloque compartido de GP18/19.
 * @return true si el reloj admite la configuración; false con GPIO bajos.
 */
static bool initializeServoSignals(void) {
    float divider = (float)clock_get_hz(clk_sys) / PWM_TICK_HZ;

    // Primero fija todas las salidas en bajo, incluso si el reloj es incompatible.
    for (unsigned int axis = 0; axis < 3; axis++) {
        gpio_init(servoPins[axis]);
        gpio_set_dir(servoPins[axis], GPIO_OUT);
        gpio_put(servoPins[axis], 0);
    }
    if (divider < 1.0f || divider >= 256.0f) {
        return false;
    }
    for (unsigned int axis = 0; axis < 3; axis++) {
        unsigned int slice = pwm_gpio_to_slice_num(servoPins[axis]);

        pwm_set_enabled(slice, false);
        pwm_set_phase_correct(slice, false);
        pwm_set_clkdiv_mode(slice, PWM_DIV_FREE_RUNNING);
        pwm_set_output_polarity(slice, false, false);
        pwm_set_clkdiv(slice, divider);
        pwm_set_wrap(slice, SERVO_PERIOD_US - 1);
        pwm_set_counter(slice, 0);
        pwm_set_gpio_level(servoPins[axis], 0);
        appliedPulses[axis] = 0;
        gpio_set_function(servoPins[axis], GPIO_FUNC_PWM);
    }
    for (unsigned int axis = 0; axis < 3; axis++) {
        pwm_set_enabled(pwm_gpio_to_slice_num(servoPins[axis]), true);
    }
    return true;
}

/**
 * @brief Atiende estado y órdenes por EP0, sin bloquear durante el movimiento.
 * @param rhport Puerto raíz USB entregado por TinyUSB.
 * @param stage Etapa de la transferencia de control.
 * @param request Petición válida entregada por TinyUSB; no se conserva su puntero.
 * @return true si acepta la etapa, false para provocar STALL ante peticiones desconocidas.
 */
bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage,
                               const tusb_control_request_t *request) {
    static TypistStatusFrame response;
    static TypistCommandFrame command;
    uint32_t nowMs = to_ms_since_boot(get_absolute_time());

    // Los buffers estáticos existen durante las etapas DATA/ACK de la transferencia USB.
    if (request->bmRequestType == TYPIST_USB_REQUEST_TYPE &&
        request->bRequest == TYPIST_USB_REQUEST_STATUS) {
        if (stage == CONTROL_STAGE_SETUP) {
            if (!picoStatusReply(request->bmRequestType, request->bRequest, request->wValue,
                                  request->wIndex, request->wLength, &response)) {
                return false;
            }
            armControllerTouch(&arm, nowMs);
            armControllerStatus(&arm, &response);
            return tud_control_xfer(rhport, request, response.bytes, sizeof(response.bytes));
        }
        return true;
    }
    if (request->bmRequestType != TYPIST_USB_COMMAND_TYPE ||
        request->bRequest != TYPIST_USB_REQUEST_COMMAND ||
        request->wValue != TYPIST_PROTOCOL_VERSION || request->wIndex != TYPIST_USB_INTERFACE ||
        request->wLength != sizeof(command)) {
        return false;
    }
    if (stage == CONTROL_STAGE_SETUP) {
        // El terminador END2 permite rechazar también una entrega OUT corta rellena de ceros.
        memset(&command, 0, sizeof(command));
        return tud_control_xfer(rhport, request, command.bytes, sizeof(command.bytes));
    }
    if (stage == CONTROL_STAGE_DATA) {
        bool accepted;

        if (!pwmReady && command.bytes[5] != TYPIST_COMMAND_STOP) {
            return false;
        }
        accepted = armControllerCommand(&arm, &command, nowMs) != 0;
        applyServoSignals();
        return accepted;
    }
    return true;
}

/**
 * @brief Detiene las señales cuando el host retira la configuración USB.
 */
void tud_umount_cb(void) {
    armControllerStop(&arm, TYPIST_ERROR_USB_LOST);
    applyServoSignals();
}

/**
 * @brief Detiene las señales durante la suspensión USB.
 * @param remoteWakeupEnabled Capacidad indicada por TinyUSB; no se utiliza.
 */
void tud_suspend_cb(bool remoteWakeupEnabled) {
    (void)remoteWakeupEnabled;
    armControllerStop(&arm, TYPIST_ERROR_USB_LOST);
    applyServoSignals();
}

/**
 * @brief Inicializa USB y supervisa paro, reloj y movimiento cooperativamente.
 * @return Nunca retorna durante el funcionamiento normal.
 */
int main(void) {
    armControllerInit(&arm);
    pwmReady = initializeServoSignals();
    if (!pwmReady) {
        armControllerStop(&arm, TYPIST_ERROR_CONFIGURATION);
    }
    if (!tusb_init()) {
        panic("USB initialization failed");
    }
    for (;;) {
        // El control nunca duerme esperando un servo; USB conserva atención para estado y paro.
        armControllerTick(&arm, to_ms_since_boot(get_absolute_time()));
        applyServoSignals();
        tud_task();
        tight_loop_contents();
    }
}
