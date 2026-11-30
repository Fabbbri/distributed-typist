#include "armOutput.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>

static volatile sig_atomic_t stopRequested;

/** @brief Solicita cancelación sin realizar E/S desde la señal. @param number Señal recibida. */
static void stopResult(int number) {
    (void)number;
    stopRequested = 1;
}

/**
 * @brief Recibe palabra y cantidad mediante la misma integración que usa el coordinador MPI.
 * @param argumentCount Cantidad de argumentos.
 * @param arguments Ejecutable, dispositivo, palabra y conteo decimal positivo.
 * @return EXIT_SUCCESS solo al confirmar físicamente el resultado completo.
 */
int main(int argumentCount, char *arguments[]) {
    char *end;
    uintmax_t count;
    struct sigaction action = {0};
    const int signals[] = {SIGINT, SIGTERM, SIGHUP, SIGTSTP};

    if (argumentCount != 4 || arguments[3][0] < '0' || arguments[3][0] > '9') {
        fprintf(stderr, "Usage: %s /dev/typistN <word> <positive-count>\n", arguments[0]);
        return EXIT_FAILURE;
    }
    errno = 0;
    count = strtoumax(arguments[3], &end, 10);
    if (errno != 0 || *end != 0 || count == 0 || count > UINT64_MAX) {
        fprintf(stderr, "ERROR: count must be a positive uint64 decimal integer\n");
        return EXIT_FAILURE;
    }
    // Permite que la función restaure terminal y pare su prueba antes de salir por señal.
    action.sa_handler = stopResult;
    if (sigemptyset(&action.sa_mask) == -1) {
        return EXIT_FAILURE;
    }
    for (size_t index = 0; index < sizeof(signals) / sizeof(signals[0]); index++) {
        if (sigaction(signals[index], &action, NULL) == -1) {
            perror("ERROR: install result stop handler");
            return EXIT_FAILURE;
        }
    }
    if (armOutputRun(arguments[1], arguments[2], (uint64_t)count, &stopRequested) == -1) {
        perror("ERROR: write arm result");
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
