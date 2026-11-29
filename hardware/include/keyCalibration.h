#ifndef KEY_CALIBRATION_H
#define KEY_CALIBRATION_H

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

// Calibraciones aportadas por el usuario con la punta y la base ya fijadas.
// La postura inferior registra la letra y limita el descenso. El demo puede retirarse antes
// cuando recibe la letra desde el monitor. Recalibrar si se mueve brazo, punta o teclado.
constexpr ArmPose Q_APPROACH_POSE = {160, 150, 180};
constexpr ArmPose Q_PRESS_POSE = {160, 150, 80};
constexpr ArmPose W_APPROACH_POSE = {145, 120, 180};
constexpr ArmPose W_PRESS_POSE = {145, 120, 60};
constexpr ArmPose E_APPROACH_POSE = {135, 110, 165};
constexpr ArmPose E_PRESS_POSE = {135, 110, 55};
constexpr ArmPose R_APPROACH_POSE = {120, 100, 165};
constexpr ArmPose R_PRESS_POSE = {120, 100, 45};

constexpr KeyCalibration Q_CALIBRATION = {'Q', Q_APPROACH_POSE, Q_PRESS_POSE, false};
constexpr KeyCalibration W_CALIBRATION = {'W', W_APPROACH_POSE, W_PRESS_POSE, false};
constexpr KeyCalibration E_CALIBRATION = {'E', E_APPROACH_POSE, E_PRESS_POSE, false};
constexpr KeyCalibration R_CALIBRATION = {'R', R_APPROACH_POSE, R_PRESS_POSE, false};

// Extrapolación lineal local de W/E/R hacia T, redondeada al grado más cercano.
// No es una medición: 165 de aproximación se conserva provisionalmente de E/R.
// El codo 38 limita esta prueba experimental; no acredita un límite mecánico seguro.
constexpr ArmPose T_APPROACH_POSE = {108, 90, 165};
constexpr ArmPose T_PRESS_POSE = {108, 90, 38};
constexpr KeyCalibration T_CALIBRATION = {'T', T_APPROACH_POSE, T_PRESS_POSE, true};

// T registró una letra en {108,90,54} y {108,90,65}; no son ángulos físicos medidos.
// Prolongar base/hombro desde T con los incrementos R->T (-12,-10) es una hipótesis local.
// Conservar inicialmente 165/38 para explorar el codo; no extrapolar el contacto hasta cero.
// Los resultados de T no validan ni el alcance ni los límites mecánicos de Y..P.
constexpr ArmPose Y_APPROACH_POSE = {96, 80, 165};
constexpr ArmPose Y_PRESS_POSE = {96, 80, 38};
// Aproximaciones U/I/O/P corregidas manualmente por el usuario; falta registrar el contacto.
// Mantener base/hombro de cada aproximación durante la búsqueda experimental hasta 38.
constexpr ArmPose U_APPROACH_POSE = {80, 85, 165};
constexpr ArmPose U_PRESS_POSE = {80, 85, 38};
constexpr ArmPose I_APPROACH_POSE = {65, 80, 165};
constexpr ArmPose I_PRESS_POSE = {65, 80, 38};
constexpr ArmPose O_APPROACH_POSE = {50, 80, 165};
constexpr ArmPose O_PRESS_POSE = {50, 80, 38};
constexpr ArmPose P_APPROACH_POSE = {35, 95, 165};
constexpr ArmPose P_PRESS_POSE = {35, 95, 38};
constexpr KeyCalibration Y_CALIBRATION = {'Y', Y_APPROACH_POSE, Y_PRESS_POSE, true};
constexpr KeyCalibration U_CALIBRATION = {'U', U_APPROACH_POSE, U_PRESS_POSE, true};
constexpr KeyCalibration I_CALIBRATION = {'I', I_APPROACH_POSE, I_PRESS_POSE, true};
constexpr KeyCalibration O_CALIBRATION = {'O', O_APPROACH_POSE, O_PRESS_POSE, true};
constexpr KeyCalibration P_CALIBRATION = {'P', P_APPROACH_POSE, P_PRESS_POSE, true};

// Orden QWERTY completo; seleccionar con números o n/m no mueve el brazo.
constexpr const KeyCalibration *KEY_CALIBRATIONS[] = {
    &Q_CALIBRATION, &W_CALIBRATION, &E_CALIBRATION, &R_CALIBRATION, &T_CALIBRATION,
    &Y_CALIBRATION, &U_CALIBRATION, &I_CALIBRATION, &O_CALIBRATION, &P_CALIBRATION
};
constexpr int KEY_CALIBRATION_COUNT = sizeof(KEY_CALIBRATIONS) / sizeof(KEY_CALIBRATIONS[0]);

// Aproximaciones A..L aportadas por el usuario, todas sin tocar la tecla.
// El contacto no fue enseñado: 38 sigue siendo un límite experimental de búsqueda.
constexpr KeyCalibration A_CALIBRATION = {'A', {165, 120, 180}, {165, 120, 38}, true};
constexpr KeyCalibration S_CALIBRATION = {'S', {150, 100, 180}, {150, 100, 38}, true};
constexpr KeyCalibration D_CALIBRATION = {'D', {140, 70, 180}, {140, 70, 38}, true};
constexpr KeyCalibration F_CALIBRATION = {'F', {125, 60, 180}, {125, 60, 38}, true};
constexpr KeyCalibration G_CALIBRATION = {'G', {110, 50, 180}, {110, 50, 38}, true};
constexpr KeyCalibration H_CALIBRATION = {'H', {90, 50, 180}, {90, 50, 38}, true};
constexpr KeyCalibration J_CALIBRATION = {'J', {70, 45, 180}, {70, 45, 38}, true};
constexpr KeyCalibration K_CALIBRATION = {'K', {50, 45, 180}, {50, 45, 38}, true};
constexpr KeyCalibration L_CALIBRATION = {'L', {40, 55, 180}, {40, 55, 38}, true};

constexpr const KeyCalibration *HOME_ROW_CALIBRATIONS[] = {
    &A_CALIBRATION, &S_CALIBRATION, &D_CALIBRATION, &F_CALIBRATION, &G_CALIBRATION,
    &H_CALIBRATION, &J_CALIBRATION, &K_CALIBRATION, &L_CALIBRATION
};
constexpr int HOME_ROW_CALIBRATION_COUNT =
    sizeof(HOME_ROW_CALIBRATIONS) / sizeof(HOME_ROW_CALIBRATIONS[0]);

// Fila inferior enseñada sin tocar; la profundidad de pulsación aún es experimental.
constexpr KeyCalibration Z_CALIBRATION = {'Z', {170, 80, 180}, {170, 80, 38}, true};
constexpr KeyCalibration X_CALIBRATION = {'X', {155, 60, 180}, {155, 60, 38}, true};
constexpr KeyCalibration C_CALIBRATION = {'C', {145, 50, 180}, {145, 50, 38}, true};
constexpr KeyCalibration V_CALIBRATION = {'V', {125, 35, 180}, {125, 35, 38}, true};
constexpr KeyCalibration B_CALIBRATION = {'B', {105, 30, 180}, {105, 30, 38}, true};
constexpr KeyCalibration N_CALIBRATION = {'N', {85, 30, 180}, {85, 30, 38}, true};
constexpr KeyCalibration M_CALIBRATION = {'M', {65, 20, 180}, {65, 20, 38}, true};
constexpr const KeyCalibration *BOTTOM_ROW_CALIBRATIONS[] = {
    &Z_CALIBRATION, &X_CALIBRATION, &C_CALIBRATION, &V_CALIBRATION,
    &B_CALIBRATION, &N_CALIBRATION, &M_CALIBRATION
};
constexpr int BOTTOM_ROW_CALIBRATION_COUNT =
    sizeof(BOTTOM_ROW_CALIBRATIONS) / sizeof(BOTTOM_ROW_CALIBRATIONS[0]);

#endif
