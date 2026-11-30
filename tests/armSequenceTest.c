#include "armSequence.h"
#include "armDevice.h"
#include "armControl.h"
#include "typistIoctl.h"
#include "typistArmCalibration.h"

#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum {SUCCESS, REPEAT, WRONG, CANCEL_START, CANCEL_APPROACH, LOST, UNCERTAIN, BUSY, LATE,
    CANCEL_NUMBER_MODE, REPEAT_NUMBER_MODE};
static ArmController arm;
static uint64_t nowMs;
static unsigned int observedId;
static unsigned int events;
static unsigned int approaches;
static unsigned int presses;
static unsigned int stops;
static int mode;
static char confirmed[128];
static size_t confirmedLength;
static unsigned int numberModeTransitions;

/**
 * @brief Sustituye el reloj para recorrer el controlador real sin esperas físicas.
 * @param clockId Debe ser CLOCK_MONOTONIC.
 * @param now Destino del tiempo simulado.
 * @return Cero.
 */
int __wrap_clock_gettime(clockid_t clockId, struct timespec *now) {
    assert(clockId == CLOCK_MONOTONIC);
    now->tv_sec = (time_t)(nowMs / 1000);
    now->tv_nsec = (long)(nowMs % 1000) * 1000000;
    return 0;
}

/**
 * @brief Transporta las tramas reales de la biblioteca al controlador C, sin dispositivo físico.
 * @param fd Descriptor ficticio esperado.
 * @param request Código ioctl de la biblioteca.
 * @param ... Puntero a la trama de estado u orden.
 * @return Cero al aceptar o -1 con errno al simular un fallo.
 */
int __wrap_ioctl(int fd, unsigned long request, ...) {
    va_list arguments;
    int result = 0;

    assert(fd == 17);
    armControllerTick(&arm, (uint32_t)nowMs);
    va_start(arguments, request);
    if (request == TYPIST_IOCTL_STATUS) {
        TypistStatusFrame *status = va_arg(arguments, TypistStatusFrame *);
        if (mode == LOST && presses != 0) {
            errno = ENODEV;
            result = -1;
        } else {
            armControllerTouch(&arm, (uint32_t)nowMs);
            armControllerStatus(&arm, status);
        }
    } else {
        TypistCommandFrame *command = va_arg(arguments, TypistCommandFrame *);
        assert(request == TYPIST_IOCTL_COMMAND);
        assert(typistCommandIsValid(command));
        if (command->bytes[5] == TYPIST_COMMAND_APPROACH) {
            approaches++;
        }
        if (command->bytes[5] == TYPIST_COMMAND_PRESS) {
            presses++;
        }
        if (command->bytes[5] == TYPIST_COMMAND_STOP) {
            stops++;
        }
        if (!armControllerCommand(&arm, command, (uint32_t)nowMs)) {
            errno = EPIPE;
            result = -1;
        }
        if (mode == UNCERTAIN && command->bytes[5] == TYPIST_COMMAND_APPROACH) {
            // La aceptación puede perderse: el llamador debe parar, nunca volver a aproximar.
            errno = EIO;
            result = -1;
        }
    }
    va_end(arguments);
    return result;
}

/**
 * @brief Simula Enter y eventos del teclado después de un descenso real de varias consignas.
 * @param opaque No utilizado.
 * @param timeoutMs Tiempo que avanza en el bucle cooperativo real.
 * @param character Destino del byte simulado.
 * @return 1 por evento o cero si todavía no corresponde entregar ninguno.
 */
static int readKeyboard(void *opaque, unsigned int timeoutMs, unsigned char *character) {
    (void)opaque;
    for (unsigned int step = 0; step < timeoutMs; step++) {
        armControllerTick(&arm, (uint32_t)++nowMs);
    }
    if (approaches == 0) {
        *character = mode == CANCEL_START ? 0x1b : '\r';
        return 1;
    }
    if (mode == CANCEL_APPROACH) {
        *character = ' ';
        return 1;
    }
    if (mode == LATE && confirmedLength != 0 && arm.state == TYPIST_STATE_DONE) {
        *character = arm.key;
        return 1;
    }
    if (observedId != arm.commandId) {
        observedId = arm.commandId;
        events = 0;
    }
    if ((events == 0 && arm.state == TYPIST_STATE_PRESSING &&
         arm.positions[2] < typistGetCalibration(arm.key)->approachElbow - 8) ||
        (events == 1 && arm.state == TYPIST_STATE_RETREATING &&
         (mode == REPEAT || (mode == REPEAT_NUMBER_MODE && numberModeTransitions != 0)))) {
        events++;
        *character = mode == WRONG ? (arm.key == 'Q' ? 'w' : 'q') :
            (unsigned char)(arm.key + ('a' - 'A'));
        return 1;
    }
    return 0;
}

/**
 * @brief Registra únicamente letras que la biblioteca ya confirmó mediante DONE.
 * @param opaque Resultado preparado utilizado para validar la transición de modo.
 * @param stage Etapa anunciada por la biblioteca.
 * @param completed Letras confirmadas.
 * @param total Cantidad total de letras.
 * @param key Letra anunciada o cero.
 * @return Cero, o -1 con ECANCELED al simular cancelación en la transición numérica.
 */
static int observeProgress(void *opaque, const char *stage, size_t completed,
                             size_t total, unsigned char key) {
    const ArmResult *plan = opaque;
    assert(completed <= total);
    if (strcmp(stage, "number-mode") == 0) {
        assert(completed == strlen(plan->word) && confirmedLength == completed);
        assert(approaches == completed && presses == completed);
        assert(numberModeTransitions++ == 0);
        if (mode == CANCEL_NUMBER_MODE) {
            errno = ECANCELED;
            return -1;
        }
    }
    if (strcmp(stage, "word") == 0) {
        assert(numberModeTransitions == 0);
    }
    if (strcmp(stage, "count") == 0) {
        assert(numberModeTransitions == 1);
    }
    if (strcmp(stage, "confirmed") == 0) {
        assert(arm.state == TYPIST_STATE_DONE && arm.feedbackCount == 1 && arm.error == 0);
        assert(confirmedLength + 1 < sizeof(confirmed));
        confirmed[confirmedLength++] = (char)key;
    }
    if (strcmp(stage, "done") == 0) {
        assert(stops == 1 && arm.state == TYPIST_STATE_STOPPED && completed == total);
        assert(numberModeTransitions == 1);
    }
    return 0;
}

/**
 * @brief Restablece el controlador y los observadores entre casos independientes.
 * @param nextMode Caso que se ejecutará.
 */
static void resetTrial(int nextMode) {
    armControllerInit(&arm);
    nowMs = 0;
    mode = nextMode;
    approaches = presses = stops = observedId = events = 0;
    confirmedLength = 0;
    numberModeTransitions = 0;
    memset(confirmed, 0, sizeof(confirmed));
    if (mode == BUSY) {
        arm.commandId = 77;
        arm.key = 'H';
        arm.state = TYPIST_STATE_READY;
    }
}

/** @brief Comprueba normalización, UTF-8 inválido, conteos completos y salidas sin truncamiento. */
static void verifyPreparation(void) {
    ArmResult plan;
    char oversized[ARM_WORD_BYTES + 2];

    assert(armPrepareResult("común123", 6, &plan) == 0);
    assert(strcmp(plan.word, "COMUN") == 0 && strcmp(plan.countKeys, "U") == 0);
    assert(armPrepareResult("ÁÉÍÓÚüñç", UINT64_C(1234567890), &plan) == 0);
    assert(strcmp(plan.word, "AEIOUUNC") == 0);
    assert(strcmp(plan.countKeys, "WERTYUIOPQ") == 0);
    assert(armPrepareResult("a\xcc\x81rbol", UINT64_MAX, &plan) == 0);
    assert(strcmp(plan.word, "ARBOL") == 0 && strlen(plan.countKeys) == 20);
    assert(armPrepareResult("123", 1, &plan) == -1 && errno == ENODATA);
    assert(armPrepareResult("a b", 1, &plan) == -1 && errno == EILSEQ);
    assert(armPrepareResult("\xc0\xaf", 1, &plan) == -1 && errno == EILSEQ);
    assert(armPrepareResult("\xf0\x9f", 1, &plan) == -1 && errno == EILSEQ);
    assert(armPrepareResult("\xed\xa0\x80", 1, &plan) == -1 && errno == EILSEQ);
    assert(armPrepareResult("hola", 0, &plan) == -1 && errno == EINVAL);
    memset(oversized, 'a', sizeof(oversized));
    oversized[sizeof(oversized) - 1] = 0;
    assert(armPrepareResult(oversized, 1, &plan) == -1 && errno == E2BIG);
}

/** @brief Ejecuta secuencias completas y fallos sin enviar PWM ni abrir USB. @return Cero al pasar. */
int main(void) {
    ArmResult plan;
    ArmSequenceIo io = {readKeyboard, NULL, observeProgress, &plan};
    const int failures[] = {REPEAT, WRONG, CANCEL_START, CANCEL_APPROACH, LOST,
        UNCERTAIN, BUSY, LATE};

    verifyPreparation();
    resetTrial(SUCCESS);
    assert(armPrepareResult("común", 6, &plan) == 0);
    assert(armWriteResult(17, &plan, &io) == 0);
    assert(strcmp(confirmed, "COMUNU") == 0 && approaches == 6 && presses == 6 && stops == 1);
    resetTrial(SUCCESS);
    assert(armPrepareResult("HH", 10, &plan) == 0);
    assert(armWriteResult(17, &plan, &io) == 0);
    assert(strcmp(confirmed, "HHWQ") == 0 && approaches == 4 && stops == 1);
    resetTrial(SUCCESS);
    assert(armPrepareResult("qwerty", UINT64_C(1234567890), &plan) == 0);
    assert(armWriteResult(17, &plan, &io) == 0);
    assert(strcmp(confirmed, "QWERTYWERTYUIOPQ") == 0 && numberModeTransitions == 1);
    resetTrial(CANCEL_NUMBER_MODE);
    assert(armPrepareResult("HOLA", 6, &plan) == 0);
    assert(armWriteResult(17, &plan, &io) == -1 && errno == ECANCELED);
    assert(strcmp(confirmed, "HOLA") == 0 && approaches == 4 && presses == 4 && stops == 1);
    resetTrial(REPEAT_NUMBER_MODE);
    assert(armPrepareResult("HOLA", 10, &plan) == 0);
    assert(armWriteResult(17, &plan, &io) == -1);
    assert(strcmp(confirmed, "HOLA") == 0 && numberModeTransitions == 1);
    assert(approaches == 5 && presses == 5 && stops == 1);
    for (size_t index = 0; index < sizeof(failures) / sizeof(failures[0]); index++) {
        resetTrial(failures[index]);
        assert(armPrepareResult("HOLA", 6, &plan) == 0);
        assert(armWriteResult(17, &plan, &io) == -1);
        assert(approaches <= 1 && presses <= 1);
        assert(stops == (mode != CANCEL_START && mode != BUSY));
        assert(confirmedLength <= (mode == LATE ? 1U : 0U));
    }
    puts("PASS: normalization, digit mapping, complete sequences, feedback failures, cancel and no replay");
    return 0;
}
