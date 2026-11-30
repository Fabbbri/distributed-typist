#ifndef ARM_DEVICE_H
#define ARM_DEVICE_H

#include <stdint.h>
#include "typistUsbProtocol.h"

typedef struct {
    unsigned char protocolVersion;
    unsigned char state;
    unsigned char capabilities;
    unsigned char error;
    uint32_t commandId;
    unsigned char key;
    unsigned char feedbackCount;
    unsigned char unexpectedKey;
} ArmStatus;

/**
 * @brief Abre el dispositivo del driver propio de Linux, sin utilizar puertos seriales.
 * @param devicePath Ruta no vacía, normalmente /dev/typist0; no NULL.
 * @return Descriptor propio del llamador que debe cerrar con armClose, o -1 con errno.
 */
int armOpen(const char *devicePath);

/**
 * @brief Consulta y valida el estado real publicado por el firmware a través del módulo.
 * @param deviceFd Descriptor abierto por armOpen; no se cierra.
 * @param status Destino no NULL; permanece intacto ante cualquier error.
 * @return 0 si consulta, -1 con errno del driver o EPROTO para una respuesta inválida.
 */
int armGetStatus(int deviceFd, ArmStatus *status);

/**
 * @brief Inicia la aproximación explícita de una letra A..Z mapeada en el demo.
 * @param deviceFd Descriptor abierto; no se cierra.
 * @param commandId ID no nulo nuevo; repetir ID y tecla no reinicia la operación.
 * @param key Letra mayúscula soportada.
 * @return 0 si acepta; -1 con errno. No reintenta órdenes de aceptación incierta.
 */
int armApproachKey(int deviceFd, uint32_t commandId, unsigned char key);

/**
 * @brief Autoriza un descenso solo para el ID y tecla que alcanzaron READY.
 * @param deviceFd Descriptor abierto; no se cierra.
 * @param commandId ID de la aproximación.
 * @param key Letra mayúscula de esa misma aproximación.
 * @return 0 si acepta; -1 con errno. La confirmación del teclado se consulta por separado.
 */
int armPressKey(int deviceFd, uint32_t commandId, unsigned char key);

/**
 * @brief Entrega un evento del teclado físico a la prueba de la tecla indicada.
 * @param deviceFd Descriptor abierto; no se cierra.
 * @param commandId ID de la prueba.
 * @param key Letra mayúscula de esa prueba.
 * @param character Byte ASCII imprimible realmente recibido.
 * @return 0 si acepta; -1 con errno. No reintenta para evitar duplicar eventos.
 */
int armReportFeedback(int deviceFd, uint32_t commandId, unsigned char key,
                       unsigned char character);

/**
 * @brief Inicia la aproximación explícita a Q; habilita ejes según el recorrido del firmware.
 * @param deviceFd Descriptor abierto; no se cierra.
 * @param commandId ID no nulo distinto del último para una nueva prueba; el mismo no reinicia.
 * @return 0 si acepta; -1 con errno. No reintenta automáticamente ante una respuesta perdida.
 */
int armApproachQ(int deviceFd, uint32_t commandId);

/**
 * @brief Inicia un descenso solo después de que la aproximación del mismo ID esté READY.
 * @param deviceFd Descriptor abierto; no se cierra.
 * @param commandId ID de la aproximación aceptada.
 * @return 0 si acepta; -1 con errno. Aceptación no significa pulsación confirmada.
 */
int armPressQ(int deviceFd, uint32_t commandId);

/**
 * @brief Entrega un carácter a una prueba Q; conserva la API de la primera implementación.
 * @param deviceFd Descriptor abierto; no se cierra.
 * @param commandId ID de la prueba activa.
 * @param character Byte ASCII imprimible; una letra diferente provoca retirada y error.
 * @return 0 si acepta; -1 con errno. No reintenta para evitar duplicar observaciones.
 */
int armReportKey(int deviceFd, uint32_t commandId, unsigned char character);

/**
 * @brief Suprime pulsos y cancela la operación sin ordenar retirada ni cortar alimentación.
 * @param deviceFd Descriptor abierto; no se cierra.
 * @return 0 si acepta; -1 con errno. El paro es idempotente y se puede volver a solicitar.
 */
int armStop(int deviceFd);

/**
 * @brief Cierra un descriptor del driver; no reintenta close después de una interrupción.
 * @param deviceFd Descriptor propio válido, que deja de utilizar el llamador.
 * @return 0 si cierra, -1 con errno si falla.
 */
int armClose(int deviceFd);

#endif
