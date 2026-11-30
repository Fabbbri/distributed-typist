#include "armSequence.h"
#include "armDevice.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SEQUENCE_POLL_MS 10
#define SEQUENCE_TIMEOUT_MS 60000
#define SEQUENCE_RELEASE_MS 500

/**
 * @brief Decodifica un punto UTF-8 validando longitud, sobrelongitud y rango Unicode.
 * @param cursor Byte actual; avanza solo al completar una secuencia válida.
 * @param codepoint Destino del punto Unicode.
 * @return 0 al decodificar; -1 con EILSEQ.
 */
static int decodeUtf8(const unsigned char **cursor, unsigned int *codepoint) {
    const unsigned char *bytes = *cursor;
    unsigned int value = bytes[0];
    unsigned int length = 1;
    unsigned int minimum = 0;

    if (value >= 0xc2 && value <= 0xdf) {
        length = 2; minimum = 0x80; value &= 0x1f;
    } else if (value >= 0xe0 && value <= 0xef) {
        length = 3; minimum = 0x800; value &= 0x0f;
    } else if (value >= 0xf0 && value <= 0xf4) {
        length = 4; minimum = 0x10000; value &= 7;
    } else if (value >= 0x80) {
        errno = EILSEQ;
        return -1;
    }
    // El terminador también corta una secuencia incompleta, sin leer más allá de él.
    for (unsigned int index = 1; index < length; index++) {
        if ((bytes[index] & 0xc0) != 0x80) {
            errno = EILSEQ;
            return -1;
        }
        value = (value << 6) | (bytes[index] & 0x3f);
    }
    if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)) {
        errno = EILSEQ;
        return -1;
    }
    *cursor += length;
    *codepoint = value;
    return 0;
}

/**
 * @brief Convierte una letra latina común al repertorio físico disponible.
 * @param value Punto Unicode válido.
 * @return Letra A–Z, cero para dígito/marca ignorada o -1 si no se representa.
 */
static int foldLetter(unsigned int value) {
    if (value >= 'a' && value <= 'z') {
        return (int)value - ('a' - 'A');
    }
    if (value >= 'A' && value <= 'Z') {
        return (int)value;
    }
    if ((value >= '0' && value <= '9') || (value >= 0x300 && value <= 0x36f)) {
        return 0;
    }
    // Latin-1 permite conservar la letra base de las palabras españolas habituales.
    if (value >= 0xe0 && value <= 0xfe && value != 0xf7) {
        value -= 0x20;
    }
    if (value >= 0xc0 && value <= 0xc5) {
        return 'A';
    }
    if (value == 0xc7) {
        return 'C';
    }
    if (value >= 0xc8 && value <= 0xcb) {
        return 'E';
    }
    if (value >= 0xcc && value <= 0xcf) {
        return 'I';
    }
    if (value == 0xd1) {
        return 'N';
    }
    if ((value >= 0xd2 && value <= 0xd6) || value == 0xd8) {
        return 'O';
    }
    if (value >= 0xd9 && value <= 0xdc) {
        return 'U';
    }
    if (value == 0xdd || value == 0xff || value == 0x178) {
        return 'Y';
    }
    return -1;
}

int armPrepareResult(const char *word, uint64_t count, ArmResult *result) {
    ArmResult prepared = {.count = count};
    const unsigned char *cursor = (const unsigned char *)word;
    char digits[ARM_COUNT_BYTES];
    const char mapping[] = ARM_COUNT_KEY_MAP;
    size_t length = 0;

    if (word == NULL || result == NULL || count == 0) {
        errno = EINVAL;
        return -1;
    }
    if (strnlen(word, ARM_WORD_BYTES + 1) > ARM_WORD_BYTES) {
        errno = E2BIG;
        return -1;
    }
    // Valida la palabra completa antes de publicar el plan o habilitar cualquier eje.
    while (*cursor != 0) {
        unsigned int value;
        int letter;

        if (decodeUtf8(&cursor, &value) == -1) {
            return -1;
        }
        letter = foldLetter(value);
        if (letter < 0) {
            errno = EILSEQ;
            return -1;
        }
        if (letter != 0) {
            prepared.word[length++] = (char)letter;
        }
    }
    if (length == 0) {
        errno = ENODATA;
        return -1;
    }
    (void)snprintf(digits, sizeof(digits), "%" PRIu64, count);
    for (size_t index = 0; digits[index] != 0; index++) {
        prepared.countKeys[index] = mapping[digits[index] - '0'];
    }
    *result = prepared;
    return 0;
}

/** @brief Lee el reloj monotónico. @return Milisegundos o -1 con errno. */
static long long sequenceTime(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        return -1;
    }
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/**
 * @brief Lee un byte o una espera y aplica el paro antes de interpretar realimentación.
 * @param io E/S válida.
 * @param timeoutMs Espera máxima del lector.
 * @param character Destino del byte.
 * @return 1 por byte, 0 por espera, -1 con errno ante fallo o cancelación.
 */
static int sequenceInput(const ArmSequenceIo *io, unsigned int timeoutMs,
                         unsigned char *character) {
    int result;
    if (io->cancelled != NULL && io->cancelled(io->context)) {
        errno = ECANCELED;
        return -1;
    }
    result = io->read(io->context, timeoutMs, character);
    if (result < -1 || result > 1) {
        errno = EPROTO;
        return -1;
    }
    if (result == 1 && (*character == ' ' || *character == '!' ||
                        *character == 0x1b || *character == 3)) {
        errno = ECANCELED;
        return -1;
    }
    return result;
}

/**
 * @brief Publica una etapa si el llamador dispone de una salida de progreso.
 * @param io E/S válida.
 * @param stage Nombre de la etapa.
 * @param completed Letras confirmadas.
 * @param total Letras previstas.
 * @param key Letra actual o cero.
 * @return 0 al notificar o -1 con errno.
 */
static int sequenceProgress(const ArmSequenceIo *io, const char *stage, size_t completed,
                            size_t total, unsigned char key) {
    return io->progress == NULL ? 0 : io->progress(io->context, stage, completed, total, key);
}

/**
 * @brief Confirma una letra sin repetir órdenes y con base/hombro mantenidos por el firmware.
 * @param fd Descriptor del driver.
 * @param key Tecla A–Z.
 * @param id ID nuevo.
 * @param io E/S del operador.
 * @return 0 tras DONE válido; -1 con errno ante cualquier fallo.
 */
static int sequenceKey(int fd, unsigned char key, uint32_t id, const ArmSequenceIo *io) {
    long long startedAt = sequenceTime();
    int pressed = 0;

    if (startedAt == -1 || armApproachKey(fd, id, key) == -1) {
        return -1;
    }
    for (;;) {
        ArmStatus status;
        unsigned char character;
        long long now = sequenceTime();
        int input;

        if (now == -1 || armGetStatus(fd, &status) == -1) {
            return -1;
        }
        if (now - startedAt >= SEQUENCE_TIMEOUT_MS) {
            errno = ETIMEDOUT;
            return -1;
        }
        if (status.commandId != id || status.key != key) {
            errno = EPROTO;
            return -1;
        }
        if (status.state == TYPIST_STATE_STOPPED || status.state == TYPIST_STATE_ERROR) {
            errno = EIO;
            return -1;
        }
        input = sequenceInput(io, status.state == TYPIST_STATE_DONE ? 0 : SEQUENCE_POLL_MS,
                              &character);
        if (input == -1) {
            return -1;
        }
        if (input == 1 && character != '\r' && character != '\n') {
            if (!pressed || status.state == TYPIST_STATE_DONE || character < '!' ||
                character > '~') {
                errno = EPROTO;
                return -1;
            }
            if (armReportFeedback(fd, id, key, character) == -1) {
                return -1;
            }
            // Vuelve a consultar antes de aceptar éxito: este byte puede ser una repetición.
            continue;
        }
        if (!pressed && status.state == TYPIST_STATE_READY) {
            if (armPressKey(fd, id, key) == -1) {
                return -1;
            }
            pressed = 1;
        }
        if (pressed && status.state == TYPIST_STATE_DONE) {
            if (status.feedbackCount == 1 && status.error == TYPIST_ERROR_NONE) {
                return 0;
            }
            errno = EIO;
            return -1;
        }
    }
}

/**
 * @brief Espera la liberación entre letras y detecta caracteres tardíos sin mover el brazo.
 * @param fd Descriptor del driver.
 * @param id ID que debe conservarse durante toda la pausa.
 * @param key Letra confirmada que debe conservarse.
 * @param io Entrada del operador.
 * @return 0 al completar; -1 ante entrada inesperada, cancelación o error.
 */
static int sequencePause(int fd, uint32_t id, unsigned char key, const ArmSequenceIo *io) {
    long long startedAt = sequenceTime();
    if (startedAt == -1) {
        return -1;
    }
    for (;;) {
        ArmStatus status;
        unsigned char character;
        long long now = sequenceTime();
        int input;

        if (now == -1 || armGetStatus(fd, &status) == -1) {
            return -1;
        }
        if (status.commandId != id || status.key != key || status.state != TYPIST_STATE_DONE ||
            status.feedbackCount != 1 || status.error != TYPIST_ERROR_NONE) {
            errno = EPROTO;
            return -1;
        }
        input = sequenceInput(io, SEQUENCE_POLL_MS, &character);
        if (input == -1) {
            return -1;
        }
        if (input == 1 && character != '\r' && character != '\n') {
            errno = EPROTO;
            return -1;
        }
        if (now - startedAt >= SEQUENCE_RELEASE_MS) {
            return 0;
        }
    }
}

int armWriteResult(int deviceFd, const ArmResult *result, const ArmSequenceIo *io) {
    ArmResult checked;
    ArmStatus status;
    size_t wordLength;
    size_t total;
    long long startedAt;
    int ownsTrial = 0;
    int outcome = -1;
    int savedError;
    uint32_t id;

    if (deviceFd < 0 || result == NULL || io == NULL || io->read == NULL ||
        strnlen(result->countKeys, ARM_COUNT_BYTES) == ARM_COUNT_BYTES) {
        errno = EINVAL;
        return -1;
    }
    if (armPrepareResult(result->word, result->count, &checked) == -1) {
        return -1;
    }
    if (strcmp(result->word, checked.word) != 0 ||
        strcmp(result->countKeys, checked.countKeys) != 0) {
        errno = EINVAL;
        return -1;
    }
    if (armGetStatus(deviceFd, &status) == -1) {
        return -1;
    }
    if (status.state >= TYPIST_STATE_APPROACHING && status.state <= TYPIST_STATE_VERIFYING) {
        errno = EBUSY;
        return -1;
    }
    wordLength = strlen(result->word);
    total = wordLength + strlen(result->countKeys);
    id = status.commandId;
    startedAt = sequenceTime();
    if (startedAt == -1 || sequenceProgress(io, "await-enter", 0, total, 0) == -1) {
        return -1;
    }
    // Una autorización cubre este resultado; no hay movimientos antes de recibir Enter.
    for (;;) {
        unsigned char character;
        long long now = sequenceTime();
        int input = sequenceInput(io, SEQUENCE_POLL_MS, &character);
        if (input == -1 || now == -1 || armGetStatus(deviceFd, &status) == -1) {
            return -1;
        }
        if (status.state >= TYPIST_STATE_APPROACHING && status.state <= TYPIST_STATE_VERIFYING) {
            errno = EBUSY;
            return -1;
        }
        if (now - startedAt >= SEQUENCE_TIMEOUT_MS) {
            errno = ETIMEDOUT;
            return -1;
        }
        if (input == 1 && (character == '\r' || character == '\n')) {
            break;
        }
        if (input == 1) {
            errno = EPROTO;
            return -1;
        }
    }
    id = status.commandId;
    for (size_t index = 0; index < total; index++) {
        unsigned char key = (unsigned char)(index < wordLength ? result->word[index] :
            result->countKeys[index - wordLength]);
        unsigned char pending;
        int input;

        // El consumidor cambia la representación solo después de confirmar toda la palabra.
        if (index == wordLength &&
            sequenceProgress(io, "number-mode", index, total, 0) == -1) {
            goto cleanup;
        }
        if (sequenceProgress(io, index < wordLength ? "word" : "count", index, total,
                             key) == -1) {
            goto cleanup;
        }
        // Revisa cancelación y entradas tardías antes de iniciar otro movimiento.
        input = sequenceInput(io, 0, &pending);
        if (input == -1) {
            goto cleanup;
        }
        if (input == 1 && pending != '\r' && pending != '\n') {
            errno = EPROTO;
            goto cleanup;
        }
        if (++id == 0) {
            id = 1;
        }
        ownsTrial = 1;
        if (sequenceKey(deviceFd, key, id, io) == -1 ||
            sequenceProgress(io, "confirmed", index + 1, total, key) == -1 ||
            sequencePause(deviceFd, id, key, io) == -1) {
            goto cleanup;
        }
    }
    outcome = 0;

cleanup:
    savedError = errno;
    if (ownsTrial && armStop(deviceFd) == -1 && outcome == 0) {
        savedError = errno;
        outcome = -1;
    }
    if (outcome == 0 && sequenceProgress(io, "done", total, total, 0) == -1) {
        savedError = errno;
        outcome = -1;
    }
    errno = savedError;
    return outcome;
}
