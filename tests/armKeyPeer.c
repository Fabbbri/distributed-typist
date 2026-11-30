#include "armControl.h"
#include "typistIoctl.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <time.h>

/**
 * @brief Conecta la herramienta real a la máquina de estados real, solo en el ejecutable de pruebas.
 * @param fd Descriptor de /dev/null utilizado por la prueba; no se cierra aquí.
 * @param request ioctl de la biblioteca.
 * @param ... Trama del protocolo.
 * @return Cero si acepta; -1 con errno para un rechazo.
 */
int __wrap_ioctl(int fd, unsigned long request, ...) {
    static ArmController arm;
    static int initialized;
    struct timespec now;
    uint32_t nowMs;
    va_list arguments;
    int result = 0;

    (void)fd;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) {
        return -1;
    }
    nowMs = (uint32_t)((uint64_t)now.tv_sec * 1000 + (uint64_t)now.tv_nsec / 1000000);
    if (!initialized) {
        armControllerInit(&arm);
        initialized = 1;
        if (getenv("TYPIST_TEST_BUSY") != NULL) {
            arm.state = TYPIST_STATE_APPROACHING;
            arm.commandId = 77;
            arm.key = 'Q';
        }
    }
    armControllerTick(&arm, nowMs);
    va_start(arguments, request);
    if (request == TYPIST_IOCTL_STATUS) {
        TypistStatusFrame *response = va_arg(arguments, TypistStatusFrame *);

        armControllerTouch(&arm, nowMs);
        armControllerStatus(&arm, response);
    } else if (request == TYPIST_IOCTL_COMMAND) {
        TypistCommandFrame *command = va_arg(arguments, TypistCommandFrame *);

        if (getenv("TYPIST_TEST_BUSY") != NULL) {
            fputs("FAIL: command sent to another active trial\n", stderr);
        }
        if (!armControllerCommand(&arm, command, nowMs)) {
            errno = EPIPE;
            result = -1;
        }
        if (result == 0 && command->bytes[5] == TYPIST_COMMAND_PRESS &&
            getenv("TYPIST_TEST_NOTIFY_PRESS") != NULL) {
            fprintf(stderr, "TEST: press key=%c\n", command->bytes[6]);
        }
    } else {
        errno = ENOTTY;
        result = -1;
    }
    va_end(arguments);
    return result;
}
