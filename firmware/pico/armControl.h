#ifndef ARM_CONTROL_H
#define ARM_CONTROL_H

#include <stdint.h>
#include "typistUsbProtocol.h"

/** Máquina cooperativa sin E/S: las posiciones son consignas y enabled habilita señales. */
typedef struct {
    unsigned int commandId;
    unsigned char key;
    unsigned char state;
    unsigned char error;
    unsigned char feedbackCount;
    unsigned char unexpectedKey;
    unsigned char pressStarted;
    unsigned char phase;
    unsigned char enabled[3];
    int positions[3];
    uint32_t nextStepMs;
    uint32_t lastContactMs;
} ArmController;

/** @brief Inicializa sin pulsos; @param arm Contexto propio no NULL. */
void armControllerInit(ArmController *arm);

/**
 * @brief Registra una consulta válida del host para supervisar su presencia.
 * @param arm Contexto no NULL.
 * @param nowMs Tiempo monotónico módulo 2^32, en milisegundos.
 */
void armControllerTouch(ArmController *arm, uint32_t nowMs);

/**
 * @brief Detiene señales sin retirada ni reactivación automática.
 * @param arm Contexto no NULL.
 * @param error Motivo de paro del protocolo, o NONE para cancelación voluntaria.
 */
void armControllerStop(ArmController *arm, unsigned char error);

/**
 * @brief Valida y acepta una orden, programando el movimiento para tick.
 * @param arm Contexto no NULL.
 * @param command Orden completa no NULL.
 * @param nowMs Tiempo monotónico actual.
 * @return 1 si acepta, incluso repetición idempotente; 0 para STALL sin iniciar otra acción.
 */
int armControllerCommand(ArmController *arm, const TypistCommandFrame *command,
                         uint32_t nowMs);

/**
 * @brief Avanza como máximo un grado por llamada, sin bloquear USB ni acumular pasos atrasados.
 * @param arm Contexto no NULL.
 * @param nowMs Tiempo monotónico actual.
 */
void armControllerTick(ArmController *arm, uint32_t nowMs);

/**
 * @brief Serializa el estado actual sin asignaciones ni dependencia del SDK.
 * @param arm Contexto no NULL.
 * @param response Destino no NULL.
 */
void armControllerStatus(const ArmController *arm, TypistStatusFrame *response);

#endif
