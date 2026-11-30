#include "armControl.h"
#include "typistArmCalibration.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/**
 * @brief Construye una orden de prueba con la misma representación que utiliza Linux.
 * @param operation Operación.
 * @param commandId ID de prueba, o cero para paro.
 * @param character Carácter observado.
 * @return Trama completa.
 */
static TypistCommandFrame commandFrame(unsigned char operation, unsigned int commandId,
                                       unsigned char character) {
    TypistCommandFrame frame = {{'T', 'P', 'C', '2', TYPIST_PROTOCOL_VERSION,
        operation, operation == TYPIST_COMMAND_STOP ? 0 : 'Q', character,
        0, 0, 0, 0, 'E', 'N', 'D', '2'}};

    typistSetFrameId(frame.bytes, commandId);
    return frame;
}

/**
 * @brief Comprueba señales deshabilitadas después de cualquier tipo de paro.
 * @param arm Contexto detenido.
 */
static void assertStopped(const ArmController *arm) {
    assert(arm->state == TYPIST_STATE_STOPPED);
    assert(!arm->enabled[0] && !arm->enabled[1] && !arm->enabled[2]);
}

/**
 * @brief Simula el host y el reloj hasta un estado esperado, revisando límites de consignas.
 * @param arm Contexto.
 * @param nowMs Reloj simulado que se incrementa incluso al desbordar.
 * @param expected Estado esperado.
 */
static void advanceUntil(ArmController *arm, uint32_t *nowMs, unsigned char expected) {
    for (unsigned int elapsed = 0; elapsed < 15000; elapsed++) {
        TypistStatusFrame status;
        const TypistKeyCalibration *calibration = typistGetCalibration(arm->key);
        int previousBase = arm->positions[0];
        int previousShoulder = arm->positions[1];

        armControllerTouch(arm, *nowMs);
        armControllerTick(arm, *nowMs);
        armControllerStatus(arm, &status);
        assert(typistStatusIsValid(&status));
        for (unsigned int axis = 0; axis < 3; axis++) {
            assert(arm->positions[axis] >= 0 && arm->positions[axis] <= 180);
        }
        if (arm->positions[0] != previousBase || arm->positions[1] != previousShoulder) {
            // Cualquier traslado horizontal debe conservar el codo elevado, incluida E→R.
            assert(arm->positions[2] == TYPIST_TRANSFER_ELBOW);
        }
        if (arm->pressStarted && arm->state != TYPIST_STATE_STOPPED) {
            assert(calibration != NULL);
            assert(arm->positions[2] >= calibration->pressElbow);
            assert(arm->positions[0] == calibration->base);
            assert(arm->positions[1] == calibration->shoulder);
        }
        (*nowMs)++;
        if (arm->state == expected) {
            return;
        }
    }
    assert(!"state transition timed out");
}

/**
 * @brief Inicia una prueba y alcanza READY sin emitir una orden de descenso implícita.
 * @param arm Contexto que se inicializa.
 * @param nowMs Reloj inicial y final.
 */
static void prepareReady(ArmController *arm, uint32_t *nowMs) {
    TypistCommandFrame approach = commandFrame(TYPIST_COMMAND_APPROACH, 42, 0);

    armControllerInit(arm);
    assert(armControllerCommand(arm, &approach, *nowMs));
    assert(!arm->enabled[0] && !arm->enabled[1] && arm->enabled[2]);
    assert(arm->positions[2] == TYPIST_Q_APPROACH_ELBOW);
    advanceUntil(arm, nowMs, TYPIST_STATE_READY);
    assert(arm->positions[0] == TYPIST_Q_BASE && arm->positions[1] == TYPIST_Q_SHOULDER);
    assert(arm->positions[2] == TYPIST_Q_APPROACH_ELBOW && !arm->pressStarted);
}

/**
 * @brief Rechaza tramas truncadas y órdenes incompatibles sin activar el brazo.
 */
static void verifyProtocolAndIdle(void) {
    ArmController arm;
    TypistStatusFrame status;
    TypistCommandFrame valid = commandFrame(TYPIST_COMMAND_APPROACH, 42, 0);

    armControllerInit(&arm);
    armControllerTick(&arm, 50000);
    assert(arm.state == TYPIST_STATE_IDLE && !arm.enabled[2]);
    for (size_t length = 0; length < sizeof(valid); length++) {
        TypistCommandFrame truncated = {{0}};

        memcpy(truncated.bytes, valid.bytes, length);
        assert(!armControllerCommand(&arm, &truncated, 50000));
        assert(arm.state == TYPIST_STATE_IDLE && !arm.enabled[2]);
    }
    valid.bytes[6] = '1';
    assert(!armControllerCommand(&arm, &valid, 50000));
    valid = commandFrame(TYPIST_COMMAND_PRESS, 42, 0);
    assert(!armControllerCommand(&arm, &valid, 50000));
    armControllerStatus(&arm, &status);
    assert(typistStatusIsValid(&status) && typistFrameId(status.bytes) == 0);
}

/**
 * @brief Comprueba la espera de codo antes de habilitar hombro y base.
 */
static void verifyEnableOrder(void) {
    const unsigned char keys[] = {'Q', 'W'};

    for (unsigned int index = 0; index < sizeof(keys); index++) {
        ArmController arm;
        TypistCommandFrame approach = commandFrame(TYPIST_COMMAND_APPROACH, 42, 0);

        approach.bytes[6] = keys[index];
        armControllerInit(&arm);
        assert(armControllerCommand(&arm, &approach, 100));
        armControllerTouch(&arm, 699);
        armControllerTick(&arm, 699);
        assert(!arm.enabled[0] && !arm.enabled[1]);
        armControllerTick(&arm, 700);
        assert(arm.enabled[0] == (keys[index] == 'Q'));
        assert(arm.enabled[1] == (keys[index] != 'Q'));
        assert(arm.positions[0] == 90 && arm.positions[1] == 90);
    }
}

/**
 * @brief Exige base antes de hombro para Q, desde el arranque y tras cada letra del mapa.
 */
static void verifyQShoulderLast(void) {
    const unsigned char sources[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";

    for (unsigned int source = 0; source < sizeof(sources); source++) {
        ArmController arm;
        uint32_t nowMs = 0;
        unsigned int elapsed = 0;
        int shoulderMoved = 0;
        TypistCommandFrame approach = commandFrame(TYPIST_COMMAND_APPROACH, 42, 0);

        armControllerInit(&arm);
        if (source != 0) {
            TypistCommandFrame previous = commandFrame(TYPIST_COMMAND_APPROACH, 41, 0);
            TypistCommandFrame press = commandFrame(TYPIST_COMMAND_PRESS, 41, 0);
            TypistCommandFrame feedback = commandFrame(TYPIST_COMMAND_FEEDBACK, 41,
                                                       sources[source - 1]);

            // Completa la prueba anterior sin apagar ejes para cubrir el traslado entre teclas.
            previous.bytes[6] = sources[source - 1];
            press.bytes[6] = sources[source - 1];
            feedback.bytes[6] = sources[source - 1];
            assert(armControllerCommand(&arm, &previous, nowMs));
            advanceUntil(&arm, &nowMs, TYPIST_STATE_READY);
            assert(armControllerCommand(&arm, &press, nowMs));
            assert(armControllerCommand(&arm, &feedback, nowMs));
            advanceUntil(&arm, &nowMs, TYPIST_STATE_DONE);
        }
        assert(armControllerCommand(&arm, &approach, nowMs));
        for (; elapsed < 15000 && arm.state != TYPIST_STATE_READY; elapsed++) {
            int previous[3];
            unsigned char shoulderEnabled = arm.enabled[1];

            memcpy(previous, arm.positions, sizeof(previous));
            armControllerTouch(&arm, nowMs);
            armControllerTick(&arm, nowMs++);
            if (arm.positions[0] != previous[0] || arm.positions[2] != previous[2]) {
                assert(!shoulderMoved);
            }
            if (arm.positions[0] != previous[0]) {
                assert(arm.positions[2] == TYPIST_TRANSFER_ELBOW);
            }
            if ((!shoulderEnabled && arm.enabled[1]) || arm.positions[1] != previous[1]) {
                // Incluso la primera habilitación del hombro espera a que la base llegue a Q.
                assert(arm.positions[0] == TYPIST_Q_BASE);
                assert(arm.positions[2] == TYPIST_Q_APPROACH_ELBOW);
            }
            if (arm.positions[1] != previous[1]) {
                shoulderMoved = 1;
            }
        }
        assert(arm.state == TYPIST_STATE_READY);
        assert(arm.positions[0] == TYPIST_Q_BASE);
        assert(arm.positions[1] == TYPIST_Q_SHOULDER);
        assert(arm.positions[2] == TYPIST_Q_APPROACH_ELBOW);
        assert(shoulderMoved || (source != 0 && sources[source - 1] == 'Q'));
    }
}

/**
 * @brief Verifica una tecla confirmada, ID LE32 y ausencia de repetición por órdenes duplicadas.
 */
static void verifyConfirmedPress(void) {
    ArmController arm;
    uint32_t nowMs = 0;
    TypistStatusFrame status;
    TypistCommandFrame press = commandFrame(TYPIST_COMMAND_PRESS, 42, 0);
    TypistCommandFrame feedback = commandFrame(TYPIST_COMMAND_FEEDBACK, 42, 'q');
    TypistCommandFrame approach = commandFrame(TYPIST_COMMAND_APPROACH, 43, 0);

    prepareReady(&arm, &nowMs);
    assert(!armControllerCommand(&arm, &approach, nowMs));
    assert(armControllerCommand(&arm, &press, nowMs));
    assert(armControllerCommand(&arm, &press, nowMs));
    nowMs += 18;
    armControllerTouch(&arm, nowMs);
    armControllerTick(&arm, nowMs);
    assert(arm.positions[2] == 179);
    feedback.bytes[8] = 43;
    assert(!armControllerCommand(&arm, &feedback, nowMs));
    feedback.bytes[8] = 42;
    assert(armControllerCommand(&arm, &feedback, nowMs));
    advanceUntil(&arm, &nowMs, TYPIST_STATE_DONE);
    assert(arm.feedbackCount == 1 && arm.error == 0 && arm.positions[2] == 180);
    armControllerStatus(&arm, &status);
    assert(typistFrameId(status.bytes) == 42 && status.bytes[13] == 1);
    assert(armControllerCommand(&arm, &press, nowMs));
    typistSetFrameId(approach.bytes, 42);
    assert(armControllerCommand(&arm, &approach, nowMs));
    armControllerTick(&arm, nowMs);
    assert(arm.state == TYPIST_STATE_DONE && arm.positions[2] == 180);
}

/**
 * @brief Distingue falta de tecla, letra incorrecta y repetición; siempre exige retirada.
 */
static void verifyFeedbackErrors(void) {
    const unsigned char errors[] = {
        TYPIST_ERROR_NO_KEY, TYPIST_ERROR_WRONG_KEY, TYPIST_ERROR_REPEATED_KEY
    };

    for (size_t trial = 0; trial < sizeof(errors); trial++) {
        ArmController arm;
        uint32_t nowMs = 0;
        TypistCommandFrame press = commandFrame(TYPIST_COMMAND_PRESS, 42, 0);
        TypistCommandFrame feedback = commandFrame(TYPIST_COMMAND_FEEDBACK, 42,
                                                   trial == 1 ? 'w' : 'q');

        prepareReady(&arm, &nowMs);
        assert(armControllerCommand(&arm, &press, nowMs));
        if (trial != 0) {
            assert(armControllerCommand(&arm, &feedback, nowMs));
            if (trial == 2) {
                // La segunda letra durante la retirada tampoco puede producir éxito.
                assert(armControllerCommand(&arm, &feedback, nowMs));
            }
        }
        advanceUntil(&arm, &nowMs, TYPIST_STATE_ERROR);
        assert(arm.error == errors[trial] && arm.positions[2] == TYPIST_Q_APPROACH_ELBOW);
    }
}

/**
 * @brief Comprueba contacto demorado, retirada por ausencia y paro durante la espera inferior.
 */
static void verifyContactWait(void) {
    // Los 200 ms reproducen una respuesta que llegaría después del antiguo margen de 80 ms.
    const unsigned int delayedFeedbackMs = 200;

    for (unsigned int scenario = 0; scenario < 3; scenario++) {
        ArmController arm;
        uint32_t nowMs = 0;
        uint32_t contactStartedAt;
        TypistCommandFrame press = commandFrame(TYPIST_COMMAND_PRESS, 42, 0);
        TypistCommandFrame feedback = commandFrame(TYPIST_COMMAND_FEEDBACK, 42, 'q');
        TypistCommandFrame stop = commandFrame(TYPIST_COMMAND_STOP, 0, 0);

        prepareReady(&arm, &nowMs);
        assert(armControllerCommand(&arm, &press, nowMs));
        // Alcanza el límite sin inventar un contacto ni superar la referencia de la tecla.
        for (unsigned int elapsed = 0; elapsed < 5000 &&
             arm.positions[2] > TYPIST_Q_PRESS_ELBOW; elapsed++) {
            armControllerTouch(&arm, nowMs);
            armControllerTick(&arm, nowMs++);
            assert(arm.state == TYPIST_STATE_PRESSING);
            assert(arm.positions[2] >= TYPIST_Q_PRESS_ELBOW);
        }
        assert(arm.positions[2] == TYPIST_Q_PRESS_ELBOW);
        // Completa el intervalo del último grado antes de comenzar la espera de contacto.
        for (unsigned int elapsed = 0; elapsed < 18; elapsed++) {
            armControllerTouch(&arm, nowMs);
            armControllerTick(&arm, nowMs++);
        }
        contactStartedAt = nowMs - 1;
        assert(arm.nextStepMs - contactStartedAt == TYPIST_ARM_CONTACT_WAIT_MS);
        for (unsigned int elapsed = 1; elapsed < delayedFeedbackMs; elapsed++) {
            armControllerTouch(&arm, nowMs);
            armControllerTick(&arm, nowMs++);
            assert(arm.state == TYPIST_STATE_PRESSING && arm.error == TYPIST_ERROR_NONE);
            assert(arm.positions[0] == TYPIST_Q_BASE);
            assert(arm.positions[1] == TYPIST_Q_SHOULDER);
            assert(arm.positions[2] == TYPIST_Q_PRESS_ELBOW);
        }
        if (scenario == 0) {
            // Una letra demorada interrumpe la espera; no aguarda hasta el plazo completo.
            assert(armControllerCommand(&arm, &feedback, nowMs));
            assert(arm.state == TYPIST_STATE_RETREATING && arm.error == TYPIST_ERROR_NONE);
            advanceUntil(&arm, &nowMs, TYPIST_STATE_DONE);
            assert(arm.feedbackCount == 1);
        } else if (scenario == 1) {
            // La ausencia de letra conserva el margen completo y después produce retirada y error.
            for (unsigned int elapsed = delayedFeedbackMs;
                 elapsed < TYPIST_ARM_CONTACT_WAIT_MS; elapsed++) {
                armControllerTouch(&arm, nowMs);
                armControllerTick(&arm, nowMs++);
                assert(arm.state == TYPIST_STATE_PRESSING);
                assert(arm.positions[2] == TYPIST_Q_PRESS_ELBOW);
            }
            armControllerTouch(&arm, nowMs);
            armControllerTick(&arm, nowMs++);
            assert(arm.state == TYPIST_STATE_RETREATING && arm.error == TYPIST_ERROR_NO_KEY);
            advanceUntil(&arm, &nowMs, TYPIST_STATE_ERROR);
        } else {
            // STOP conserva prioridad y no reactiva señales cuando vence la espera cancelada.
            assert(armControllerCommand(&arm, &stop, nowMs));
            assertStopped(&arm);
            armControllerTick(&arm, contactStartedAt + TYPIST_ARM_CONTACT_WAIT_MS + 100);
            assertStopped(&arm);
        }
    }
}

/**
 * @brief Reproduce H repetida tras una retirada completa sin ordenar un segundo descenso.
 */
static void verifyHSingleRetreat(void) {
    ArmController arm;
    uint32_t nowMs = 0;
    unsigned int elapsed = 0;
    TypistCommandFrame approach = commandFrame(TYPIST_COMMAND_APPROACH, 42, 0);
    TypistCommandFrame press = commandFrame(TYPIST_COMMAND_PRESS, 42, 0);
    TypistCommandFrame feedback = commandFrame(TYPIST_COMMAND_FEEDBACK, 42, 'h');

    approach.bytes[6] = 'H';
    press.bytes[6] = 'H';
    feedback.bytes[6] = 'H';
    armControllerInit(&arm);
    assert(armControllerCommand(&arm, &approach, nowMs));
    advanceUntil(&arm, &nowMs, TYPIST_STATE_READY);
    assert(armControllerCommand(&arm, &press, nowMs));
    // Simula el contacto a 50, dentro del tramo experimental de H, sin mover otros ejes.
    while (arm.positions[2] > 50 && elapsed++ < 15000) {
        int previousElbow = arm.positions[2];

        armControllerTouch(&arm, nowMs);
        armControllerTick(&arm, nowMs++);
        assert(arm.state == TYPIST_STATE_PRESSING);
        assert(arm.positions[2] == previousElbow || arm.positions[2] == previousElbow - 1);
        assert(arm.positions[0] == 90 && arm.positions[1] == 50);
    }
    assert(arm.positions[2] == 50);
    assert(armControllerCommand(&arm, &feedback, nowMs));
    elapsed = 0;
    // Desde la primera H, el codo solo puede subir hasta 180: nunca oscilar.
    while (arm.state != TYPIST_STATE_VERIFYING && elapsed++ < 15000) {
        int previousElbow = arm.positions[2];

        armControllerTouch(&arm, nowMs);
        armControllerTick(&arm, nowMs++);
        assert(arm.positions[2] == previousElbow || arm.positions[2] == previousElbow + 1);
        assert(arm.positions[0] == 90 && arm.positions[1] == 50);
    }
    assert(arm.state == TYPIST_STATE_VERIFYING && arm.positions[2] == 180);
    assert(arm.feedbackCount == 1 && arm.error == TYPIST_ERROR_NONE);
    assert(armControllerCommand(&arm, &feedback, nowMs));
    advanceUntil(&arm, &nowMs, TYPIST_STATE_ERROR);
    assert(arm.feedbackCount == 2 && arm.error == TYPIST_ERROR_REPEATED_KEY);
    assert(arm.positions[2] == 180);
}

/**
 * @brief Verifica cancelación, host ausente, desconexión y recuperación explícita.
 */
static void verifyStopsAndRecovery(void) {
    ArmController arm;
    uint32_t nowMs = 0;
    TypistCommandFrame press = commandFrame(TYPIST_COMMAND_PRESS, 42, 0);
    TypistCommandFrame approach = commandFrame(TYPIST_COMMAND_APPROACH, 42, 0);
    TypistCommandFrame stop = commandFrame(TYPIST_COMMAND_STOP, 0, 0);

    prepareReady(&arm, &nowMs);
    assert(armControllerCommand(&arm, &press, nowMs));
    assert(armControllerCommand(&arm, &stop, nowMs));
    assertStopped(&arm);
    assert(arm.error == TYPIST_ERROR_NONE);
    assert(armControllerCommand(&arm, &press, nowMs));
    assertStopped(&arm);
    assert(armControllerCommand(&arm, &approach, nowMs));
    assertStopped(&arm);
    typistSetFrameId(approach.bytes, 43);
    assert(armControllerCommand(&arm, &approach, nowMs));
    assert(arm.state == TYPIST_STATE_APPROACHING);
    armControllerTick(&arm, nowMs + TYPIST_HOST_TIMEOUT_MS);
    assertStopped(&arm);
    assert(arm.error == TYPIST_ERROR_HOST_TIMEOUT);
    assert(armControllerCommand(&arm, &stop, nowMs));
    assertStopped(&arm);
    armControllerStop(&arm, TYPIST_ERROR_USB_LOST);
    assertStopped(&arm);
    assert(arm.error == TYPIST_ERROR_USB_LOST);
}

/**
 * @brief Ejecuta las transiciones con desbordamiento del reloj de 32 bits.
 */
static void verifyClockWrap(void) {
    ArmController arm;
    uint32_t nowMs = UINT32_MAX - 300;

    prepareReady(&arm, &nowMs);
    assert(nowMs < 10000 && arm.state == TYPIST_STATE_READY);
}

/**
 * @brief Comprueba las 26 referencias y traslados consecutivos sin apagar los ejes.
 */
static void verifyAllKeys(void) {
    const unsigned char keys[] = "QWERTYUIOPASDFGHJKLZXCVBNM";
    ArmController arm;
    uint32_t nowMs = 0;

    armControllerInit(&arm);
    assert(typistGetCalibration('1') == NULL);
    assert(typistGetCalibration(0) == NULL);
    assert(typistGetCalibration(255) == NULL);
    assert(sizeof(TYPIST_KEY_CALIBRATIONS) / sizeof(TYPIST_KEY_CALIBRATIONS[0]) == 26);
    for (unsigned int index = 0; index < sizeof(keys) - 1; index++) {
        const TypistKeyCalibration *calibration = typistGetCalibration(keys[index]);
        TypistCommandFrame approach = commandFrame(TYPIST_COMMAND_APPROACH, 100 + index, 0);
        TypistCommandFrame press = commandFrame(TYPIST_COMMAND_PRESS, 100 + index, 0);
        TypistCommandFrame feedback = commandFrame(TYPIST_COMMAND_FEEDBACK, 100 + index,
                                                   keys[index] + ('a' - 'A'));
        TypistStatusFrame status;

        assert(calibration != NULL && typistKeyIsSupported(keys[index]));
        assert(calibration->key == keys[index]);
        assert(calibration->pressElbow < calibration->approachElbow);
        assert(calibration->estimated ==
               (keys[index] == 'Q' || keys[index] == 'W' || keys[index] == 'E' ||
                keys[index] == 'R' ? 0 : 1));
        approach.bytes[6] = keys[index];
        press.bytes[6] = keys[index];
        feedback.bytes[6] = keys[index];
        assert(armControllerCommand(&arm, &approach, nowMs));
        // Una repetición con el mismo ID pero otra letra nunca cambia el objetivo.
        approach.bytes[6] = keys[index] == 'Q' ? 'W' : 'Q';
        assert(!armControllerCommand(&arm, &approach, nowMs));
        approach.bytes[6] = keys[index];
        assert(arm.key == keys[index]);
        if (index == 3) {
            int previousBase = arm.positions[0];
            int previousShoulder = arm.positions[1];

            // Sale de E con codo a 165: debe elevarlo y completar la espera antes del traslado.
            for (unsigned int elapsed = 0; elapsed < 15 * 18 + 600; elapsed++) {
                armControllerTouch(&arm, nowMs);
                armControllerTick(&arm, nowMs++);
                assert(arm.positions[0] == previousBase);
                assert(arm.positions[1] == previousShoulder);
            }
        }
        advanceUntil(&arm, &nowMs, TYPIST_STATE_READY);
        assert(arm.positions[0] == calibration->base);
        assert(arm.positions[1] == calibration->shoulder);
        assert(arm.positions[2] == calibration->approachElbow);
        press.bytes[6] = keys[index] == 'Q' ? 'W' : 'Q';
        assert(!armControllerCommand(&arm, &press, nowMs));
        press.bytes[6] = keys[index];
        assert(armControllerCommand(&arm, &press, nowMs));
        nowMs += 18;
        armControllerTouch(&arm, nowMs);
        armControllerTick(&arm, nowMs);
        assert(arm.positions[2] == calibration->approachElbow - 1);
        feedback.bytes[6] = keys[index] == 'Q' ? 'W' : 'Q';
        assert(!armControllerCommand(&arm, &feedback, nowMs));
        feedback.bytes[6] = keys[index];
        assert(armControllerCommand(&arm, &feedback, nowMs));
        advanceUntil(&arm, &nowMs, TYPIST_STATE_DONE);
        assert(arm.positions[2] == calibration->approachElbow);
        assert(arm.feedbackCount == 1 && arm.error == 0);
        armControllerStatus(&arm, &status);
        assert(status.bytes[12] == keys[index] && typistStatusIsValid(&status));
    }
}

/**
 * @brief Exige la letra correcta y los límites propios de A..Z, también si falta respuesta.
 */
static void verifyOtherKeyErrors(void) {
    const unsigned char keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";

    for (unsigned int index = 0; index < sizeof(keys) - 1; index++) {
        for (unsigned int withWrongKey = 0; withWrongKey < 2; withWrongKey++) {
            ArmController arm;
            uint32_t nowMs = 0;
            const TypistKeyCalibration *calibration = typistGetCalibration(keys[index]);
            TypistCommandFrame approach = commandFrame(TYPIST_COMMAND_APPROACH, 42, 0);
            TypistCommandFrame press = commandFrame(TYPIST_COMMAND_PRESS, 42, 0);
            TypistCommandFrame feedback = commandFrame(TYPIST_COMMAND_FEEDBACK, 42,
                                                       keys[index] == 'Q' ? 'w' : 'q');

            armControllerInit(&arm);
            approach.bytes[6] = keys[index];
            press.bytes[6] = keys[index];
            feedback.bytes[6] = keys[index];
            assert(armControllerCommand(&arm, &approach, nowMs));
            advanceUntil(&arm, &nowMs, TYPIST_STATE_READY);
            assert(armControllerCommand(&arm, &press, nowMs));
            if (withWrongKey) {
                assert(armControllerCommand(&arm, &feedback, nowMs));
            }
            advanceUntil(&arm, &nowMs, TYPIST_STATE_ERROR);
            assert(arm.error == (withWrongKey ? TYPIST_ERROR_WRONG_KEY : TYPIST_ERROR_NO_KEY));
            assert(arm.positions[2] == calibration->approachElbow);
        }
    }
}

/** @brief Ejecuta pruebas reales de la lógica cooperativa sin generar PWM. @return Cero al pasar. */
int main(void) {
    verifyProtocolAndIdle();
    verifyEnableOrder();
    verifyQShoulderLast();
    verifyConfirmedPress();
    verifyFeedbackErrors();
    verifyContactWait();
    verifyHSingleRetreat();
    verifyStopsAndRecovery();
    verifyClockWrap();
    verifyAllKeys();
    verifyOtherKeyErrors();
    puts("PASS: A-Z map, motion limits, contact wait, immediate retreat, stop and watchdog");
    return 0;
}
