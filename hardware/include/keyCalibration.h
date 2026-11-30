#ifndef KEY_CALIBRATION_H
#define KEY_CALIBRATION_H

#include "../../include/typistArmCalibration.h"

/** Consignas del demo, en orden base/hombro/codo; no son ángulos medidos por sensores. */
struct ArmPose {
    int base;
    int shoulder;
    int elbow;
};

/** Letra y referencias de aproximación y pulsación, con su origen explícito. */
struct KeyCalibration {
    char key;
    ArmPose approach;
    ArmPose press;
    bool estimated;
};

/**
 * @brief Adapta una referencia compartida al formato del demo sin cambiar sus consignas.
 * @param reference Entrada de la tabla A..Z.
 * @return Letra, aproximación, límite de descenso y marca experimental originales.
 */
static constexpr KeyCalibration calibrationFromReference(const TypistKeyCalibration &reference) {
    return {static_cast<char>(reference.key),
        {reference.base, reference.shoulder, reference.approachElbow},
        {reference.base, reference.shoulder, reference.pressElbow}, reference.estimated != 0};
}

// Las posiciones se conservan en include/typistArmCalibration.h para C y C++.
// Q/W/E/R tienen referencias completas; las otras letras siguen siendo experimentales.
// El README del demo conserva la procedencia y las observaciones de cada fila.
constexpr KeyCalibration Q_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['Q' - 'A']);
constexpr KeyCalibration W_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['W' - 'A']);
constexpr KeyCalibration E_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['E' - 'A']);
constexpr KeyCalibration R_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['R' - 'A']);
constexpr KeyCalibration T_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['T' - 'A']);
constexpr KeyCalibration Y_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['Y' - 'A']);
constexpr KeyCalibration U_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['U' - 'A']);
constexpr KeyCalibration I_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['I' - 'A']);
constexpr KeyCalibration O_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['O' - 'A']);
constexpr KeyCalibration P_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['P' - 'A']);
constexpr KeyCalibration A_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['A' - 'A']);
constexpr KeyCalibration S_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['S' - 'A']);
constexpr KeyCalibration D_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['D' - 'A']);
constexpr KeyCalibration F_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['F' - 'A']);
constexpr KeyCalibration G_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['G' - 'A']);
constexpr KeyCalibration H_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['H' - 'A']);
constexpr KeyCalibration J_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['J' - 'A']);
constexpr KeyCalibration K_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['K' - 'A']);
constexpr KeyCalibration L_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['L' - 'A']);
constexpr KeyCalibration Z_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['Z' - 'A']);
constexpr KeyCalibration X_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['X' - 'A']);
constexpr KeyCalibration C_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['C' - 'A']);
constexpr KeyCalibration V_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['V' - 'A']);
constexpr KeyCalibration B_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['B' - 'A']);
constexpr KeyCalibration N_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['N' - 'A']);
constexpr KeyCalibration M_CALIBRATION =
    calibrationFromReference(TYPIST_KEY_CALIBRATIONS['M' - 'A']);

// Conserva los nombres de posturas públicos de la fila superior.
constexpr ArmPose Q_APPROACH_POSE = Q_CALIBRATION.approach;
constexpr ArmPose Q_PRESS_POSE = Q_CALIBRATION.press;
constexpr ArmPose W_APPROACH_POSE = W_CALIBRATION.approach;
constexpr ArmPose W_PRESS_POSE = W_CALIBRATION.press;
constexpr ArmPose E_APPROACH_POSE = E_CALIBRATION.approach;
constexpr ArmPose E_PRESS_POSE = E_CALIBRATION.press;
constexpr ArmPose R_APPROACH_POSE = R_CALIBRATION.approach;
constexpr ArmPose R_PRESS_POSE = R_CALIBRATION.press;
constexpr ArmPose T_APPROACH_POSE = T_CALIBRATION.approach;
constexpr ArmPose T_PRESS_POSE = T_CALIBRATION.press;
constexpr ArmPose Y_APPROACH_POSE = Y_CALIBRATION.approach;
constexpr ArmPose Y_PRESS_POSE = Y_CALIBRATION.press;
constexpr ArmPose U_APPROACH_POSE = U_CALIBRATION.approach;
constexpr ArmPose U_PRESS_POSE = U_CALIBRATION.press;
constexpr ArmPose I_APPROACH_POSE = I_CALIBRATION.approach;
constexpr ArmPose I_PRESS_POSE = I_CALIBRATION.press;
constexpr ArmPose O_APPROACH_POSE = O_CALIBRATION.approach;
constexpr ArmPose O_PRESS_POSE = O_CALIBRATION.press;
constexpr ArmPose P_APPROACH_POSE = P_CALIBRATION.approach;
constexpr ArmPose P_PRESS_POSE = P_CALIBRATION.press;

// Orden QWERTY completo; seleccionar con números o n/m no mueve el brazo.
constexpr const KeyCalibration *KEY_CALIBRATIONS[] = {
    &Q_CALIBRATION, &W_CALIBRATION, &E_CALIBRATION, &R_CALIBRATION, &T_CALIBRATION,
    &Y_CALIBRATION, &U_CALIBRATION, &I_CALIBRATION, &O_CALIBRATION, &P_CALIBRATION
};
constexpr int KEY_CALIBRATION_COUNT = sizeof(KEY_CALIBRATIONS) / sizeof(KEY_CALIBRATIONS[0]);

// Aproximaciones A..L aportadas por el usuario, todas sin tocar la tecla.
// El contacto no fue enseñado: 38 sigue siendo un límite experimental de búsqueda.

constexpr const KeyCalibration *HOME_ROW_CALIBRATIONS[] = {
    &A_CALIBRATION, &S_CALIBRATION, &D_CALIBRATION, &F_CALIBRATION, &G_CALIBRATION,
    &H_CALIBRATION, &J_CALIBRATION, &K_CALIBRATION, &L_CALIBRATION
};
constexpr int HOME_ROW_CALIBRATION_COUNT =
    sizeof(HOME_ROW_CALIBRATIONS) / sizeof(HOME_ROW_CALIBRATIONS[0]);

// Fila inferior enseñada sin tocar; la profundidad de pulsación aún es experimental.
constexpr const KeyCalibration *BOTTOM_ROW_CALIBRATIONS[] = {
    &Z_CALIBRATION, &X_CALIBRATION, &C_CALIBRATION, &V_CALIBRATION,
    &B_CALIBRATION, &N_CALIBRATION, &M_CALIBRATION
};
constexpr int BOTTOM_ROW_CALIBRATION_COUNT =
    sizeof(BOTTOM_ROW_CALIBRATIONS) / sizeof(BOTTOM_ROW_CALIBRATIONS[0]);

#endif
