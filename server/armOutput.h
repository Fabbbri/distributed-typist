#ifndef ARM_OUTPUT_H
#define ARM_OUTPUT_H

#include <stdint.h>
#include <signal.h>

typedef struct ArmOutput ArmOutput;

/**
 * @brief Abre driver y terminal locales e inicia un consumidor sin órdenes físicas iniciales.
 * @param devicePath Nodo propio de Linux; no NULL.
 * @param terminalPath Terminal real para recibir el teclado; normalmente /dev/tty.
 * @return Contexto propio, o NULL con errno. Solo el coordinador debe invocarlo.
 */
ArmOutput *armOutputStart(const char *devicePath, const char *terminalPath);

/**
 * @brief Copia un resultado a una cola de capacidad uno, sin esperar al movimiento del brazo.
 * @param output Consumidor activo, no NULL.
 * @param word Palabra UTF-8 prestada; se valida y normaliza antes de copiar.
 * @param count Conteo positivo.
 * @return 0 al aceptar; -1 con errno (EBUSY si ya hay un resultado pendiente o activo).
 * Aceptación no significa escritura terminada. No se reintentan resultados fallidos.
 */
int armOutputSubmit(ArmOutput *output, const char *word, uint64_t count);

/**
 * @brief Cancela la espera o escritura, une el consumidor y libera sus descriptores.
 * @param output Contexto propio o NULL; no usarlo después.
 */
void armOutputClose(ArmOutput *output);

/**
 * @brief Ejecuta un resultado en primer plano usando biblioteca y driver propios.
 * @param devicePath Nodo del driver.
 * @param word Palabra UTF-8.
 * @param count Conteo positivo.
 * @param stopRequested Indicador prestado de señales, o NULL.
 * @return 0 tras escribir y detener; -1 con errno ante fallo o cancelación.
 */
int armOutputRun(const char *devicePath, const char *word, uint64_t count,
                  const volatile sig_atomic_t *stopRequested);

#endif
