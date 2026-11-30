#ifndef TYPIST_USB_PROTOCOL_H
#define TYPIST_USB_PROTOCOL_H

// Protocolo v2: consulta y pruebas de las 26 letras mapeadas en el demo.
#define TYPIST_USB_INTERFACE 0
#define TYPIST_USB_CLASS 0xff
#define TYPIST_USB_SUBCLASS 0
#define TYPIST_USB_INTERFACE_PROTOCOL 0
#define TYPIST_USB_REQUEST_STATUS 0x01
#define TYPIST_USB_REQUEST_COMMAND 0x02
#define TYPIST_USB_REQUEST_TYPE 0xc1
#define TYPIST_USB_COMMAND_TYPE 0x41
#define TYPIST_PROTOCOL_VERSION 2
#define TYPIST_STATE_IDLE 2
#define TYPIST_STATE_APPROACHING 3
#define TYPIST_STATE_READY 4
#define TYPIST_STATE_PRESSING 5
#define TYPIST_STATE_RETREATING 6
#define TYPIST_STATE_VERIFYING 7
#define TYPIST_STATE_DONE 8
#define TYPIST_STATE_STOPPED 9
#define TYPIST_STATE_ERROR 10
#define TYPIST_CAP_STATUS 0x01
#define TYPIST_CAP_Q_TRIAL 0x02
#define TYPIST_CAP_FEEDBACK 0x04
#define TYPIST_CAP_QWER_TRIAL 0x08
#define TYPIST_CAP_ALPHABET_TRIAL 0x10
#define TYPIST_CAPABILITIES (TYPIST_CAP_STATUS | TYPIST_CAP_Q_TRIAL | \
    TYPIST_CAP_FEEDBACK | TYPIST_CAP_QWER_TRIAL | TYPIST_CAP_ALPHABET_TRIAL)
#define TYPIST_ERROR_NONE 0
#define TYPIST_ERROR_NO_KEY 1
#define TYPIST_ERROR_WRONG_KEY 2
#define TYPIST_ERROR_REPEATED_KEY 3
// El código 4 queda reservado para conservar la numeración del protocolo v2.
#define TYPIST_ERROR_HOST_TIMEOUT 5
#define TYPIST_ERROR_USB_LOST 6
#define TYPIST_ERROR_CONFIGURATION 7
#define TYPIST_COMMAND_APPROACH 1
#define TYPIST_COMMAND_PRESS 2
#define TYPIST_COMMAND_FEEDBACK 3
#define TYPIST_COMMAND_STOP 4
#define TYPIST_STATUS_SIZE 16
#define TYPIST_COMMAND_SIZE 16
#define TYPIST_HOST_TIMEOUT_MS 1500
#define TYPIST_STATUS_INITIALIZER {{'T', 'P', 'H', '2', TYPIST_PROTOCOL_VERSION, \
    TYPIST_STATE_IDLE, TYPIST_CAPABILITIES, 0, 0, 0, 0, 0, 0, 0, 0, 0}}

/** Estado: firma, versión, estado, capacidades, error, ID LE32, tecla, cuenta, incorrecta, cero. */
typedef struct {
    unsigned char bytes[TYPIST_STATUS_SIZE];
} TypistStatusFrame;

/** Orden: TPC2, versión, operación, tecla, carácter, ID LE32 y terminador END2. */
typedef struct {
    unsigned char bytes[TYPIST_COMMAND_SIZE];
} TypistCommandFrame;

/**
 * @brief Identifica el repertorio de pruebas implementado por esta versión.
 * @param key Letra mayúscula candidata.
 * @return 1 para A..Z, 0 para cualquier otro byte.
 */
static inline int typistKeyIsSupported(unsigned char key) {
    return key >= 'A' && key <= 'Z';
}

/**
 * @brief Lee el identificador little endian sin depender de alineación ni tipos del kernel.
 * @param bytes Trama válida de al menos doce bytes, no NULL.
 * @return Identificador de 32 bits.
 */
static inline unsigned int typistFrameId(const unsigned char *bytes) {
    return (unsigned int)bytes[8] | ((unsigned int)bytes[9] << 8) |
        ((unsigned int)bytes[10] << 16) | ((unsigned int)bytes[11] << 24);
}

/**
 * @brief Escribe el identificador en el campo compartido de órdenes y estados.
 * @param bytes Trama modificable de al menos doce bytes, no NULL.
 * @param commandId Identificador de 32 bits.
 */
static inline void typistSetFrameId(unsigned char *bytes, unsigned int commandId) {
    for (unsigned int index = 0; index < 4; index++) {
        bytes[8 + index] = (unsigned char)(commandId >> (index * 8));
    }
}

/**
 * @brief Valida estructura, versión y campos del estado v2.
 * @param frame Respuesta completa, o NULL para rechazarla.
 * @return 1 si cumple el contrato; 0 si es incompatible o está mal formada.
 */
static inline int typistStatusIsValid(const TypistStatusFrame *frame) {
    return frame != 0 && frame->bytes[0] == 'T' && frame->bytes[1] == 'P' &&
        frame->bytes[2] == 'H' && frame->bytes[3] == '2' &&
        frame->bytes[4] == TYPIST_PROTOCOL_VERSION &&
        frame->bytes[5] >= TYPIST_STATE_IDLE && frame->bytes[5] <= TYPIST_STATE_ERROR &&
        frame->bytes[6] == TYPIST_CAPABILITIES &&
        frame->bytes[7] <= TYPIST_ERROR_CONFIGURATION &&
        (frame->bytes[12] == 0 || typistKeyIsSupported(frame->bytes[12])) &&
        (frame->bytes[14] == 0 || (frame->bytes[14] >= '!' && frame->bytes[14] <= '~')) &&
        frame->bytes[15] == 0;
}

/**
 * @brief Valida una orden completa antes de transmitirla o programar movimientos.
 * @param frame Orden, o NULL para rechazarla.
 * @return 1 con una orden soportada y sus campos exactos; 0 para rechazarla.
 */
static inline int typistCommandIsValid(const TypistCommandFrame *frame) {
    if (frame == 0 || frame->bytes[0] != 'T' || frame->bytes[1] != 'P' ||
        frame->bytes[2] != 'C' || frame->bytes[3] != '2' ||
        frame->bytes[4] != TYPIST_PROTOCOL_VERSION ||
        frame->bytes[12] != 'E' || frame->bytes[13] != 'N' ||
        frame->bytes[14] != 'D' || frame->bytes[15] != '2') {
        return 0;
    }
    // El paro es incondicional; las otras órdenes pertenecen a una prueba identificada y a su tecla.
    if (frame->bytes[5] == TYPIST_COMMAND_STOP) {
        return frame->bytes[6] == 0 && frame->bytes[7] == 0 &&
            typistFrameId(frame->bytes) == 0;
    }
    if (!typistKeyIsSupported(frame->bytes[6]) || typistFrameId(frame->bytes) == 0) {
        return 0;
    }
    if (frame->bytes[5] == TYPIST_COMMAND_FEEDBACK) {
        return frame->bytes[7] >= '!' && frame->bytes[7] <= '~';
    }
    return (frame->bytes[5] == TYPIST_COMMAND_APPROACH ||
            frame->bytes[5] == TYPIST_COMMAND_PRESS) && frame->bytes[7] == 0;
}

#endif
