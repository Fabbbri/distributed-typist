#include "armDevice.h"
#include "typistArmCalibration.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define HOST_POLL_MS 10
#define TRIAL_TIMEOUT_MS 60000

static volatile sig_atomic_t stopRequested;

/**
 * @brief Solicita paro desde una señal, dejando E/S y restauración de terminal al bucle normal.
 * @param signalNumber Señal recibida.
 */
static void requestStop(int signalNumber) {
    (void)signalNumber;
    stopRequested = 1;
}

/**
 * @brief Obtiene tiempo monotónico para acotar la sesión, sin depender del reloj de calendario.
 * @return Milisegundos, o -1 con errno.
 */
static long long monotonicMilliseconds(void) {
    struct timespec now;

    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        return -1;
    }
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/**
 * @brief Ejecuta una aproximación y una pulsación separadas por la inspección del operador.
 * @param deviceFd Descriptor abierto por la biblioteca.
 * @param ownsTrial Recibe uno antes de transmitir una aproximación propia, incluso si falla el ACK.
 * @param calibration Referencia estática de la tecla seleccionada, no NULL.
 * @return EXIT_SUCCESS solo al confirmar una letra esperada; EXIT_FAILURE ante paro o error.
 */
static int runTrial(int deviceFd, int *ownsTrial, const TypistKeyCalibration *calibration) {
    ArmStatus status;
    uint32_t commandId = 0;
    unsigned char previousState = 0;
    int started = 0;
    int pressed = 0;
    const unsigned char key = calibration->key;
    long long startedAt = monotonicMilliseconds();

    if (startedAt == -1 || armGetStatus(deviceFd, &status) == -1) {
        perror("ERROR: initialize key trial");
        return EXIT_FAILURE;
    }
    if (status.state >= TYPIST_STATE_APPROACHING && status.state <= TYPIST_STATE_VERIFYING) {
        fprintf(stderr, "ERROR: another trial is active; stop it before starting\n");
        return EXIT_FAILURE;
    }
    commandId = status.commandId + 1;
    if (commandId == 0) {
        commandId = 1;
    }
    printf("INFO: %c trial; keep this terminal focused; do not type %c yourself\n", key, key);
    printf("INFO: commanded approach {%d,%d,%d}; first enabling does not measure joint angles\n",
           calibration->base, calibration->shoulder, calibration->approachElbow);
    puts("INFO: Enter = approach; Space/!/Esc/Ctrl+C = stop pulses");
    if (fflush(stdout) == EOF) {
        return EXIT_FAILURE;
    }
    for (;;) {
        struct pollfd keyboard = {STDIN_FILENO, POLLIN, 0};
        long long nowMs = monotonicMilliseconds();
        unsigned char characters[32];
        ssize_t count;
        int pollResult;

        // Consulta frecuente: entrega realimentación y renueva la supervisión de 1500 ms del firmware.
        if (stopRequested || nowMs == -1 || nowMs - startedAt >= TRIAL_TIMEOUT_MS) {
            fprintf(stderr, "WARN: %c trial cancelled or timed out\n", key);
            return EXIT_FAILURE;
        }
        if (armGetStatus(deviceFd, &status) == -1) {
            perror("ERROR: query key trial");
            return EXIT_FAILURE;
        }
        if (started && (status.commandId != commandId || status.key != key)) {
            fprintf(stderr, "ERROR: device restarted or trial ID/key changed\n");
            return EXIT_FAILURE;
        }
        if (started && status.state != previousState) {
            printf("INFO: %c trial id=%u state=%u feedback=%u error=%u\n",
                   key, (unsigned int)commandId, (unsigned int)status.state,
                   (unsigned int)status.feedbackCount, (unsigned int)status.error);
            previousState = status.state;
            // Distingue la retirada ordenada de una pérdida de postura al suprimir pulsos.
            if (status.state == TYPIST_STATE_PRESSING) {
                printf("INFO: elbow descending toward limit %d; base/shoulder held at {%d,%d}\n",
                       calibration->pressElbow, calibration->base, calibration->shoulder);
            } else if (status.state == TYPIST_STATE_RETREATING) {
                printf("INFO: elbow retreating toward %d; base/shoulder held at {%d,%d}\n",
                       calibration->approachElbow, calibration->base, calibration->shoulder);
            }
            if (status.state == TYPIST_STATE_READY) {
                // Descarta Enter antiguos, pero nunca descarta un paro o posible contacto.
                while ((count = read(STDIN_FILENO, characters, sizeof(characters))) > 0) {
                    for (ssize_t index = 0; index < count; index++) {
                        if (characters[index] != '\r' && characters[index] != '\n') {
                            fprintf(stderr, "WARN: input at approach boundary; trial cancelled\n");
                            return EXIT_FAILURE;
                        }
                    }
                }
                if (count < 0 || stopRequested) {
                    return EXIT_FAILURE;
                }
                printf("INFO: inspect %c approach without contact; Enter = press once; Esc = cancel\n",
                       key);
            }
            if (fflush(stdout) == EOF) {
                return EXIT_FAILURE;
            }
        }
        if (pressed && status.state == TYPIST_STATE_DONE &&
            status.feedbackCount == 1 && status.error == TYPIST_ERROR_NONE) {
            // No anuncia éxito si todavía hay una letra repetida o un paro en la cola local.
            if (poll(&keyboard, 1, 0) != 0 || stopRequested) {
                fprintf(stderr, "ERROR: pending input at end of key trial\n");
                return EXIT_FAILURE;
            }
            printf("PASS: one physical %c received; retreat and release window complete\n", key);
            return fflush(stdout) == EOF ? EXIT_FAILURE : EXIT_SUCCESS;
        }
        if (started && (status.state == TYPIST_STATE_ERROR ||
                        status.state == TYPIST_STATE_STOPPED)) {
            fprintf(stderr, "ERROR: %c trial ended: state=%u error=%u feedback=%u unexpected=%c\n",
                    key, (unsigned int)status.state, (unsigned int)status.error,
                    (unsigned int)status.feedbackCount,
                    status.unexpectedKey != 0 ? status.unexpectedKey : '-');
            return EXIT_FAILURE;
        }
        pollResult = poll(&keyboard, 1, HOST_POLL_MS);
        if (pollResult == -1 && errno == EINTR) {
            continue;
        }
        if (pollResult == -1 || (keyboard.revents & (POLLHUP | POLLERR | POLLNVAL))) {
            fprintf(stderr, "ERROR: keyboard input unavailable\n");
            return EXIT_FAILURE;
        }
        if (pollResult == 0) {
            continue;
        }
        count = read(STDIN_FILENO, characters, sizeof(characters));
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            fprintf(stderr, "ERROR: keyboard input ended\n");
            return EXIT_FAILURE;
        }
        for (ssize_t index = 0; index < count; index++) {
            unsigned char character = characters[index];

            if (character == ' ' || character == '!' || character == 0x1b || stopRequested) {
                return EXIT_FAILURE;
            }
            // Solo Enter autoriza las dos etapas; las letras observadas no son órdenes de movimiento.
            if (character == '\r' || character == '\n') {
                if (!started) {
                    *ownsTrial = 1;
                    if (armApproachKey(deviceFd, commandId, key) == -1) {
                        perror("ERROR: request key approach");
                        return EXIT_FAILURE;
                    }
                    started = 1;
                } else if (status.state == TYPIST_STATE_READY && !pressed) {
                    if (armPressKey(deviceFd, commandId, key) == -1) {
                        perror("ERROR: request key press");
                        return EXIT_FAILURE;
                    }
                    pressed = 1;
                }
            } else if (character >= '!' && character <= '~' && started) {
                if (!pressed) {
                    fprintf(stderr, "ERROR: key input before press; inspect unexpected contact\n");
                    return EXIT_FAILURE;
                }
                if (armReportFeedback(deviceFd, commandId, key, character) == -1) {
                    perror("ERROR: report physical key");
                    return EXIT_FAILURE;
                }
                // Registra cada byte una sola vez; no filtra repeticiones ni reenvía el evento.
                printf("INFO: keyboard feedback '%c' at +%lld ms; last observed state=%u\n",
                       character, nowMs - startedAt, (unsigned int)status.state);
                if (fflush(stdout) == EOF) {
                    return EXIT_FAILURE;
                }
            } else if (pressed) {
                // Una respuesta fuera de ASCII no se ignora ni se anuncia como una letra válida.
                fprintf(stderr, "ERROR: unsupported keyboard input\n");
                return EXIT_FAILURE;
            }
        }
    }
}

/**
 * @brief Abre el driver y prepara paro y restauración de terminal en las salidas gestionadas.
 * @param argumentCount Cantidad de argumentos.
 * @param arguments Ejecutable, dispositivo y letra A..Z.
 * @return EXIT_SUCCESS tras una prueba confirmada; EXIT_FAILURE ante errores.
 */
int main(int argumentCount, char *arguments[]) {
    struct termios originalTerminal;
    struct termios trialTerminal;
    struct sigaction stopAction = {0};
    int deviceFd = -1;
    int terminalChanged = 0;
    int ownsTrial = 0;
    int result = EXIT_FAILURE;
    const int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGTSTP};
    unsigned char key = argumentCount == 3 ? (unsigned char)arguments[2][0] : 0;
    const TypistKeyCalibration *calibration;

    if (key >= 'a' && key <= 'z') {
        key -= 'a' - 'A';
    }
    calibration = typistGetCalibration(key);

    // Exige una terminal real antes de abrir el dispositivo o emitir órdenes.
    if (argumentCount != 3 || strlen(arguments[2]) != 1 || calibration == NULL ||
        !isatty(STDIN_FILENO)) {
        fprintf(stderr, "Usage: %s /dev/typistN <A-Z> (interactive terminal required)\n",
                arguments[0]);
        return EXIT_FAILURE;
    }
    if (tcgetattr(STDIN_FILENO, &originalTerminal) == -1) {
        perror("ERROR: read terminal configuration");
        return EXIT_FAILURE;
    }
    stopAction.sa_handler = requestStop;
    if (sigemptyset(&stopAction.sa_mask) == -1) {
        return EXIT_FAILURE;
    }
    for (size_t index = 0; index < sizeof(signals) / sizeof(signals[0]); index++) {
        if (sigaction(signals[index], &stopAction, NULL) == -1) {
            perror("ERROR: install stop handler");
            return EXIT_FAILURE;
        }
    }
    deviceFd = armOpen(arguments[1]);
    if (deviceFd == -1) {
        perror("ERROR: open typist kernel device");
        return EXIT_FAILURE;
    }
    trialTerminal = originalTerminal;
    trialTerminal.c_lflag &= ~(ICANON | ECHO);
    trialTerminal.c_iflag &= ~(IXON | ICRNL);
    trialTerminal.c_cc[VMIN] = 0;
    trialTerminal.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &trialTerminal) == -1) {
        perror("ERROR: configure trial terminal");
        goto cleanup;
    }
    terminalChanged = 1;
    result = runTrial(deviceFd, &ownsTrial, calibration);

cleanup:
    // Solicita paro incluso tras un timeout de aceptación incierta; el firmware también supervisa al host.
    if (ownsTrial) {
        // La caída posterior a este punto no es una segunda orden de descenso.
        puts("INFO: stopping pulses on all axes; active position holding ends");
        (void)fflush(stdout);
        if (armStop(deviceFd) == -1) {
            perror("WARN: stop not confirmed; firmware host timeout disables pulses");
            result = EXIT_FAILURE;
        }
    }
    if (terminalChanged && tcsetattr(STDIN_FILENO, TCSANOW, &originalTerminal) == -1) {
        perror("ERROR: restore terminal");
        result = EXIT_FAILURE;
    }
    if (armClose(deviceFd) == -1) {
        perror("ERROR: close typist device");
        result = EXIT_FAILURE;
    }
    return result;
}
