#include "armControl.h"
#include "typistArmCalibration.h"

#define STEP_MS 18
#define RETREAT_STEP_MS 2
#define ENABLE_SETTLE_MS 600
#define APPROACH_SETTLE_MS 200
#define KEY_TIMEOUT_MS TYPIST_ARM_CONTACT_WAIT_MS
#define RELEASE_SETTLE_MS 500
#define BASE_AXIS 0
#define SHOULDER_AXIS 1
#define ELBOW_AXIS 2

// Q aproxima con codo, espera, base y hombro al final; las demás conservan su recorrido.
enum {
    PHASE_NONE, PHASE_ELBOW_RAISE, PHASE_ELBOW_CLEARANCE,
    PHASE_SHOULDER_ENABLE, PHASE_SHOULDER_MOVE,
    PHASE_BASE_ENABLE, PHASE_BASE_MOVE, PHASE_APPROACH_ELBOW, PHASE_APPROACH_SETTLE,
    PHASE_DESCEND, PHASE_CONTACT_WAIT, PHASE_RETREAT, PHASE_RELEASE
};

/**
 * @brief Compara un plazo cercano de forma válida también al desbordar el reloj de 32 bits.
 * @param nowMs Tiempo actual.
 * @param deadlineMs Plazo a menos de 2^31 ms del tiempo actual.
 * @return 1 si el plazo se alcanzó.
 */
static int deadlineReached(uint32_t nowMs, uint32_t deadlineMs) {
    return (uint32_t)(nowMs - deadlineMs) < UINT32_C(0x80000000);
}

void armControllerInit(ArmController *arm) {
    *arm = (ArmController){.state = TYPIST_STATE_IDLE, .positions = {90, 90, 90}};
}

void armControllerTouch(ArmController *arm, uint32_t nowMs) {
    arm->lastContactMs = nowMs;
}

void armControllerStop(ArmController *arm, unsigned char error) {
    // Un paro conserva ID y observaciones para diagnóstico; no ordena movimientos de recuperación.
    arm->enabled[BASE_AXIS] = 0;
    arm->enabled[SHOULDER_AXIS] = 0;
    arm->enabled[ELBOW_AXIS] = 0;
    arm->state = TYPIST_STATE_STOPPED;
    arm->error = error;
    arm->phase = PHASE_NONE;
}

/**
 * @brief Programa la retirada después de una respuesta del teclado o del límite de búsqueda.
 * @param arm Contexto de prueba activa.
 * @param nowMs Tiempo actual.
 */
static void startRetreat(ArmController *arm, uint32_t nowMs) {
    arm->state = TYPIST_STATE_RETREATING;
    arm->phase = PHASE_RETREAT;
    arm->nextStepMs = nowMs;
}

int armControllerCommand(ArmController *arm, const TypistCommandFrame *command,
                         uint32_t nowMs) {
    unsigned int commandId;
    unsigned char operation;

    if (!typistCommandIsValid(command)) {
        return 0;
    }
    operation = command->bytes[5];
    commandId = typistFrameId(command->bytes);
    if (operation == TYPIST_COMMAND_STOP) {
        armControllerStop(arm, TYPIST_ERROR_NONE);
        return 1;
    }
    // Repetir una aproximación con el mismo ID nunca vuelve a habilitar ni a mover motores.
    if (operation == TYPIST_COMMAND_APPROACH) {
        if (commandId == arm->commandId) {
            return command->bytes[6] == arm->key;
        }
        if (arm->state >= TYPIST_STATE_APPROACHING && arm->state <= TYPIST_STATE_VERIFYING) {
            return 0;
        }
        arm->commandId = commandId;
        arm->key = command->bytes[6];
        arm->feedbackCount = 0;
        arm->unexpectedKey = 0;
        arm->pressStarted = 0;
        arm->error = TYPIST_ERROR_NONE;
        arm->state = TYPIST_STATE_APPROACHING;
        arm->phase = PHASE_ELBOW_RAISE;
        // La habilitación inicial del codo pide directamente la retirada, como el demo.
        if (!arm->enabled[ELBOW_AXIS]) {
            arm->positions[ELBOW_AXIS] = TYPIST_TRANSFER_ELBOW;
            arm->enabled[ELBOW_AXIS] = 1;
            arm->phase = PHASE_ELBOW_CLEARANCE;
            arm->nextStepMs = nowMs + ENABLE_SETTLE_MS;
        } else {
            arm->nextStepMs = nowMs;
        }
        armControllerTouch(arm, nowMs);
        return 1;
    }
    if (commandId != arm->commandId || command->bytes[6] != arm->key) {
        return 0;
    }
    if (operation == TYPIST_COMMAND_PRESS) {
        // El host puede consultar tras una respuesta perdida, pero no causa una segunda pulsación.
        if (arm->pressStarted) {
            return 1;
        }
        if (arm->state != TYPIST_STATE_READY) {
            return 0;
        }
        arm->pressStarted = 1;
        arm->state = TYPIST_STATE_PRESSING;
        arm->phase = PHASE_DESCEND;
        arm->nextStepMs = nowMs + STEP_MS;
    } else {
        unsigned char character = command->bytes[7];

        // Solo contabiliza eventos durante el descenso, retirada y ventana final de liberación.
        if (arm->state < TYPIST_STATE_PRESSING || arm->state > TYPIST_STATE_VERIFYING) {
            return 0;
        }
        if (arm->feedbackCount != 255) {
            arm->feedbackCount++;
        }
        if (character != arm->key && character != arm->key + ('a' - 'A') &&
            arm->unexpectedKey == 0) {
            arm->unexpectedKey = character;
            arm->error = TYPIST_ERROR_WRONG_KEY;
        } else if (arm->feedbackCount > 1 && arm->unexpectedKey == 0) {
            arm->error = TYPIST_ERROR_REPEATED_KEY;
        }
        if (arm->state == TYPIST_STATE_PRESSING) {
            startRetreat(arm, nowMs);
        }
    }
    armControllerTouch(arm, nowMs);
    return 1;
}

/**
 * @brief Avanza un eje hacia la consigna sin saltar pasos cuando el bucle llega tarde.
 * @param arm Contexto activo.
 * @param axis Índice de eje.
 * @param target Consigna de la calibración.
 * @param nowMs Tiempo actual.
 * @param intervalMs Tiempo mínimo entre consignas.
 * @return 1 si la consigna ya coincide con el destino.
 */
static int stepAxis(ArmController *arm, unsigned int axis, int target,
                     uint32_t nowMs, uint32_t intervalMs) {
    if (arm->positions[axis] != target) {
        arm->positions[axis] += arm->positions[axis] < target ? 1 : -1;
        arm->nextStepMs = nowMs + intervalMs;
        return 0;
    }
    return 1;
}

void armControllerTick(ArmController *arm, uint32_t nowMs) {
    const TypistKeyCalibration *calibration = typistGetCalibration(arm->key);

    // Un host muerto o desconectado deja de renovar esta supervisión; el paro queda enclavado.
    if ((arm->enabled[0] || arm->enabled[1] || arm->enabled[2]) &&
        (uint32_t)(nowMs - arm->lastContactMs) >= TYPIST_HOST_TIMEOUT_MS) {
        armControllerStop(arm, TYPIST_ERROR_HOST_TIMEOUT);
        return;
    }
    if (calibration == 0 || !deadlineReached(nowMs, arm->nextStepMs)) {
        return;
    }
    switch (arm->phase) {
        case PHASE_ELBOW_RAISE:
            // Antes de trasladarse desde E/R, eleva de 165 a 180 y espera el margen completo.
            if (stepAxis(arm, ELBOW_AXIS, TYPIST_TRANSFER_ELBOW, nowMs, STEP_MS)) {
                arm->phase = PHASE_ELBOW_CLEARANCE;
                arm->nextStepMs = nowMs + ENABLE_SETTLE_MS;
            }
            break;
        case PHASE_ELBOW_CLEARANCE:
            // En Q, orientar primero la base evita el choque informado al adelantar el hombro.
            if (arm->key == 'Q') {
                arm->enabled[BASE_AXIS] = 1;
                arm->phase = PHASE_BASE_ENABLE;
            } else {
                arm->enabled[SHOULDER_AXIS] = 1;
                arm->phase = PHASE_SHOULDER_ENABLE;
            }
            arm->nextStepMs = nowMs + ENABLE_SETTLE_MS;
            break;
        case PHASE_SHOULDER_ENABLE:
            arm->phase = PHASE_SHOULDER_MOVE;
            break;
        case PHASE_SHOULDER_MOVE:
            if (stepAxis(arm, SHOULDER_AXIS, calibration->shoulder, nowMs, STEP_MS)) {
                if (arm->key == 'Q') {
                    // El codo de aproximación de Q ya está en 180: el hombro cierra el traslado.
                    arm->phase = PHASE_APPROACH_SETTLE;
                    arm->nextStepMs = nowMs + APPROACH_SETTLE_MS;
                } else {
                    arm->enabled[BASE_AXIS] = 1;
                    arm->phase = PHASE_BASE_ENABLE;
                    arm->nextStepMs = nowMs + ENABLE_SETTLE_MS;
                }
            }
            break;
        case PHASE_BASE_ENABLE:
            arm->phase = PHASE_BASE_MOVE;
            break;
        case PHASE_BASE_MOVE:
            if (stepAxis(arm, BASE_AXIS, calibration->base, nowMs, STEP_MS)) {
                if (arm->key == 'Q') {
                    arm->enabled[SHOULDER_AXIS] = 1;
                    arm->phase = PHASE_SHOULDER_ENABLE;
                    arm->nextStepMs = nowMs + ENABLE_SETTLE_MS;
                } else {
                    arm->phase = PHASE_APPROACH_ELBOW;
                    arm->nextStepMs = nowMs;
                }
            }
            break;
        case PHASE_APPROACH_ELBOW:
            if (stepAxis(arm, ELBOW_AXIS, calibration->approachElbow, nowMs, STEP_MS)) {
                arm->phase = PHASE_APPROACH_SETTLE;
                arm->nextStepMs = nowMs + APPROACH_SETTLE_MS;
            }
            break;
        case PHASE_APPROACH_SETTLE:
            arm->state = TYPIST_STATE_READY;
            arm->phase = PHASE_NONE;
            break;
        case PHASE_DESCEND:
            if (stepAxis(arm, ELBOW_AXIS, calibration->pressElbow, nowMs, STEP_MS)) {
                // Mantiene el límite para permitir asentamiento; FEEDBACK inicia retirada inmediata.
                arm->phase = PHASE_CONTACT_WAIT;
                arm->nextStepMs = nowMs + KEY_TIMEOUT_MS;
            }
            break;
        case PHASE_CONTACT_WAIT:
            arm->error = TYPIST_ERROR_NO_KEY;
            startRetreat(arm, nowMs);
            break;
        case PHASE_RETREAT:
            if (stepAxis(arm, ELBOW_AXIS, calibration->approachElbow, nowMs, RETREAT_STEP_MS)) {
                arm->state = TYPIST_STATE_VERIFYING;
                arm->phase = PHASE_RELEASE;
                arm->nextStepMs = nowMs + RELEASE_SETTLE_MS;
            }
            break;
        case PHASE_RELEASE:
            arm->state = arm->feedbackCount == 1 && arm->error == TYPIST_ERROR_NONE ?
                TYPIST_STATE_DONE : TYPIST_STATE_ERROR;
            arm->phase = PHASE_NONE;
            break;
        default:
            break;
    }
}

void armControllerStatus(const ArmController *arm, TypistStatusFrame *response) {
    *response = (TypistStatusFrame)TYPIST_STATUS_INITIALIZER;
    response->bytes[5] = arm->state;
    response->bytes[7] = arm->error;
    typistSetFrameId(response->bytes, arm->commandId);
    response->bytes[12] = arm->key;
    response->bytes[13] = arm->feedbackCount;
    response->bytes[14] = arm->unexpectedKey;
}
