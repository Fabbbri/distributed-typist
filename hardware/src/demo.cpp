#include <Arduino.h>
#include <hardware/clocks.h>
#include <hardware/gpio.h>
#include <hardware/pwm.h>
#include "keyCalibration.h"

// Demo independiente para Pico H original (RP2040), con Arduino Mbed.
// Señales: GP18 = pin físico 24, GP19 = 25 y GP21 = 27.
// Los nombres de ejes no asignan modelos de servo a articulaciones del montaje.
// Alimentar los servos desde la fuente externa de 5 V y unir su negativo con GND de la Pico.
// La fuente disponible es de 2 A: su suficiencia bajo carga aún debe comprobarse.
constexpr int PIN_BASE = TYPIST_ARM_BASE_PIN;
constexpr int PIN_HOMBRO = TYPIST_ARM_SHOULDER_PIN;
constexpr int PIN_CODO = TYPIST_ARM_ELBOW_PIN;

constexpr int INIT_ANGLE = 90;
constexpr int MIN_ANGLE = 0;
constexpr int MAX_ANGLE = 180;
// Paso manual mayor para no depender de tantas repeticiones del teclado.
constexpr int JOG_STEP = 5;
constexpr int FINE_STEP = 1;
constexpr int STEP_DELAY_MS = 18;
constexpr unsigned long KEY_FEEDBACK_TIMEOUT_MS = TYPIST_ARM_CONTACT_WAIT_MS;
constexpr unsigned long KEY_RETREAT_STEP_MS = 2;
constexpr unsigned long KEY_RELEASE_SETTLE_MS = 20;
// Retirada angular para el traslado; no equivale a una altura cartesiana medida.
constexpr int TRANSFER_ELBOW_ANGLE = TYPIST_TRANSFER_ELBOW;
// Dejar que termine la retirada física antes de habilitar o desplazar hombro/base.
// Es un margen temporal; no existe un sensor que confirme la altura real de la punta.
constexpr unsigned long ELBOW_CLEARANCE_SETTLE_MS = 600;
constexpr unsigned long AXIS_ENABLE_SETTLE_MS = 600;
constexpr unsigned long TRANSFER_SETTLE_MS = 200;
constexpr int KEY_BATCH_COUNT = 3;
constexpr unsigned long KEY_BATCH_PAUSE_MS = 500;
constexpr unsigned long WORD_RELEASE_PAUSE_MS = 500;
constexpr unsigned long ARROW_TIMEOUT_MS = 20;
constexpr int SERVO_PERIOD_US = 20000;
constexpr unsigned long PWM_TICK_HZ = 1000000;
static bool pwmReady = false;
// Intervalo inicial reducido respecto al demo ESP32 (500-2400 us).
// Los ángulos son consignas lógicas: ni el recorrido real ni sus límites están calibrados.
constexpr int SERVO_MIN_PULSE_US = 1000;
constexpr int SERVO_MAX_PULSE_US = 2000;
/**
 * @brief Valida las referencias para una prueba que mueve únicamente el codo.
 * @param calibration Letra mayúscula y sus dos referencias de calibración.
 * @return true si las consignas están en rango y base/hombro permanecen constantes.
 */
static constexpr bool calibrationIsValid(const KeyCalibration &calibration) {
    return calibration.key >= 'A' && calibration.key <= 'Z' &&
        calibration.approach.base == calibration.press.base &&
        calibration.approach.shoulder == calibration.press.shoulder &&
        calibration.approach.base >= MIN_ANGLE && calibration.approach.base <= MAX_ANGLE &&
        calibration.approach.shoulder >= MIN_ANGLE &&
        calibration.approach.shoulder <= MAX_ANGLE &&
        calibration.press.elbow >= MIN_ANGLE && calibration.approach.elbow <= MAX_ANGLE &&
        calibration.press.elbow < calibration.approach.elbow;
}

static_assert(calibrationIsValid(Q_CALIBRATION), "Invalid Q elbow-only calibration");
static_assert(calibrationIsValid(W_CALIBRATION), "Invalid W elbow-only calibration");
static_assert(calibrationIsValid(E_CALIBRATION), "Invalid E elbow-only calibration");
static_assert(calibrationIsValid(R_CALIBRATION), "Invalid R elbow-only calibration");
static_assert(calibrationIsValid(T_CALIBRATION), "Invalid T elbow-only estimate");
static_assert(calibrationIsValid(Y_CALIBRATION), "Invalid Y elbow-only estimate");
static_assert(calibrationIsValid(U_CALIBRATION), "Invalid U elbow-only estimate");
static_assert(calibrationIsValid(I_CALIBRATION), "Invalid I elbow-only estimate");
static_assert(calibrationIsValid(O_CALIBRATION), "Invalid O elbow-only estimate");
static_assert(calibrationIsValid(P_CALIBRATION), "Invalid P elbow-only estimate");
static_assert(calibrationIsValid(A_CALIBRATION), "Invalid A elbow-only trial");
static_assert(calibrationIsValid(S_CALIBRATION), "Invalid S elbow-only trial");
static_assert(calibrationIsValid(D_CALIBRATION), "Invalid D elbow-only trial");
static_assert(calibrationIsValid(F_CALIBRATION), "Invalid F elbow-only trial");
static_assert(calibrationIsValid(G_CALIBRATION), "Invalid G elbow-only trial");
static_assert(calibrationIsValid(H_CALIBRATION), "Invalid H elbow-only trial");
static_assert(calibrationIsValid(J_CALIBRATION), "Invalid J elbow-only trial");
static_assert(calibrationIsValid(K_CALIBRATION), "Invalid K elbow-only trial");
static_assert(calibrationIsValid(L_CALIBRATION), "Invalid L elbow-only trial");
static_assert(calibrationIsValid(Z_CALIBRATION), "Invalid Z elbow-only trial");
static_assert(calibrationIsValid(X_CALIBRATION), "Invalid X elbow-only trial");
static_assert(calibrationIsValid(C_CALIBRATION), "Invalid C elbow-only trial");
static_assert(calibrationIsValid(V_CALIBRATION), "Invalid V elbow-only trial");
static_assert(calibrationIsValid(B_CALIBRATION), "Invalid B elbow-only trial");
static_assert(calibrationIsValid(N_CALIBRATION), "Invalid N elbow-only trial");
static_assert(calibrationIsValid(M_CALIBRATION), "Invalid M elbow-only trial");

// GP18 y GP19 comparten un bloque PWM; configurar todos los canales antes de habilitarlos.

int posBase = INIT_ANGLE;
int posHombro = INIT_ANGLE;
int posCodo = INIT_ANGLE;
bool attachedBase = false;
bool attachedHombro = false;
bool attachedCodo = false;
bool ledOn = false;
int activeAxis = 1;
static const KeyCalibration *selectedKey = &Q_CALIBRATION;
static const KeyCalibration *const *selectedRow = KEY_CALIBRATIONS;
static int selectedRowCount = KEY_CALIBRATION_COUNT;
/** Filas de letras disponibles; seleccionarlas no mueve el brazo. */
enum class KeyboardRow { Top, Home, Bottom };

/** Realimentación de la tecla seleccionada recibida desde el monitor, no desde un sensor del brazo. */
struct KeyFeedback {
    bool active;
    unsigned int count;
    ArmPose firstPose;
};
static KeyFeedback keyFeedback = {false, 0, {0, 0, 0}};
/** Primer carácter imprimible incorrecto recibido durante una prueba estimada. */
struct UnexpectedKeyFeedback {
    char key;
    ArmPose firstPose;
};
static UnexpectedKeyFeedback unexpectedKeyFeedback = {0, {0, 0, 0}};

/**
 * @brief Convierte una consigna angular acotada al ancho de pulso del servo.
 * @param servoPin GPIO del canal configurado a SERVO_PERIOD_US.
 * @param position Consigna lógica, limitada aquí al intervalo MIN_ANGLE..MAX_ANGLE.
 */
static void writeAxis(int servoPin, int position) {
    const int boundedPosition = constrain(position, MIN_ANGLE, MAX_ANGLE);
    const int pulseWidth = SERVO_MIN_PULSE_US +
        (boundedPosition - MIN_ANGLE) * (SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US) /
        (MAX_ANGLE - MIN_ANGLE);

    // Cambia el ancho, conservando el período común de los canales del RP2040.
    pwm_set_chan_level(pwm_gpio_to_slice_num(servoPin),
                       pwm_gpio_to_channel(servoPin), pulseWidth);
}

/**
 * @brief Habilita los pulsos de un eje en su última consigna conocida.
 * @param servoPin GPIO del eje.
 * @param isAttached Indicador que se actualiza al habilitar la señal.
 * @param initialPos Consigna inicial; no representa una posición medida.
 */
static void attachAxis(int servoPin, bool &isAttached, int initialPos) {
    if (isAttached) {
        return;
    }
    // La primera activación puede mover el servo hasta esta consigna: probar sin carga.
    writeAxis(servoPin, initialPos);
    isAttached = true;
}

/**
 * @brief Deja las tres señales en bajo; no corta la alimentación externa de los servos.
 */
static void detachAll() {
    // Un nivel cero elimina los pulsos sin deshabilitar el bloque PWM compartido.
    if (pwmReady) {
        pwm_set_gpio_level(PIN_BASE, 0);
        pwm_set_gpio_level(PIN_HOMBRO, 0);
        pwm_set_gpio_level(PIN_CODO, 0);
    }
    attachedBase = false;
    attachedHombro = false;
    attachedCodo = false;
}

/**
 * @brief Comprueba las órdenes de paro en la entrada USB serie.
 * @param discardCommands Si es true, descarta otras órdenes durante un movimiento automático.
 * @return true si se detuvieron los pulsos; false si se puede continuar.
 */
static bool checkEmergencyStop(bool discardCommands = false) {
    // En automático consume la cola completa: un paro no queda detrás de otras órdenes.
    // En manual conserva los comandos para loop hasta encontrar un paro al frente.
    while (Serial.available() > 0) {
        const int character = Serial.peek();
        // Durante la prueba de S, s/S es realimentación; espacio y ! siempre paran.
        const bool testingS = keyFeedback.active && selectedKey->key == 'S';
        if (((character == 's' || character == 'S') && !testingS) ||
            character == '!' || character == ' ') {
            detachAll();
            while (Serial.available() > 0) {
                (void)Serial.read();
            }
            Serial.println("INFO: keyboard stop; pulses disabled, servo power remains on");
            return true;
        }
        if (!discardCommands) {
            break;
        }
        // La selección permanece fija durante el movimiento: los demás comandos se descartan.
        // En una estimación, otro carácter imprimible también inicia la retirada: puede haber
        // alcanzado una tecla vecina. En las referencias medidas conserva el filtro anterior.
        const int expectedKey = selectedKey->key;
        if (keyFeedback.active && (character == expectedKey ||
                                  character == expectedKey + ('a' - 'A'))) {
            if (keyFeedback.count == 0) {
                keyFeedback.firstPose = {posBase, posHombro, posCodo};
            }
            keyFeedback.count++;
        } else if (keyFeedback.active && selectedKey->estimated &&
                   unexpectedKeyFeedback.key == 0 &&
                   character >= '!' && character <= '~') {
            unexpectedKeyFeedback = {static_cast<char>(character),
                                     {posBase, posHombro, posCodo}};
        }
        (void)Serial.read();
    }
    return false;
}

/**
 * @brief Espera con consulta frecuente de paro y sin encolar movimientos del teclado.
 * @param durationMs Duración máxima de la espera, en milisegundos.
 * @param finishOnKey Finaliza al recibir la letra esperada o una tecla incorrecta en estimación.
 * @return true al completar; false si se detuvieron los pulsos.
 */
static bool waitWithStop(unsigned long durationMs, bool finishOnKey = false) {
    const unsigned long startedAt = millis();

    // Sigue atendiendo el paro durante el recorrido y durante el contacto con la tecla.
    while (millis() - startedAt < durationMs) {
        if (checkEmergencyStop(true)) {
            return false;
        }
        if (finishOnKey && (keyFeedback.count != 0 || unexpectedKeyFeedback.key != 0)) {
            return true;
        }
        delay(1);
    }
    return !checkEmergencyStop(true);
}

/**
 * @brief Acerca una consigna a su destino en pasos de un grado, admitiendo paro entre pasos.
 * @param servoPin GPIO del eje.
 * @param isAttached Indicador de señal habilitada.
 * @param current Última consigna enviada; se actualiza durante el recorrido.
 * @param target Destino lógico, limitado al intervalo configurado.
 * @param stepDelayMs Pausa por paso; la retirada de la tecla utiliza un intervalo menor.
 * @return true al completar; false si se solicita un paro.
 */
static bool moveAxisSmooth(int servoPin, bool &isAttached, int &current, int target,
                           unsigned long stepDelayMs = STEP_DELAY_MS) {
    // Comprueba el paro antes de habilitar una señal previamente detenida.
    if (!pwmReady || checkEmergencyStop(true)) {
        return false;
    }
    attachAxis(servoPin, isAttached, current);
    target = constrain(target, MIN_ANGLE, MAX_ANGLE);
    const int step = target > current ? 1 : -1;

    while (current != target) {
        if (checkEmergencyStop(true)) {
            return false;
        }
        current += step;
        writeAxis(servoPin, current);
        if (!waitWithStop(stepDelayMs)) {
            return false;
        }
    }
    return true;
}

/**
 * @brief Imprime una terna de consignas sin añadir un salto de línea.
 * @param pose Postura de calibración o consignas actuales.
 */
static void printPose(const ArmPose &pose) {
    Serial.print("{");
    Serial.print(pose.base);
    Serial.print(", ");
    Serial.print(pose.shoulder);
    Serial.print(", ");
    Serial.print(pose.elbow);
    Serial.print("}");
}

/**
 * @brief Imprime las consignas, sin presentarlas como posiciones medidas del brazo.
 */
static void printPositions() {
    Serial.print("INFO: commanded angles {base, shoulder, elbow} = ");
    printPose({posBase, posHombro, posCodo});
    Serial.println();
}

/**
 * @brief Imprime la tecla seleccionada y sus referencias, sin mover el brazo.
 */
static void printSelectedCalibration() {
    Serial.print("INFO: selected key ");
    Serial.print(selectedKey->key);
    Serial.print("; approach = ");
    printPose(selectedKey->approach);
    Serial.print("; press limit = ");
    printPose(selectedKey->press);
    Serial.println();
    if (selectedKey->estimated) {
        Serial.println("WARN: experimental calibration; use > to inspect approach, then ;");
    }
}

/**
 * @brief Selecciona una referencia por índice de fila, sin emitir pulsos ni modificar consignas.
 * @param index Índice dentro de la fila activa; otros valores conservan la selección anterior.
 */
static void selectKeyByIndex(int index) {
    // Evita envolver cualquiera de las filas al llegar a sus extremos.
    if (index < 0 || index >= selectedRowCount) {
        Serial.println("WARN: row boundary; selected key unchanged");
        return;
    }
    selectedKey = selectedRow[index];
    printSelectedCalibration();
}

/**
 * @brief Selecciona la referencia vecina en la fila activa sin mover el brazo.
 * @param offset Desplazamiento de selección, -1 para anterior o 1 para siguiente.
 */
static void selectAdjacentKey(int offset) {
    // Busca por identidad de la referencia; no depende de la última postura del brazo.
    for (int index = 0; index < selectedRowCount; index++) {
        if (selectedKey == selectedRow[index]) {
            selectKeyByIndex(index + offset);
            return;
        }
    }
    Serial.println("ERROR: selected key is not in the row table");
}

/**
 * @brief Selecciona una fila y su primera tecla sin emitir movimientos.
 * @param row Fila superior, central o inferior del teclado.
 */
static void selectKeyboardRow(KeyboardRow row) {
    // La fila determina los datos de navegación; no mueve articulaciones.
    switch (row) {
        case KeyboardRow::Top:
            selectedRow = KEY_CALIBRATIONS;
            selectedRowCount = KEY_CALIBRATION_COUNT;
            Serial.println("INFO: selected row QWERTYUIOP");
            break;
        case KeyboardRow::Home:
            selectedRow = HOME_ROW_CALIBRATIONS;
            selectedRowCount = HOME_ROW_CALIBRATION_COUNT;
            Serial.println("INFO: selected row ASDFGHJKL");
            break;
        case KeyboardRow::Bottom:
            selectedRow = BOTTOM_ROW_CALIBRATIONS;
            selectedRowCount = BOTTOM_ROW_CALIBRATION_COUNT;
            Serial.println("INFO: selected row ZXCVBNM");
            break;
        default:
            Serial.println("ERROR: invalid keyboard row");
            return;
    }
    selectKeyByIndex(0);
}

/**
 * @brief Identifica letras reservadas como respuesta del teclado en una fila.
 * @param character Byte ASCII recibido por USB serie.
 * @param row Tabla de referencias de una fila.
 * @param count Cantidad de elementos de la tabla.
 * @return true si pertenece a la fila en cualquiera de sus dos cajas.
 */
static bool isRowLetter(int character, const KeyCalibration *const *row, int count) {
    if (row == nullptr || count <= 0) {
        return false;
    }
    // Reserva estas letras fuera de los ciclos para que ecos tardíos no muevan un eje.
    if (character >= 'a' && character <= 'z') {
        character -= 'a' - 'A';
    }
    for (int index = 0; index < count; index++) {
        if (character == row[index]->key) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Comprueba las consignas para mover el codo sobre la tecla seleccionada.
 * @return true con los tres ejes activos y dentro del tramo definido por las referencias.
 * No mide posición física; el traslado entre teclas se realiza por separado.
 */
static bool canMoveSelectedElbow() {
    return pwmReady && attachedBase && attachedHombro && attachedCodo &&
        posBase == selectedKey->approach.base && posHombro == selectedKey->approach.shoulder &&
        posCodo >= selectedKey->press.elbow && posCodo <= selectedKey->approach.elbow;
}

/**
 * @brief Retira la punta de la tecla seleccionada por su tramo de codo calibrado.
 * @return true al alcanzar la postura superior; false ante posición incompatible o paro.
 */
static bool retreatFromSelectedKey() {
    if (!canMoveSelectedElbow()) {
        Serial.println("WARN: retreat requires active axes at the selected base/shoulder");
        printSelectedCalibration();
        return false;
    }
    // No inventa una trayectoria desde otra tecla ni reactiva ejes detenidos.
    return moveAxisSmooth(PIN_CODO, attachedCodo, posCodo, selectedKey->approach.elbow,
                          KEY_RETREAT_STEP_MS);
}

/**
 * @brief Habilita un eje si hace falta, espera y alcanza su consigna de aproximación.
 * @param servoPin GPIO del eje.
 * @param isAttached Estado de habilitación, actualizado si se activa la señal.
 * @param current Última consigna enviada, actualizada durante el recorrido.
 * @param target Consigna de aproximación.
 * @return true al completar; false si se solicita paro.
 */
static bool moveApproachAxis(int servoPin, bool &isAttached, int &current, int target) {
    // No habilita el siguiente eje si se solicitó paro durante el traslado anterior.
    if (checkEmergencyStop(true)) {
        return false;
    }
    if (!isAttached) {
        attachAxis(servoPin, isAttached, current);
        if (!waitWithStop(AXIS_ENABLE_SETTLE_MS)) {
            return false;
        }
    }
    return moveAxisSmooth(servoPin, isAttached, current, target);
}

/**
 * @brief Retira el codo y aproxima los ejes por separado; en Q mueve el hombro al final.
 * @param allowEnable Solo la orden de aproximación permite habilitar ejes tras encender o parar.
 * @return true al alcanzar las consignas de aproximación; false ante paro o ejes inactivos.
 * No mide el recorrido real ni garantiza ausencia de obstáculos entre las calibraciones.
 */
static bool moveToSelectedApproach(bool allowEnable = false) {
    // Una prueba o lote nunca reactiva por sí solo las señales detenidas.
    if (!pwmReady || checkEmergencyStop(true)) {
        return false;
    }
    if ((!attachedBase || !attachedHombro || !attachedCodo) && !allowEnable) {
        Serial.println("WARN: axes inactive; use > for explicit activation and approach first");
        return false;
    }
    if (canMoveSelectedElbow() && posCodo == selectedKey->approach.elbow) {
        return true;
    }

    keyFeedback.active = false;
    Serial.print("INFO: moving to ");
    Serial.print(selectedKey->key);
    Serial.println(selectedKey->key == 'Q' ?
        " approach: elbow up, clearance wait, base, shoulder last" :
        " approach: elbow up, clearance wait, shoulder, base, final elbow");
    if (!attachedBase || !attachedHombro || !attachedCodo) {
        Serial.println("WARN: enabling uses commanded positions, not measured joint angles");
    }

    // Al habilitar el codo por primera vez se pide directamente la retirada, no 90 grados.
    // Sin encoder, esta primera activación puede saltar desde la postura física actual.
    if (!attachedCodo) {
        posCodo = TRANSFER_ELBOW_ANGLE;
        attachAxis(PIN_CODO, attachedCodo, posCodo);
    }
    // Alcanzar una consigna no confirma que el servo ya la alcanzó físicamente.
    // Esperar incluso si la consigna ya era 180: una retirada anterior puede seguir en curso.
    if (!moveAxisSmooth(PIN_CODO, attachedCodo, posCodo, TRANSFER_ELBOW_ANGLE) ||
        !waitWithStop(ELBOW_CLEARANCE_SETTLE_MS)) {
        return false;
    }
    Serial.println("INFO: elbow clearance wait complete");

    // Cada eje sin señal recibe primero su última consigna. Se deja tiempo para asentarse
    // y se mueve un motor por vez; las consignas restantes se mantienen.
    if (selectedKey->key == 'Q') {
        // En Q, orientar la base antes de adelantar el hombro evita el choque informado.
        if (!moveApproachAxis(PIN_BASE, attachedBase, posBase, selectedKey->approach.base) ||
            !moveApproachAxis(PIN_HOMBRO, attachedHombro, posHombro,
                              selectedKey->approach.shoulder)) {
            return false;
        }
    } else {
        if (!moveApproachAxis(PIN_HOMBRO, attachedHombro, posHombro,
                              selectedKey->approach.shoulder) ||
            !moveApproachAxis(PIN_BASE, attachedBase, posBase, selectedKey->approach.base) ||
            !moveAxisSmooth(PIN_CODO, attachedCodo, posCodo, selectedKey->approach.elbow)) {
            return false;
        }
    }
    if (!waitWithStop(TRANSFER_SETTLE_MS)) {
        return false;
    }
    Serial.println("INFO: approach commands complete; physical position is not sensed");
    printPositions();
    return true;
}

/**
 * @brief Desciende hasta recibir realimentación o alcanzar la postura inferior.
 * @return true al finalizar la búsqueda; false ante paro. Sin letra recibida no confirma éxito.
 * Requiere la postura superior activa y keyFeedback inicializado por testSelectedKey.
 */
static bool findKeyActivation() {
    // La referencia limita la búsqueda. No se profundiza si ya llegó una tecla relevante
    // y no se modifica la calibración automáticamente con una sola observación.
    while (posCodo > selectedKey->press.elbow) {
        if (checkEmergencyStop(true)) {
            return false;
        }
        if (keyFeedback.count != 0 || unexpectedKeyFeedback.key != 0) {
            return true;
        }
        posCodo--;
        writeAxis(PIN_CODO, posCodo);
        if (!waitWithStop(STEP_DELAY_MS, true)) {
            return false;
        }
        if (keyFeedback.count != 0 || unexpectedKeyFeedback.key != 0) {
            return true;
        }
    }
    // Acota la espera de USB al llegar al límite; nunca profundiza más para buscar la letra.
    return waitWithStop(KEY_FEEDBACK_TIMEOUT_MS, true);
}

/**
 * @brief Prueba la tecla con ejes activos; una referencia experimental requiere aproximación previa.
 * @return true solo si completó el ciclo y recibió exactamente una letra esperada.
 * Un paro cancela sin reactivar ejes ni retirar a ciegas.
 */
static bool testSelectedKey() {
    // La referencia experimental se acerca en una acción separada para poder observarla primero.
    if (selectedKey->estimated &&
        (!canMoveSelectedElbow() || posCodo != selectedKey->approach.elbow)) {
        Serial.println("WARN: experimental key; use > and inspect approach before ;");
        return false;
    }
    if (!moveToSelectedApproach()) {
        return false;
    }

    // Ignora letras antiguas antes de empezar a buscar una activación nueva.
    if (checkEmergencyStop(true)) {
        return false;
    }
    // El monitor debe conservar el foco para devolver la letra realmente pulsada.
    keyFeedback = {true, 0, {0, 0, 0}};
    unexpectedKeyFeedback = {0, {0, 0, 0}};
    Serial.print("INFO: ");
    Serial.print(selectedKey->key);
    Serial.println(" cycle started; space/! stops it");
    if (selectedKey->key == 'S') {
        Serial.println("INFO: s/S is expected keyboard feedback during this S cycle");
    }
    const bool completed = findKeyActivation() && retreatFromSelectedKey() &&
        waitWithStop(KEY_RELEASE_SETTLE_MS);
    keyFeedback.active = false;
    if (!completed) {
        Serial.println("WARN: key cycle interrupted; inspect the arm before manual recovery");
        return false;
    }
    if (unexpectedKeyFeedback.key != 0) {
        Serial.print("WARN: unexpected key ");
        Serial.print(unexpectedKeyFeedback.key);
        Serial.print(" received at commanded angles ");
        printPose(unexpectedKeyFeedback.firstPose);
        Serial.println("; retreated without continuing the search");
    } else if (keyFeedback.count == 0) {
        Serial.print("WARN: no ");
        Serial.print(selectedKey->key);
        Serial.println(" received; reached the lower bound and retreated");
        Serial.println("INFO: keep monitor focused; do not type the target letter yourself");
    } else {
        Serial.print("INFO: first ");
        Serial.print(selectedKey->key);
        Serial.print(" received at commanded angles ");
        printPose(keyFeedback.firstPose);
        Serial.print("; received characters = ");
        Serial.println(keyFeedback.count);
        if (keyFeedback.count > 1) {
            Serial.println("WARN: repeated key input; refine approach and release calibration");
        }
    }
    Serial.print("INFO: ");
    Serial.print(selectedKey->key);
    Serial.println(" cycle complete; verify the actual keyboard output");
    printPositions();
    return keyFeedback.count == 1 && unexpectedKeyFeedback.key == 0;
}

/**
 * @brief Ejecuta tres pruebas de la tecla elegida y cancela el lote ante el primer fallo o paro.
 */
static void testSelectedKeyBatch() {
    // Las referencias estimadas se observan primero en pruebas individuales.
    if (selectedKey->estimated) {
        Serial.println("WARN: experimental key uses single trials only; use >, then ;");
        return;
    }
    // No continúa presionando si falta la realimentación o hay caracteres repetidos.
    for (int cycle = 1; cycle <= KEY_BATCH_COUNT; cycle++) {
        Serial.print("INFO: batch cycle ");
        Serial.print(cycle);
        Serial.print("/");
        Serial.println(KEY_BATCH_COUNT);
        if (!testSelectedKey()) {
            Serial.println("WARN: batch cancelled; inspect the last cycle before retrying");
            return;
        }
        if (cycle < KEY_BATCH_COUNT && !waitWithStop(KEY_BATCH_PAUSE_MS)) {
            Serial.println("WARN: batch stopped; remaining cycles cancelled");
            return;
        }
    }
    Serial.println("INFO: batch complete; three cycles each received one expected character");
}

/**
 * @brief Pulsa H/O/L/A con traslado automático y confirma cada letra mediante el monitor.
 * La orden explícita permite activar ejes al principio; un paro cancela todo sin reanudación.
 * Se conserva la referencia de la última tecla intentada, incluso si falla el recorrido.
 */
static void testHolaWord() {
    // No toma realimentación antigua ni deja órdenes en cola antes de iniciar la palabra.
    if (!pwmReady || checkEmergencyStop(true)) {
        Serial.println("WARN: HOLA sequence not started");
        return;
    }
    const KeyCalibration *sequence[] = {
        &H_CALIBRATION, &O_CALIBRATION, &L_CALIBRATION, &A_CALIBRATION
    };
    constexpr int sequenceCount = sizeof(sequence) / sizeof(sequence[0]);
    keyFeedback.active = false;
    Serial.println("INFO: HOLA sequence started; keep monitor focused, do not type letters");
    Serial.println("INFO: space/! cancels the entire sequence");

    for (int index = 0; index < sequenceCount; index++) {
        // O pertenece a la fila superior; H/L/A, a la central. La selección no mueve ejes.
        selectedKey = sequence[index];
        const bool topRow = selectedKey == &O_CALIBRATION;
        selectedRow = topRow ? KEY_CALIBRATIONS : HOME_ROW_CALIBRATIONS;
        selectedRowCount = topRow ? KEY_CALIBRATION_COUNT : HOME_ROW_CALIBRATION_COUNT;
        Serial.print("INFO: HOLA step ");
        Serial.print(index + 1);
        Serial.print("/");
        Serial.print(sequenceCount);
        Serial.print(": ");
        Serial.println(selectedKey->key);

        // Solo el primer traslado puede activar ejes. Cada traslado conserva la subida
        // del codo y su espera antes de mover hombro/base, también entre filas distintas.
        bool completed = moveToSelectedApproach(index == 0) && testSelectedKey();
        if (completed) {
            // Sigue contando ecos durante la pausa de liberación, incluidos los de A al final.
            // Un carácter repetido o incorrecto cancela antes de pulsar la siguiente tecla.
            keyFeedback.active = true;
            completed = waitWithStop(WORD_RELEASE_PAUSE_MS);
            keyFeedback.active = false;
            if (keyFeedback.count != 1 || unexpectedKeyFeedback.key != 0) {
                Serial.println("WARN: extra keyboard input during word release pause");
                completed = false;
            }
        }
        if (!completed) {
            keyFeedback.active = false;
            Serial.print("WARN: HOLA sequence cancelled at step ");
            Serial.print(index + 1);
            Serial.println("; remaining letters cancelled, no automatic retry");
            return;
        }
    }
    // Esta confirmación depende de las cuatro respuestas reales recibidas desde el teclado.
    Serial.println("INFO: HOLA sequence complete; confirmed key sequence = hola");
}

/**
 * @brief Incrementa o reduce la consigna del eje elegido y conserva los otros ejes.
 * @param delta Incremento angular solicitado desde el teclado.
 */
static void jogActiveAxis(int delta) {
    if (!pwmReady || checkEmergencyStop()) {
        return;
    }
    // Solo habilita el eje solicitado; los ya activos siguen sosteniendo su consigna.
    if (activeAxis == 1) {
        attachAxis(PIN_BASE, attachedBase, posBase);
        posBase = constrain(posBase + delta, MIN_ANGLE, MAX_ANGLE);
        writeAxis(PIN_BASE, posBase);
    } else if (activeAxis == 2) {
        attachAxis(PIN_HOMBRO, attachedHombro, posHombro);
        posHombro = constrain(posHombro + delta, MIN_ANGLE, MAX_ANGLE);
        writeAxis(PIN_HOMBRO, posHombro);
    } else {
        attachAxis(PIN_CODO, attachedCodo, posCodo);
        posCodo = constrain(posCodo + delta, MIN_ANGLE, MAX_ANGLE);
        writeAxis(PIN_CODO, posCodo);
    }
    printPositions();
}

/**
 * @brief Describe los comandos del demo y el paro desde el teclado.
 */
static void printHelp() {
    Serial.println("INFO: Pico H servo demo v21; hardware PWM 50 Hz; USB serial 115200");
    Serial.println("  1 / 2 / 3     : select base / shoulder / elbow");
    Serial.println("  Arrows or a/d : -5 / +5 degrees on the selected axis");
    Serial.println("  A / D         : fine adjustment, -1 / +1 degree (Shift+a/d)");
    Serial.println("  - / +         : fine adjustment, -1 / +1 degree in any row");
    Serial.println("  p             : print commanded angles");
    Serial.println("  4 / 5 / 6 / 7 : select Q / W / E / R calibration without moving the arm");
    Serial.println("  8 / 9 / 0     : select T / Y / U estimates without moving the arm");
    Serial.println("  z / x         : select ASDFGHJKL at A / QWERTYUIOP at Q; no movement");
    Serial.println("  @ / #         : select top at Q / home at A; no movement");
    Serial.println("  /             : select bottom row ZXCVBNM at Z; no movement");
    Serial.println("  ] / [         : select next / previous key in any row; no movement");
    Serial.println("  n / m         : next / previous alias in top and home rows only");
    Serial.println("                  from U, use n for I, then n for O, then n for P");
    Serial.println("  >             : activate axes if needed and move to selected approach");
    Serial.println("  g             : approach alias in the QWERTY row only");
    Serial.println("  ;             : test once in any row; experimental keys require > first");
    Serial.println("  v             : test alias in top and home rows only");
    Serial.println("  t             : same as v for measured Q/W/E/R; ignored for estimates");
    Serial.println("                  keep monitor focused; expected letter starts rapid retreat");
    Serial.println("  b             : test a measured key three times; cancel on failure");
    Serial.println("  &             : type H/O/L/A automatically; may activate axes on first move");
    Serial.println("  u             : retreat with selected base/shoulder unchanged");
    Serial.println("  *             : toggle the onboard LED (GP25); l also works in QWERTY");
    Serial.println("  Space / !     : disable all servo pulses (power remains on)");
    Serial.println("  s / S         : stop, except while receiving feedback in an S trial");
    Serial.println("  ?             : show help; h also works in QWERTY; no Enter required");
    Serial.println("INFO: ASDFGHJKL letters are ignored as commands in that row; use > and arrows");
    Serial.println("INFO: bottom row reserves ZXCVBNM and home letters; use /, ], > and ;");
    Serial.println("INFO: initial pulse range 1000..2000 us; calibrate before loaded operation");
    Serial.println("INFO: r/R does not move the arm; use u for the calibrated retreat");
    Serial.println("WARN: transfer uses elbow 180; supervise clearance, especially first activation");
    printSelectedCalibration();
}

/**
 * @brief Configura la Pico H con los tres canales sin pulsos.
 */
void setup() {
    Serial.begin(115200);
    pinMode(LED_BUILTIN, OUTPUT);
    digitalWrite(LED_BUILTIN, LOW);

    // A 1 MHz, cada paso equivale a 1 us: TOP=19999 produce un período de 20 ms.
    // PwmOut de esta versión de Mbed fija TOP=1000 y no alcanza 50 Hz a 133 MHz.
    const float clockDivider = static_cast<float>(clock_get_hz(clk_sys)) / PWM_TICK_HZ;
    if (clockDivider < 1.0f || clockDivider >= 256.0f) {
        // Conserva las señales como salidas bajas si cambia el reloj a uno no soportado.
        pinMode(PIN_BASE, OUTPUT);
        pinMode(PIN_HOMBRO, OUTPUT);
        pinMode(PIN_CODO, OUTPUT);
        digitalWrite(PIN_BASE, LOW);
        digitalWrite(PIN_HOMBRO, LOW);
        digitalWrite(PIN_CODO, LOW);
        return;
    }
    const int servoPins[] = {PIN_BASE, PIN_HOMBRO, PIN_CODO};
    for (int servoPin : servoPins) {
        const unsigned int slice = pwm_gpio_to_slice_num(servoPin);
        // Los dos canales compartidos se configuran mientras su bloque permanece detenido.
        pwm_set_enabled(slice, false);
        pwm_set_phase_correct(slice, false);
        pwm_set_clkdiv_mode(slice, PWM_DIV_FREE_RUNNING);
        pwm_set_output_polarity(slice, false, false);
        pwm_set_clkdiv(slice, clockDivider);
        pwm_set_wrap(slice, SERVO_PERIOD_US - 1);
        pwm_set_counter(slice, 0);
        pwm_set_gpio_level(servoPin, 0);
        gpio_set_function(servoPin, GPIO_FUNC_PWM);
    }
    pwmReady = true;
    detachAll();
    for (int servoPin : servoPins) {
        pwm_set_enabled(pwm_gpio_to_slice_num(servoPin), true);
    }
}

/**
 * @brief Atiende comandos y paro por USB serie sin esperar indefinidamente al monitor.
 */
void loop() {
    static bool serialConnected = false;

    if (checkEmergencyStop()) {
        return;
    }
    // La ayuda se imprime al abrir el monitor, para no perderla durante la enumeración USB.
    const bool connected = static_cast<bool>(Serial);
    if (connected && !serialConnected) {
        printHelp();
        Serial.print("INFO: selected axis ");
        Serial.println(activeAxis);
        printPositions();
        if (!pwmReady) {
            Serial.println("ERROR: unsupported PWM clock; servo outputs remain low");
        }
    }
    serialConnected = connected;
    if (!Serial.available()) {
        return;
    }

    const int character = Serial.read();
    // Interpreta ESC [ A/B/C/D; limita la espera y permite parar durante una secuencia incompleta.
    if (character == 0x1b) {
        const unsigned long startedAt = millis();
        while (Serial.available() < 2 && millis() - startedAt < ARROW_TIMEOUT_MS) {
            if (checkEmergencyStop()) {
                return;
            }
            delay(1);
        }
        if (Serial.available() >= 2 && Serial.read() == '[') {
            const int direction = Serial.read();
            if (direction == 'A' || direction == 'C') {
                jogActiveAxis(JOG_STEP);
            } else if (direction == 'B' || direction == 'D') {
                jogActiveAxis(-JOG_STEP);
            }
        }
        return;
    }

    // También atiende un paro que haya llegado después de la comprobación inicial del bucle.
    if (character == ' ' || character == 's' || character == 'S' || character == '!') {
        detachAll();
        Serial.println("INFO: keyboard stop; pulses disabled, servo power remains on");
    } else if (character == '&') {
        testHolaWord();
    } else if (selectedRow == BOTTOM_ROW_CALIBRATIONS &&
               (isRowLetter(character, BOTTOM_ROW_CALIBRATIONS, BOTTOM_ROW_CALIBRATION_COUNT) ||
                isRowLetter(character, HOME_ROW_CALIBRATIONS, HOME_ROW_CALIBRATION_COUNT))) {
        // Una V/N/M tardía no inicia ciclos ni cambia la selección; A/D/G tampoco mueven ejes.
        // El paro se atiende antes y los símbolos siguen disponibles para operar esta fila.
        return;
    } else if (character >= '1' && character <= '3') {
        activeAxis = character - '0';
        Serial.print("INFO: selected axis ");
        Serial.println(activeAxis);
    } else if (character >= '4' && character <= '9') {
        // La selección sola no mueve; g, t o b solicitan después el traslado explícito.
        selectedRow = KEY_CALIBRATIONS;
        selectedRowCount = KEY_CALIBRATION_COUNT;
        selectKeyByIndex(character - '4');
    } else if (character == '0') {
        selectedRow = KEY_CALIBRATIONS;
        selectedRowCount = KEY_CALIBRATION_COUNT;
        selectKeyByIndex(6);
    } else if (character == '/') {
        selectKeyboardRow(KeyboardRow::Bottom);
    } else if (character == '#' || character == 'z' || character == 'Z') {
        selectKeyboardRow(KeyboardRow::Home);
    } else if (character == '@' || character == 'x' || character == 'X') {
        selectKeyboardRow(KeyboardRow::Top);
    } else if (character == ']' || character == 'n' || character == 'N') {
        selectAdjacentKey(1);
    } else if (character == '[' || character == 'm' || character == 'M') {
        selectAdjacentKey(-1);
    } else if (selectedRow == HOME_ROW_CALIBRATIONS &&
               isRowLetter(character, HOME_ROW_CALIBRATIONS, HOME_ROW_CALIBRATION_COUNT)) {
        // Evita que una A/D tardía ajuste un servo o que G/H/L se interpreten como órdenes.
        // S fuera de un ciclo ya fue atendida como paro antes de llegar a esta rama.
        return;
    } else if (character == '-' || character == '+') {
        jogActiveAxis(character == '-' ? -FINE_STEP : FINE_STEP);
    } else if (character == 'd' || character == 'D') {
        // Las minúsculas desplazan rápido; Shift conserva el paso fino para calibrar.
        jogActiveAxis(character == 'd' ? JOG_STEP : FINE_STEP);
    } else if (character == 'a' || character == 'A') {
        jogActiveAxis(character == 'a' ? -JOG_STEP : -FINE_STEP);
    } else if (character == 'p' || character == 'P') {
        printPositions();
    } else if (character == ';' || character == 'v' || character == 'V') {
        (void)testSelectedKey();
    } else if (character == 't' || character == 'T') {
        // Una T vecina o tardía no puede iniciar otra prueba de una referencia estimada.
        if (!selectedKey->estimated) {
            (void)testSelectedKey();
        }
    } else if (character == '>' || character == 'g' || character == 'G') {
        if (!moveToSelectedApproach(true)) {
            Serial.println("WARN: approach cancelled; no key test started");
        }
    } else if (character == 'b' || character == 'B') {
        testSelectedKeyBatch();
    } else if (character == 'u' || character == 'U') {
        if (retreatFromSelectedKey()) {
            printPositions();
        }
    } else if (character == '*' || character == 'l' || character == 'L') {
        ledOn = !ledOn;
        digitalWrite(LED_BUILTIN, ledOn ? HIGH : LOW);
        Serial.println(ledOn ? "INFO: LED on" : "INFO: LED off");
    } else if (character == '?' || character == 'h' || character == 'H') {
        printHelp();
    }
    // r/R fuera de una prueba se ignora: una pulsación física no debe ordenar un retorno.
}
