#ifndef TYPIST_ARM_CALIBRATION_H
#define TYPIST_ARM_CALIBRATION_H

// Referencias aportadas para el montaje del demo; son consignas, no medidas de posición.
#define TYPIST_ARM_BASE_PIN 18
#define TYPIST_ARM_SHOULDER_PIN 19
#define TYPIST_ARM_ELBOW_PIN 21
#define TYPIST_Q_BASE 160
#define TYPIST_Q_SHOULDER 150
#define TYPIST_Q_APPROACH_ELBOW 180
#define TYPIST_Q_PRESS_ELBOW 80
#define TYPIST_W_BASE 145
#define TYPIST_W_SHOULDER 120
#define TYPIST_W_APPROACH_ELBOW 180
#define TYPIST_W_PRESS_ELBOW 60
#define TYPIST_E_BASE 135
#define TYPIST_E_SHOULDER 110
#define TYPIST_E_APPROACH_ELBOW 165
#define TYPIST_E_PRESS_ELBOW 55
#define TYPIST_R_BASE 120
#define TYPIST_R_SHOULDER 100
#define TYPIST_R_APPROACH_ELBOW 165
#define TYPIST_R_PRESS_ELBOW 45
#define TYPIST_TRANSFER_ELBOW 180
// Espera máxima en el límite de descenso sin letra recibida; no modifica la consigna.
#define TYPIST_ARM_CONTACT_WAIT_MS 250

/** Referencia del demo; estimated conserva el origen experimental del contacto. */
typedef struct {
    unsigned char key;
    int base;
    int shoulder;
    int approachElbow;
    int pressElbow;
    unsigned char estimated;
} TypistKeyCalibration;

// Orden alfabético para compartir el mapa completo entre C y el demo C++.
// Q/W/E/R son referencias completas. Las restantes conservan las aproximaciones
// y los límites experimentales del demo, con los ajustes posteriores documentados,
// sin convertirlos en calibraciones medidas.
#ifdef __cplusplus
static constexpr TypistKeyCalibration TYPIST_KEY_CALIBRATIONS[] = {
#else
static const TypistKeyCalibration TYPIST_KEY_CALIBRATIONS[] = {
#endif
    {'A', 165, 120, 180, 38, 1},
    {'B', 105, 30, 180, 38, 1},
    {'C', 145, 50, 180, 38, 1},
    {'D', 140, 70, 180, 38, 1},
    {'E', TYPIST_E_BASE, TYPIST_E_SHOULDER, TYPIST_E_APPROACH_ELBOW, TYPIST_E_PRESS_ELBOW, 0},
    {'F', 125, 60, 180, 38, 1},
    {'G', 110, 50, 180, 38, 1},
    {'H', 90, 50, 180, 38, 1},
    {'I', 65, 80, 165, 38, 1},
    {'J', 70, 45, 180, 38, 1},
    {'K', 50, 45, 180, 38, 1},
    {'L', 40, 55, 180, 38, 1},
    {'M', 65, 20, 180, 38, 1},
    {'N', 85, 30, 180, 38, 1},
    {'O', 50, 80, 165, 38, 1},
    {'P', 35, 95, 165, 38, 1},
    {'Q', TYPIST_Q_BASE, TYPIST_Q_SHOULDER, TYPIST_Q_APPROACH_ELBOW, TYPIST_Q_PRESS_ELBOW, 0},
    {'R', TYPIST_R_BASE, TYPIST_R_SHOULDER, TYPIST_R_APPROACH_ELBOW, TYPIST_R_PRESS_ELBOW, 0},
    {'S', 150, 100, 180, 38, 1},
    {'T', 108, 90, 165, 38, 1},
    {'U', 75, 85, 165, 38, 1},
    {'V', 125, 35, 180, 38, 1},
    {'W', TYPIST_W_BASE, TYPIST_W_SHOULDER, TYPIST_W_APPROACH_ELBOW, TYPIST_W_PRESS_ELBOW, 0},
    {'X', 155, 60, 180, 38, 1},
    // Ajuste experimental hacia Y tras observar la punta entre T e Y; validar en el montaje.
    {'Y', 90, 80, 165, 38, 1},
    {'Z', 170, 80, 180, 38, 1}
};

/**
 * @brief Busca una de las 26 referencias compartidas con el demo.
 * @param key Letra ASCII mayúscula A..Z.
 * @return Referencia estática prestada, o NULL (cero) si no está soportada.
 */
static inline const TypistKeyCalibration *typistGetCalibration(unsigned char key) {
    if (key < 'A' || key > 'Z') {
        return 0;
    }
    return &TYPIST_KEY_CALIBRATIONS[key - 'A'];
}

#endif
