#ifndef ARM_SEQUENCE_H
#define ARM_SEQUENCE_H

#include <stddef.h>
#include <stdint.h>

#define ARM_WORD_BYTES 4096
#define ARM_COUNT_BYTES 21
// El índice decimal de cada tecla define el modo numérico: Q=0, ..., P=9.
#define ARM_COUNT_KEY_MAP "QWERTYUIOP"

/** Resultado propio, normalizado y validado antes de mover el dispositivo. */
typedef struct {
    char word[ARM_WORD_BYTES + 1];
    char countKeys[ARM_COUNT_BYTES];
    uint64_t count;
} ArmResult;

/** E/S prestada: read devuelve 1 por byte, 0 por espera y -1 con errno. */
typedef struct {
    // Obligatorio; timeoutMs=0 consulta sin esperar. No debe inventar eventos de teclado.
    int (*read)(void *context, unsigned int timeoutMs, unsigned char *character);
    // Opcional; un valor distinto de cero cancela la operación.
    int (*cancelled)(void *context);
    // Opcional; devuelve 0 o -1 con errno. Se ejecuta en el hilo llamador.
    int (*progress)(void *context, const char *stage, size_t completed,
                    size_t total, unsigned char key);
    void *context;
} ArmSequenceIo;

/**
 * @brief Prepara letras A–Z y representa 0123456789 mediante QWERTYUIOP.
 * @param word Palabra UTF-8 de hasta ARM_WORD_BYTES; elimina dígitos y marcas de acento.
 * @param count Conteo positivo; conserva los 64 bits.
 * @param result Destino no NULL; se publica solo tras validar toda la entrada.
 * @return 0 al preparar; -1 con errno, sin órdenes físicas. ENODATA si no quedan letras.
 * Pliega vocales latinas acentuadas, ñ y ç; rechaza caracteres sin representación.
 */
int armPrepareResult(const char *word, uint64_t count, ArmResult *result);

/**
 * @brief Escribe palabra y conteo tras un Enter, verificando cada letra del teclado real.
 * @param deviceFd Descriptor propio del driver, prestado y abierto para escritura.
 * @param result Resultado preparado; no se modifica.
 * @param io Entrada de teclado, cancelación y progreso del llamador; read es obligatorio.
 * @return 0 solo tras confirmar todas las letras y STOP; -1 con errno ante fallo o cancelación.
 * Espera hasta 60 s por inicio y por letra. Espacio, !, Esc o Ctrl+C cancelan.
 * Detiene su propia operación al salir, sin reintentos ni recuperación automática.
 * Notifica number-mode una vez al completar la palabra, antes de cualquier tecla del conteo.
 * El lector devuelve las letras físicas originales para validar el firmware.
 * El llamador conserva la configuración de terminal y la propiedad del descriptor.
 */
int armWriteResult(int deviceFd, const ArmResult *result, const ArmSequenceIo *io);

#endif
