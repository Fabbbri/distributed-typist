#include "armDevice.h"
#include "typistIoctl.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

int armOpen(const char *devicePath) {
    struct stat deviceInfo;
    int deviceFd = -1;
    int metadataResult = -1;

    if (devicePath == NULL || *devicePath == '\0') {
        errno = EINVAL;
        return -1;
    }
    // O_NONBLOCK evita bloquear si se entrega una FIFO por error antes de comprobar el tipo.
    deviceFd = open(devicePath, O_RDWR | O_CLOEXEC | O_NONBLOCK);
    if (deviceFd == -1) {
        return -1;
    }
    metadataResult = fstat(deviceFd, &deviceInfo);
    if (metadataResult == -1 || !S_ISCHR(deviceInfo.st_mode)) {
        int savedError = metadataResult == -1 ? errno : ENODEV;
        // La ruta inválida no debe dejar un descriptor adquirido ni ocultar el error principal.
        (void)close(deviceFd);
        errno = savedError;
        return -1;
    }
    return deviceFd;
}

int armGetStatus(int deviceFd, ArmStatus *status) {
    TypistStatusFrame frame = {{0}};
    int result = -1;

    if (deviceFd < 0 || status == NULL) {
        errno = EINVAL;
        return -1;
    }
    // Solo se reintenta una consulta sin efectos físicos; no hay operaciones de servo.
    do {
        result = ioctl(deviceFd, TYPIST_IOCTL_STATUS, &frame);
    } while (result == -1 && errno == EINTR);
    if (result == -1) {
        return -1;
    }
    if (result != 0 || !typistStatusIsValid(&frame)) {
        errno = EPROTO;
        return -1;
    }
    // Publica el estado únicamente después de validar la respuesta completa.
    *status = (ArmStatus){.protocolVersion = frame.bytes[4], .state = frame.bytes[5],
        .capabilities = frame.bytes[6], .error = frame.bytes[7],
        .commandId = typistFrameId(frame.bytes), .key = frame.bytes[12],
        .feedbackCount = frame.bytes[13], .unexpectedKey = frame.bytes[14]};
    return 0;
}

/**
 * @brief Construye y transmite una orden completa sin repetir posibles efectos físicos.
 * @param deviceFd Descriptor válido.
 * @param operation Operación del protocolo.
 * @param commandId Identificador, o cero para STOP.
 * @param key Letra de la prueba, o cero para STOP.
 * @param character Carácter observado, o cero si no es FEEDBACK.
 * @return 0 si el driver acepta; -1 con errno ante error o resultado incompatible.
 */
static int sendCommand(int deviceFd, unsigned char operation, uint32_t commandId,
                        unsigned char key, unsigned char character) {
    TypistCommandFrame command = {{'T', 'P', 'C', '2', TYPIST_PROTOCOL_VERSION,
        operation, key, character,
        0, 0, 0, 0, 'E', 'N', 'D', '2'}};
    int result;

    typistSetFrameId(command.bytes, commandId);
    if (deviceFd < 0 || !typistCommandIsValid(&command)) {
        errno = EINVAL;
        return -1;
    }
    // EINTR/timeout pueden dejar aceptación incierta: el llamador consulta estado o solicita paro.
    result = ioctl(deviceFd, TYPIST_IOCTL_COMMAND, &command);
    if (result > 0) {
        errno = EPROTO;
        return -1;
    }
    return result;
}

int armApproachKey(int deviceFd, uint32_t commandId, unsigned char key) {
    return sendCommand(deviceFd, TYPIST_COMMAND_APPROACH, commandId, key, 0);
}

int armPressKey(int deviceFd, uint32_t commandId, unsigned char key) {
    return sendCommand(deviceFd, TYPIST_COMMAND_PRESS, commandId, key, 0);
}

int armReportFeedback(int deviceFd, uint32_t commandId, unsigned char key,
                       unsigned char character) {
    return sendCommand(deviceFd, TYPIST_COMMAND_FEEDBACK, commandId, key, character);
}

int armApproachQ(int deviceFd, uint32_t commandId) {
    return armApproachKey(deviceFd, commandId, 'Q');
}

int armPressQ(int deviceFd, uint32_t commandId) {
    return armPressKey(deviceFd, commandId, 'Q');
}

int armReportKey(int deviceFd, uint32_t commandId, unsigned char character) {
    return armReportFeedback(deviceFd, commandId, 'Q', character);
}

int armStop(int deviceFd) {
    return sendCommand(deviceFd, TYPIST_COMMAND_STOP, 0, 0, 0);
}

int armClose(int deviceFd) {
    if (deviceFd < 0) {
        errno = EINVAL;
        return -1;
    }
    return close(deviceFd);
}
