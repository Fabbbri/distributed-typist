#include "armOutput.h"
#include "armDevice.h"
#include "armSequence.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

/** Cola local en memoria: el hilo no llama MPI ni conserva punteros del diccionario. */
struct ArmOutput {
    int deviceFd;
    int terminalFd;
    pthread_t thread;
    pthread_mutex_t mutex;
    pthread_cond_t available;
    atomic_bool stopping;
    const volatile sig_atomic_t *stopRequested;
    int busy;
    int pending;
    ArmResult result;
};

/**
 * @brief Recibe un byte del teclado de la consola, independiente del stdin reenviado por MPI.
 * @param opaque Consumidor local.
 * @param timeoutMs Espera máxima.
 * @param character Destino del byte.
 * @return 1 por byte, 0 por espera y -1 con errno ante desconexión o error.
 */
static int readArmKeyboard(void *opaque, unsigned int timeoutMs, unsigned char *character) {
    ArmOutput *output = opaque;
    struct pollfd keyboard = {output->terminalFd, POLLIN, 0};
    int ready = poll(&keyboard, 1, (int)timeoutMs);
    ssize_t count;

    if (ready == -1 && errno == EINTR) {
        return 0;
    }
    if (ready <= 0) {
        return ready;
    }
    if (keyboard.revents & (POLLHUP | POLLERR | POLLNVAL)) {
        errno = EIO;
        return -1;
    }
    count = read(output->terminalFd, character, 1);
    if (count == -1 && (errno == EINTR || errno == EAGAIN)) {
        return 0;
    }
    if (count == 0) {
        errno = EIO;
        return -1;
    }
    return count == 1 ? 1 : -1;
}

/** @brief Consulta la cancelación solicitada por el servidor. @param opaque Consumidor. @return 1 al parar. */
static int armOutputCancelled(void *opaque) {
    ArmOutput *output = opaque;
    return atomic_load(&output->stopping) ||
        (output->stopRequested != NULL && *output->stopRequested);
}

/**
 * @brief Muestra el prefijo confirmado, interpretando las teclas del conteo como dígitos.
 * @param output Consumidor con resultado preparado, no NULL.
 * @param completed Cantidad positiva de teclas confirmadas por la biblioteca.
 * @param key Última tecla física confirmada, en mayúscula.
 * @return 0 al presentar el prefijo, -1 con errno ante incongruencia o error de terminal.
 */
static int displayConfirmedCharacter(ArmOutput *output, size_t completed, unsigned char key) {
    size_t wordLength = strlen(output->result.word);
    char digits[ARM_COUNT_BYTES];
    const char mapping[] = ARM_COUNT_KEY_MAP;
    const char *digitKey;
    size_t digitCount;
    int length;

    // Durante la palabra, incluso Q/W/E/R/T/Y/U/I/O/P se muestran como letras.
    if (completed > 0 && completed <= wordLength &&
        key == (unsigned char)output->result.word[completed - 1]) {
        return dprintf(output->terminalFd, "TYPING: %.*s\n", (int)completed,
                       output->result.word) < 0 ? -1 : 0;
    }
    if (completed <= wordLength) {
        errno = EPROTO;
        return -1;
    }
    // Convierte la tecla ya confirmada; el firmware sigue recibiendo la letra original.
    length = snprintf(digits, sizeof(digits), "%" PRIu64, output->result.count);
    digitCount = completed - wordLength;
    digitKey = strchr(mapping, key);
    if (length <= 0 || (size_t)length >= sizeof(digits) || digitCount > (size_t)length ||
        digitKey == NULL || *digitKey == '\0' ||
        digits[digitCount - 1] != (char)('0' + (digitKey - mapping))) {
        errno = EPROTO;
        return -1;
    }
    return dprintf(output->terminalFd, "TYPING: %s %.*s\n", output->result.word,
                   (int)digitCount, digits) < 0 ? -1 : 0;
}

/**
 * @brief Presenta autorización, transición numérica y caracteres confirmados en la consola.
 * @param opaque Consumidor.
 * @param stage Etapa de la biblioteca.
 * @param completed Letras confirmadas.
 * @param total Cantidad prevista.
 * @param key Letra actual o cero.
 * @return 0 al escribir, -1 con errno ante fallo de terminal.
 */
static int armOutputProgress(void *opaque, const char *stage, size_t completed,
                              size_t total, unsigned char key) {
    ArmOutput *output = opaque;
    int result;

    if (strcmp(stage, "await-enter") == 0) {
        result = dprintf(output->terminalFd,
            "\nINFO: letter mode active\n"
            "INFO: arm result word=%s count=%" PRIu64 " encoded-count=%s\n"
            "INFO: keep this terminal focused; Enter starts the whole result; "
            "Space/!/Esc/Ctrl+C cancels; do not type the expected letters\n",
            output->result.word, output->result.count, output->result.countKeys);
    } else if (strcmp(stage, "number-mode") == 0) {
        result = dprintf(output->terminalFd,
            "INFO: numeric mode active: " ARM_COUNT_KEY_MAP " -> 0123456789\n");
    } else if (strcmp(stage, "done") == 0) {
        result = dprintf(output->terminalFd,
            "RESULT: %s %" PRIu64 "\n"
            "PASS: arm result complete; confirmed sequence=%s%s (%zu letters)\n",
            output->result.word, output->result.count, output->result.word,
            output->result.countKeys, completed);
    } else {
        result = dprintf(output->terminalFd, "INFO: arm %s %zu/%zu key=%c\n",
                         stage, completed, total, key);
    }
    if (result < 0) {
        return -1;
    }
    // El texto visible avanza con confirmaciones físicas, nunca solo con órdenes enviadas.
    return strcmp(stage, "confirmed") == 0 ?
        displayConfirmedCharacter(output, completed, key) : 0;
}

/**
 * @brief Ejecuta un resultado conservando y restaurando la configuración de terminal.
 * @param output Consumidor que posee driver, terminal y resultado.
 * @return 0 al completar; -1 con errno ante fallo o cancelación.
 */
static int performArmResult(ArmOutput *output) {
    struct termios original;
    struct termios active;
    ArmSequenceIo io = {readArmKeyboard, armOutputCancelled, armOutputProgress, output};
    sigset_t jobControl;
    sigset_t originalMask;
    pid_t foreground;
    int terminalChanged = 0;
    int foregroundChanged = 0;
    int result = -1;
    int savedError;
    int maskError;

    // MPI puede crear otro grupo de procesos: tomar la consola evita SIGTTOU/SIGTTIN.
    // Solo se bloquea SIGTTOU en este hilo mientras transfiere y restaura el primer plano.
    if (sigemptyset(&jobControl) == -1 || sigaddset(&jobControl, SIGTTOU) == -1) {
        return -1;
    }
    maskError = pthread_sigmask(SIG_BLOCK, &jobControl, &originalMask);
    if (maskError != 0) {
        errno = maskError;
        return -1;
    }
    foreground = tcgetpgrp(output->terminalFd);
    if (foreground == -1) {
        goto cleanup;
    }
    if (foreground != getpgrp()) {
        if (tcsetpgrp(output->terminalFd, getpgrp()) == -1) {
            goto cleanup;
        }
        foregroundChanged = 1;
    }
    if (tcgetattr(output->terminalFd, &original) == -1) {
        goto cleanup;
    }
    active = original;
    // Ctrl+C cancela este resultado como byte; SIGTERM sigue deteniendo el servidor.
    active.c_lflag &= ~(ICANON | ECHO | ISIG);
    active.c_iflag &= ~(IXON | ICRNL);
    active.c_cc[VMIN] = 0;
    active.c_cc[VTIME] = 0;
    if (tcsetattr(output->terminalFd, TCSAFLUSH, &active) == -1) {
        goto cleanup;
    }
    terminalChanged = 1;
    result = armWriteResult(output->deviceFd, &output->result, &io);

cleanup:
    savedError = errno;
    // Incluso cancelar antes de Enter debe devolver terminal y primer plano al lanzador.
    if (terminalChanged && tcsetattr(output->terminalFd, TCSANOW, &original) == -1 && result == 0) {
        savedError = errno;
        result = -1;
    }
    if (foregroundChanged && tcsetpgrp(output->terminalFd, foreground) == -1 && result == 0) {
        savedError = errno;
        result = -1;
    }
    maskError = pthread_sigmask(SIG_SETMASK, &originalMask, NULL);
    if (maskError != 0 && result == 0) {
        savedError = maskError;
        result = -1;
    }
    errno = savedError;
    return result;
}

/**
 * @brief Espera resultados copiados y los escribe de uno en uno sin bloquear el servidor TCP.
 * @param opaque Consumidor propio del coordinador.
 * @return NULL al solicitar cierre.
 */
static void *consumeArmResults(void *opaque) {
    ArmOutput *output = opaque;

    for (;;) {
        pthread_mutex_lock(&output->mutex);
        while (!output->pending && !atomic_load(&output->stopping)) {
            pthread_cond_wait(&output->available, &output->mutex);
        }
        if (atomic_load(&output->stopping)) {
            pthread_mutex_unlock(&output->mutex);
            return NULL;
        }
        output->pending = 0;
        pthread_mutex_unlock(&output->mutex);
        if (performArmResult(output) == -1) {
            int savedError = errno;
            fprintf(stderr, "ERROR: arm result failed: %s; no automatic retry\n",
                    strerror(savedError));
            (void)dprintf(output->terminalFd, "ERROR: arm result failed: %s; no automatic retry\n",
                          strerror(savedError));
        } else {
            printf("INFO: arm result physically confirmed word=%s count=%" PRIu64 "\n",
                   output->result.word, output->result.count);
            (void)fflush(stdout);
        }
        pthread_mutex_lock(&output->mutex);
        output->busy = 0;
        pthread_mutex_unlock(&output->mutex);
    }
}

/**
 * @brief Adquiere los descriptores locales y comprueba el protocolo sin mover servos.
 * @param output Contexto con descriptores inicializados en -1.
 * @param devicePath Nodo del módulo propio.
 * @param terminalPath Consola del teclado.
 * @return 0 al abrir ambos; -1 con errno, dejando su liberación al llamador.
 */
static int openArmOutput(ArmOutput *output, const char *devicePath, const char *terminalPath) {
    ArmStatus status;
    struct termios terminal;

    if (terminalPath == NULL || terminalPath[0] == 0) {
        errno = EINVAL;
        return -1;
    }
    output->deviceFd = armOpen(devicePath);
    if (output->deviceFd == -1 || armGetStatus(output->deviceFd, &status) == -1) {
        return -1;
    }
    output->terminalFd = open(terminalPath, O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (output->terminalFd == -1 || tcgetattr(output->terminalFd, &terminal) == -1) {
        return -1;
    }
    return 0;
}

ArmOutput *armOutputStart(const char *devicePath, const char *terminalPath) {
    ArmOutput *output = calloc(1, sizeof(*output));
    int error;

    if (output == NULL) {
        return NULL;
    }
    output->deviceFd = -1;
    output->terminalFd = -1;
    atomic_init(&output->stopping, false);
    if (openArmOutput(output, devicePath, terminalPath) == -1) {
        goto failed;
    }
    error = pthread_mutex_init(&output->mutex, NULL);
    if (error != 0) {
        errno = error;
        goto failed;
    }
    error = pthread_cond_init(&output->available, NULL);
    if (error != 0) {
        pthread_mutex_destroy(&output->mutex);
        errno = error;
        goto failed;
    }
    error = pthread_create(&output->thread, NULL, consumeArmResults, output);
    if (error == 0) {
        return output;
    }
    pthread_cond_destroy(&output->available);
    pthread_mutex_destroy(&output->mutex);
    errno = error;

failed:
    error = errno;
    if (output->terminalFd >= 0) {
        (void)close(output->terminalFd);
    }
    if (output->deviceFd >= 0) {
        (void)armClose(output->deviceFd);
    }
    free(output);
    errno = error;
    return NULL;
}

int armOutputSubmit(ArmOutput *output, const char *word, uint64_t count) {
    ArmResult prepared;

    if (output == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (armPrepareResult(word, count, &prepared) == -1) {
        return -1;
    }
    pthread_mutex_lock(&output->mutex);
    if (output->busy || atomic_load(&output->stopping)) {
        pthread_mutex_unlock(&output->mutex);
        errno = EBUSY;
        return -1;
    }
    output->result = prepared;
    output->busy = 1;
    output->pending = 1;
    pthread_cond_signal(&output->available);
    pthread_mutex_unlock(&output->mutex);
    return 0;
}

void armOutputClose(ArmOutput *output) {
    if (output == NULL) {
        return;
    }
    atomic_store(&output->stopping, true);
    pthread_mutex_lock(&output->mutex);
    pthread_cond_signal(&output->available);
    pthread_mutex_unlock(&output->mutex);
    pthread_join(output->thread, NULL);
    pthread_cond_destroy(&output->available);
    pthread_mutex_destroy(&output->mutex);
    (void)close(output->terminalFd);
    (void)armClose(output->deviceFd);
    free(output);
}

int armOutputRun(const char *devicePath, const char *word, uint64_t count,
                  const volatile sig_atomic_t *stopRequested) {
    ArmOutput output = {.deviceFd = -1, .terminalFd = -1};
    int result = -1;
    int savedError;

    atomic_init(&output.stopping, false);
    output.stopRequested = stopRequested;
    if (armPrepareResult(word, count, &output.result) == -1 ||
        openArmOutput(&output, devicePath, "/dev/tty") == -1) goto cleanup;
    result = performArmResult(&output);

cleanup:
    savedError = errno;
    if (output.terminalFd >= 0) {
        (void)close(output.terminalFd);
    }
    if (output.deviceFd >= 0) {
        (void)armClose(output.deviceFd);
    }
    errno = savedError;
    return result;
}
