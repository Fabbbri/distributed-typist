# Pulsaciones individuales A–Z mediante USB propio

La versión 2 conecta pruebas de las **26 letras A–Z** a través de la biblioteca estática, el módulo
propio del kernel y el firmware en C. Mantiene la pulsación directa del teclado.
La escritura de palabras, la representación del conteo y la integración MPI quedan
para una etapa posterior. El demo Arduino se conserva como referencia independiente.

## 1. Componentes

- `include/typistUsbProtocol.h`: estado y órdenes v2 de 16 bytes.
- `include/typistArmCalibration.h`: pines y las 26 referencias compartidas con el demo.
- `driver/typist_usb.c`: transporte EP0 de estado y órdenes, validación y desconexión.
- `library/armDevice.c`: `armApproachKey`, `armPressKey`, `armReportFeedback` y `armStop`;
  conserva `armApproachQ`, `armPressQ` y `armReportKey` como accesos específicos de Q.
- `firmware/pico/armControl.c`: máquina de estados cooperativa comprobable sin GPIO.
- `firmware/pico/main.c`: USB y PWM.
- `tools/armKey.c`: prueba interactiva con confirmación desde el teclado físico.

Los pines son GP18/GP19/GP21 para base/hombro/codo. El diseño no requiere pulsador externo.
Las referencias conservan los valores del demo, sin introducir extrapolaciones.
La tabla completa está en `include/typistArmCalibration.h`. Q/W/E/R conservan
sus referencias completas; las otras 22 letras mantienen su marca `estimated`
y sus valores experimentales originales. Como referencia:

| Tecla | Base | Hombro | Codo de aproximación | Límite de descenso |
| --- | --- | --- | --- | --- |
| Q | 160 | 150 | 180 | 80 |
| W | 145 | 120 | 180 | 60 |
| E | 135 | 110 | 165 | 55 |
| R | 120 | 100 | 165 | 45 |

Son consignas heredadas del montaje; no son posiciones medidas por sensores.
El PWM conserva 50 Hz y pulsos de 1000 a 2000 microsegundos.

## 2. Compilación y pruebas nativas

```sh
make hardware-library test-hardware
make test-arm-terminal
make driver CC=x86_64-linux-gnu-gcc-13

make firmware PICO_SDK_PATH="$PWD/build/pico-sdk" \
    USB_VID=0xcafe USB_PID=0x4000 USB_POWER_MA=100 \
    FIRMWARE_BUILD=build/usb-alphabet \
    FIRMWARE_CMAKE_FLAGS='-DPICO_NO_PICOTOOL=1 -DPICO_TOOLCHAIN_PATH=/home/fabbbri/.platformio/packages/toolchain-gccarmnoneeabi -DCMAKE_EXPORT_COMPILE_COMMANDS=ON'

/home/fabbbri/.platformio/packages/tool-rp2040tools/elf2uf2 \
    build/usb-alphabet/typist_pico.elf build/usb-alphabet/typist_pico.uf2
```

Las rutas de las herramientas Arm y `elf2uf2` corresponden a esta computadora.
La preparación del SDK está en [usb-bringup.md](usb-bringup.md). Los parámetros USB
siguen siendo los de la prueba local, sin identidad definitiva ni medición del consumo.

`test-hardware` cubre la ABI, errores de biblioteca, espera de habilitación, límites
de consignas, respuestas correctas, equivocadas, repetidas y ausentes, órdenes
duplicadas, paro, pérdida del host y desbordamiento del reloj. `test-arm-terminal`
usa pseudo terminales, la biblioteca y el controlador lógico reales con un ioctl de
prueba; comprueba la sesión, Ctrl+C, restauración de terminal, rechazo de entrada
redirigida y ausencia de órdenes cuando ya existe otra prueba. No simula servos ni
acredita una pulsación física.

## 3. Actualización y prueba física

La versión 2 cambió la longitud y versión de la ABI frente a v1. La ampliación
Q/W/E/R añadió la capacidad `0x08`, y A–Z añade `0x10`: el total actual es `0x1f`
frente a `0x0f` de Q/W/E/R y `0x07` de Q. Las tramas siguen siendo de 16 bytes.
**Actualizar módulo, biblioteca y firmware juntos**;
una mezcla incompatible debe fallar en vez de aceptar órdenes incorrectas.

Con los servos apagados, poner la Pico en BOOTSEL y cargar el módulo recompilado:

```sh
sudo rmmod typist_usb
sudo insmod driver/typist_usb.ko vendorId=0xcafe productId=0x4000
```

Verificar que `RPI-RP2` corresponde a la Pico y copiar `build/usb-alphabet/typist_pico.uf2`
a esa unidad. Después comprobar el nodo real con `ls /dev/typist*`; en esta prueba
es `/dev/typist3`, pero el número depende del equipo.

```sh
sudo ./bin/armStatus /dev/typist3
sudo ./bin/armKey /dev/typist3 Q
```

La consulta inicial esperada indica `protocol=2 state=2 capabilities=0x1f error=0`.
La herramienta acepta cualquier letra A–Z como último argumento, también en minúscula.
El firmware arranca sin pulsos y no mueve el brazo por abrir o consultar el dispositivo.
Para el ensayo con motores, conservar el montaje calibrado, encender su fuente
externa y mantener enfocada la terminal que ejecuta `armKey`:

1. Enter autoriza la aproximación de la tecla elegida. El codo sube primero a 180;
   se espera antes de habilitar
   hombro y base, que se desplazan por separado. La habilitación inicial usa consignas
   conocidas, sin medir la posición real de las articulaciones. Después del traslado,
   el codo llega a la aproximación propia de la letra, según la tabla compartida.
   Para Q, la base llega primero a 160 y el hombro se mueve al final hasta 150,
   manteniendo el codo a 180 durante todo el traslado.
2. Esperar `inspect <tecla> approach` y observar que la punta está sobre esa tecla sin contacto.
   Un segundo Enter autoriza el descenso. Si la aproximación no coincide, cancelar.
3. No escribir la letra esperada manualmente. La letra que pulse el brazo entra por el teclado real,
   la herramienta la entrega a la biblioteca y el firmware inicia la retirada.
4. Tras la retirada se vigilan otros caracteres durante 500 ms. Solo una letra esperada, sin
   errores, produce `PASS`. Una letra equivocada, repetición o falta de tecla produce error.

Espacio, `!`, Esc y Ctrl+C cancelan. El paro elimina pulsos,
pero no corta la alimentación de los servos ni ordena una retirada. La herramienta
solicita paro al terminar su propia prueba, también después de éxito. El límite de
sesión es 60 segundos. Si dejan de llegar consultas durante 1500 ms, el firmware
deshabilita señales; la desconexión o suspensión USB también solicitan paro.
No hay recuperación ni reintento de movimientos automáticos después de un paro.

## 4. Contrato y defensa

EP0 usa `GET_STATUS` (`bmRequestType=0xc1`, `bRequest=1`) y `COMMAND`
(`bmRequestType=0x41`, `bRequest=2`), con `wValue=2`, interfaz 0 y longitud 16.
Las órdenes contienen firma `TPC2`, versión, operación, tecla, carácter, ID little
endian de 32 bits y terminador `END2`. La recepción OUT se pone a cero antes de
transferir; un paquete corto sin el terminador se rechaza. Una orden aceptada
programa trabajo cooperativo; el ACK USB no significa movimiento terminado.

`APPROACH` crea una prueba con ID no nulo y tecla A–Z; `PRESS` y FEEDBACK exigen
el mismo ID y tecla. PRESS requiere READY. Repetir APPROACH o PRESS con el mismo ID
y tecla no inicia otra acción, incluso tras paro; cambiar la tecla con ese ID se rechaza.
Una nueva prueba exige otro ID. Esta protección cubre la última prueba durante la
ejecución actual del firmware; no se conserva en flash. FEEDBACK no se reintenta:
cada entrega cuenta un evento. STOP es incondicional y usa ID cero. Los rechazos
del firmware se comunican mediante STALL (`EPIPE` en Linux).

| Estado | Valor | Significado |
| --- | --- | --- |
| IDLE | 2 | Sin prueba y sin pulsos al arrancar |
| APPROACHING | 3 | Recorrido hasta la tecla elegida |
| READY | 4 | Aproximación terminada; espera autorización |
| PRESSING | 5 | Descenso o espera breve en el límite |
| RETREATING | 6 | Retirada hacia la aproximación |
| VERIFYING | 7 | Ventana de liberación y detección de repeticiones |
| DONE | 8 | Una letra esperada confirmada, retirada y ventana completadas |
| STOPPED | 9 | Señales deshabilitadas |
| ERROR | 10 | Prueba fallida tras retirada |

Errores: 0 ninguno, 1 tecla ausente, 2 tecla equivocada, 3 repetición, 4 reservado,
5 ausencia del host, 6 pérdida/suspensión USB, 7 reloj PWM incompatible.

## 5. Evidencia del 28/11/2026

En la primera etapa, limitada a Q, pasaron las pruebas nativas, los siete casos de pseudo terminal y AddressSanitizer/UBSan
de biblioteca y controlador. Se deshabilitó LeakSanitizer porque no funciona bajo
el mecanismo de inspección de procesos del entorno. Compilaron el módulo Linux,
el firmware Pico SDK y el demo Arduino con las referencias compartidas; las
advertencias del demo proceden de sus dependencias.

Se validó el UF2 RP2040 de 88 bloques y se grabó en la placa. SHA-256:
`68312397f6a55e578ab249f0130ca886024b7523572a08fa4ac754abe5479444`.
El módulo v2 creó `/dev/typist3` y el usuario comunicó la consulta física:

```text
INFO: Pico H protocol=2 state=2 capabilities=0x07 error=0 id=0 key=- feedback=0 unexpected=-
```

El usuario ejecutó `armKey /dev/typist3 Q` con el montaje confirmado en su posición
de calibración y comunicó una prueba exitosa con ID 6:

```text
INFO: Q trial id=6 state=3 feedback=0 error=0
INFO: Q trial id=6 state=4 feedback=0 error=0
INFO: Q trial id=6 state=5 feedback=0 error=0
INFO: Q trial id=6 state=6 feedback=1 error=0
INFO: Q trial id=6 state=7 feedback=1 error=0
INFO: Q trial id=6 state=8 feedback=1 error=0
PASS: one physical Q received; retreat and release window complete
```

La prueba confirma aproximación, descenso, recepción de una Q, retirada y ventana
de liberación sin repeticiones ni errores mediante biblioteca, driver propio y USB.
No mide ángulos físicos ni valida otras teclas. La cancelación con Ctrl+C en READY
se comprobó después, como se registra en la sección 6. Las pruebas físicas de
pérdida del host y desconexión durante movimiento siguen pendientes; esos casos
solo cuentan por ahora con comprobaciones de software.

## 6. Comprobación de cancelación y paro en la placa

Realizar este ensayo sin iniciar el descenso: tras el primer Enter, esperar
`inspect Q approach` y no pulsar Enter otra vez.

```sh
sudo ./bin/armKey /dev/typist3 Q
# En READY, pulsar Ctrl+C en la terminal de armKey.
sudo ./bin/armStatus /dev/typist3
```

La cancelación debe terminar el programa, restaurar la terminal y dejar estado 9
(STOPPED), sin Q recibida. `armKey` devuelve un código de salida de fallo al cancelar;
eso es el resultado previsto de este ensayo, no una pulsación fallida. Registrar
también la observación del brazo y cualquier error al solicitar paro.

El usuario comunicó una nueva aproximación con ID 7, estados 3 y 4 y ninguna tecla
recibida. Tras la cancelación solicitada con Ctrl+C, el programa terminó con
`WARN: Q trial cancelled or timed out` y la consulta real devolvió:

```text
INFO: Pico H protocol=2 state=9 capabilities=0x07 error=0 id=7 key=Q feedback=0 unexpected=-
```

Quedó comprobada la cancelación de esa prueba en READY sin iniciar el descenso.
El intento anterior conservaba ID 6 y su contador de una tecla; no se utiliza
como evidencia de cancelación de una aproximación nueva.

Este ensayo verifica la cancelación estando sobre la tecla sin contacto.
La interrupción de una trayectoria activa y la pérdida del host requieren ensayos
separados; no darlos por comprobados únicamente por el estado STOPPED en READY.

Por indicación del usuario, no se instala ni se requiere pulsador externo. Se eliminó
la configuración y lectura de GP0 del firmware y del demo. Se conservan el paro por
teclado, la orden STOP y la supervisión de comunicación. El código de error 4 queda
reservado para no renumerar los errores del protocolo v2. Este cambio de fuentes
requiere una nueva carga de firmware para aplicarse a la placa.

Después de retirarlo pasaron `make hardware-library test-hardware test-arm-terminal`
y las compilaciones del firmware Pico SDK y del demo Arduino. El UF2 preparado en
`build/usb-q/typist_pico.uf2` tiene SHA-256
`3f876cf0d5896bbdb985d0ee608cc34d61219487c14c38bf588ee0bf7f40a562`.
Esta nueva imagen todavía no se ha cargado; la evidencia de Q y Ctrl+C anterior
corresponde al firmware utilizado en esos ensayos.

## 7. Ampliación Q/W/E/R

Se generalizaron la biblioteca, el driver, el firmware y `armKey` para seleccionar
una de las cuatro referencias completas. No se requiere pulsador externo. Las
pruebas del controlador verifican las cuatro letras, el rechazo de ID/tecla cruzados,
los límites de descenso propios y el traslado desde E a R elevando primero el codo
y esperando antes de mover base/hombro. No se modificaron las calibraciones.

Pasaron `make hardware-library test-hardware test-arm-terminal`: siete casos de Q
y tres casos adicionales de terminal para W/E/R, con eventos simulados del teclado.
Pasaron ASan/UBSan de controlador y biblioteca sin LeakSanitizer. Compilaron el
módulo Linux, el firmware RP2040 y el demo Arduino con las referencias compartidas.

Se validó el UF2 de 88 bloques en `build/usb-qwer/typist_pico.uf2`, SHA-256
`f7e6066384c27acd9fdee22ea539b0d01cb7889bac5f580311e10c02e1dcf5aa`.
El usuario recargó el módulo, se verificó su revisión cargada, se grabó ese UF2 en
la Pico identificada en BOOTSEL y se comprobó la enumeración `cafe:4000` con
`Driver=typist_usb` y `/dev/typist3`.

El usuario comunicó una prueba W con su aproximación `{145,120,180}` e ID 1:

```text
INFO: W trial id=1 state=3 feedback=0 error=0
INFO: W trial id=1 state=4 feedback=0 error=0
INFO: W trial id=1 state=5 feedback=0 error=0
INFO: W trial id=1 state=6 feedback=1 error=0
INFO: W trial id=1 state=7 feedback=1 error=0
INFO: W trial id=1 state=8 feedback=1 error=0
PASS: one physical W received; retreat and release window complete
```

Quedó comprobada la prueba individual W. Después el usuario comunicó los ensayos E y R:

| Tecla | ID | Aproximación | Estados observados | Teclas recibidas | Error final |
| --- | --- | --- | --- | --- | --- |
| W | 1 | 145 / 120 / 180 | 3 → 4 → 5 → 6 → 7 → 8 | 1 | 0 |
| E | 2 | 135 / 110 / 165 | 3 → 4 → 5 → 6 → 7 → 8 | 1 | 0 |
| R | 3 | 120 / 100 / 165 | 3 → 4 → 5 → 6 → 7 → 8 | 1 | 0 |

Las salidas E y R finalizaron respectivamente con:

```text
PASS: one physical E received; retreat and release window complete
PASS: one physical R received; retreat and release window complete
```

Se validaron las tres pulsaciones individuales añadidas. La evidencia física Q y
Ctrl+C corresponde a la etapa anterior, con las mismas referencias Q. Las pruebas
W/E/R se ejecutaron en invocaciones separadas de `armKey`, con inspección y
autorización por tecla; todavía no acreditan una secuencia automática ni el envío
del resultado MPI al brazo.

## 8. Copia del mapa completo del demo

Por solicitud del usuario se incorporaron directamente las 26 letras ya mapeadas;
no se añadió la secuencia QWER. El demo y el firmware USB utilizan ahora la misma
tabla en `include/typistArmCalibration.h`. Se compararon las 26 entradas antes y
después de la migración: letra, tres consignas de aproximación, tres de pulsación
y marca experimental coinciden exactamente. No se añadieron espacios, números ni Ñ.

El controlador y la biblioteca pasan las pruebas de A–Z, incluidos límites de
descenso, realimentación, traslado con codo elevado y rechazo de teclas inválidas.
Pasaron ASan/UBSan sin LeakSanitizer. Se compilaron el módulo Linux, el firmware C
y el demo Arduino. Las pruebas de terminal cubren siete casos de Q y pulsaciones
correctas de W/E/R/A/Z con eventos simulados, sin acreditar nuevas pruebas físicas.

El UF2 RP2040 preparado tiene 90 bloques en `build/usb-alphabet/typist_pico.uf2`:
SHA-256 `93659a58081bcb3cd7b3be2a4c37ca0da151000ecaeebc3f134be2864f743494`.
Después de las instrucciones de copia del UF2, el usuario comunicó que recargó
el módulo, apareció `/dev/typist3` y obtuvo esta consulta desde `armStatus`:

```text
INFO: Pico H protocol=2 state=2 capabilities=0x1f error=0 id=0 key=- feedback=0 unexpected=-
```

Queda confirmada la comunicación de la versión A–Z en la placa mediante biblioteca
y driver propio, en IDLE y sin errores. Esta consulta no mueve los servos ni
acredita pulsaciones físicas adicionales a Q/W/E/R.

## 9. Aproximación a Q con hombro al final

El usuario informó que adelantar el hombro antes de orientar la base puede provocar
un choque al ir a Q. Se cambió ese recorrido en el firmware USB y el demo:
codo a 180, espera de 600 ms, base a 160, hombro a 150 y asentamiento final.
Si un eje está deshabilitado, se habilita solo al llegar su turno, conservando la
espera de 600 ms antes de desplazarlo. Las posiciones y el descenso de Q no cambian.
El descenso del codo sigue requiriendo la orden PRESS después de READY.

Las pruebas nativas verifican el hombro al final desde el arranque y tras cada
letra A–Z, incluida la espera del codo y la habilitación diferida del hombro.
Pasaron ASan/UBSan, los doce casos de pseudo terminal y las compilaciones del
firmware C y del demo Arduino.
El nuevo UF2 en `build/usb-alphabet/typist_pico.uf2` tiene SHA-256
`8c223afff75943e086b0de21bd35b4ef194793bf2f68fdaeb7159d066a2549df`.
El protocolo sigue siendo v2 con capacidades `0x1f`; el driver no requiere recarga
por este cambio. Está pendiente cargar esta revisión y comprobar el recorrido físico.
La consulta y las pulsaciones registradas arriba corresponden a las revisiones anteriores.

## 10. Incidencia durante una pulsación H

Después del cambio de orden para Q, el usuario informó movimientos extraños al
dar el segundo Enter en `armKey /dev/typist3 h`. La salida de H (ID 9) mostró
APPROACHING, READY, PRESSING, RETREATING y VERIFYING con una letra, y terminó en
ERROR con `feedback=2 error=3 unexpected=-`. Queda registrada una repetición de H;
no se considera una prueba exitosa ni demuestra por sí sola la causa mecánica.

La revisión del controlador mantiene base/hombro constantes durante PRESS y
RETREAT; el codo desciende y vuelve a la aproximación tras la primera letra.
El orden especial incorporado para Q no se aplica a H. `armKey` solicita STOP
al terminar con error: se suprimen los pulsos y no se mantiene activamente la
postura. Falta identificar qué eje se movió y en qué instante para distinguir
descenso, retirada, repetición del teclado y pérdida de postura tras STOP.
El usuario precisó que es el codo el que hace varios movimientos arriba/abajo
mientras la prueba sigue ejecutándose, y que H funcionaba antes en el demo con
la misma fuente y montaje. Por tanto, la pérdida de sujeción tras STOP no explica
el vaivén observado durante la ejecución. Después precisó que empieza antes
de tocar H, durante el descenso. No se ha identificado aún su causa física o de firmware.

Se añadieron mensajes a `armKey` para distinguir descenso, retirada, cada carácter
entregado (tiempo desde el inicio y último estado consultado) y supresión final de
pulsos. Son observaciones del host, no mediciones de ángulos ni una captura del PWM.
La herramienta está recompilada; este registro no necesita recargar firmware.
Pasaron los 14 casos de pseudo terminal, incluidos H correcta y H repetida.
Una prueba nativa adicional simula H a consigna 50 y otra H en VERIFYING: exige
descenso monótono, retirada monótona, base/hombro constantes y ERROR por repetición
sin segundo descenso. Pasaron las pruebas de controlador y biblioteca.

No se modificaron velocidades, calibraciones ni el rechazo de repeticiones
basándose únicamente en este registro. Se indicó apagar la fuente de servos y cancelar.

### Revisión de actualización del PWM

Se identificó una diferencia con el demo: `applyServoSignals` reescribía los tres
comparadores en cada vuelta del bucle USB, incluso sin cambios de consigna. Se
ajustó para escribir únicamente cuando cambia el pulso de un eje, como el demo.
El PWM hardware mantiene los pulsos entre escrituras, según la
[documentación oficial del SDK](https://www.raspberrypi.com/documentation/pico-sdk/hardware.html#hardware_pwm).
Se conserva la salida cero al detenerse y la reactivación explícita. Las posiciones,
frecuencias, anchos de pulso y tiempos de movimiento permanecen iguales.

Este cambio aísla una diferencia entre las implementaciones; no demuestra que las
reescrituras fueran la causa del vaivén. Compiló el firmware y pasó una comprobación
nativa de la función real de salida con el registro PWM sustituido por un contador:
consignas estables no generan escrituras adicionales, mover codo no escribe otros
ejes, STOP envía cero y se permite reactivar. También pasó ASan/UBSan de esa prueba.
No es una medida de la señal eléctrica ni del movimiento físico.

El UF2 actualizado en `build/usb-alphabet/typist_pico.uf2` tiene SHA-256
`0cc8d47274d2c19b6f74972105d27ab088ab6f631807a5e0fe124bcc45642b66`.
Después de las instrucciones de carga y ensayo H, el usuario confirmó:
«funcion bien ahora si». Se registra que H vuelve a funcionar correctamente
según su observación con esta revisión. No aportó una nueva salida de terminal,
por lo que no se atribuyen ID, contadores ni un PASS textual adicionales.
La mejoría tras el ajuste no constituye una medición eléctrica que demuestre
por sí sola el mecanismo del fallo. No acredita nuevas pruebas de otras letras.
El driver y la ABI no cambian. Los nuevos mensajes del host ya están compilados
en `bin/armKey`.

## 11. Corrección experimental de la aproximación a Y — 30/11/2026

Durante la escritura del conteo, el usuario informó que la punta quedaba entre T
e Y y no pulsaba Y correctamente. Se preparó un ajuste de la base de Y de 96° a
90° en la tabla compartida `include/typistArmCalibration.h`. Sigue el sentido de
base decreciente de T hacia Y/U; la magnitud de 6° es una primera corrección
experimental, pendiente de observación física. Hombro 80°, codo de aproximación
165° y límite de descenso 38° se conservan.

El cambio se aplica al firmware USB y al demo porque ambos consumen la misma
tabla. Recompilar el host no cambia la referencia que ejecuta la Pico: se debe
compilar y cargar el firmware actualizado. No cambia la ABI ni requiere recargar
el módulo Linux. Después de la carga, probar `armKey /dev/typistN Y`: primer Enter
para aproximar, inspección sin contacto y segundo Enter solo si coincide con Y.
Cancelar si la punta sigue desviada. Esta modificación no acredita una nueva
pulsación física ni una calibración medida.

Pasaron `make hardware-library test-hardware` y la compilación del firmware con
Pico SDK 2.3.1, TinyUSB fijado por ese SDK y Arm GCC 16.1.0 disponible en este
equipo. La construcción queda separada en `build/pico-y`; no reutiliza la caché
antigua de `build/pico` cuyas herramientas temporales ya no existen.

```sh
make firmware CMAKE=/home/jian/.platformio/packages/tool-cmake/bin/cmake \
    PICO_SDK_PATH="$PWD/build/pico-sdk" \
    USB_VID=0xcafe USB_PID=0x4000 USB_POWER_MA=100 \
    FIRMWARE_BUILD=build/pico-y \
    FIRMWARE_CMAKE_FLAGS='-DPICO_NO_PICOTOOL=1 -DPICO_TOOLCHAIN_PATH=/home/jian/.platformio/packages/toolchain-rp2040-earlephilhower/bin'

/home/jian/.platformio/packages/tool-picotool-rp2040-earlephilhower/picotool \
    uf2 convert build/pico-y/typist_pico.elf build/pico-y/typist_pico.uf2 \
    --family 0xe48bff56 --platform rp2040
```

Se verificó en el binario compilado la entrada Y `{90,80,165}`, límite 38 y marca
experimental. Se validaron la familia RP2040 y las direcciones del UF2 dentro de
la flash de 2 MiB. SHA-256 de `build/pico-y/typist_pico.uf2`:
`cb69c515c44e61ddebc53288f7b648fbdc0347bf70babc5d6bae795a0b4b96f6`.
Este artefacto está preparado; su carga y la comprobación física de Y siguen
pendientes.

## 12. Espera adicional en el límite de pulsación — 30/11/2026

El usuario informó pulsaciones que a veces no alcanzaban a registrar una tecla y
solicitó probar un contacto más prolongado. La espera sin realimentación al llegar
al límite inferior pasa de 80 a 250 ms. `TYPIST_ARM_CONTACT_WAIT_MS`, en la cabecera
compartida de calibración, fija ese margen tanto para el firmware USB como para
el demo. La consigna se mantiene durante la espera; no aumenta la profundidad,
la velocidad, el ancho de los pulsos ni el par nominal del servo.

La primera letra recibida, correcta o incorrecta, sigue iniciando la retirada
inmediatamente. No se mantiene una tecla que ya produjo un evento, para reducir
repeticiones. Si no llega ninguna letra en 250 ms, se retira y comunica el error
de tecla ausente. STOP y la supervisión del host conservan su prioridad; la espera
es cooperativa y no bloquea la atención USB.

Pasaron las pruebas nativas, ASan/UBSan del controlador sin LeakSanitizer y las
pruebas de terminal de Q correcta y ausente, con teclado e ioctl simulados. Las
pruebas nuevas verifican una respuesta demorada 200 ms, la espera completa sin
letra, posiciones constantes en el límite y cancelación durante esa espera. La
eficacia mecánica está pendiente de ensayo físico; este cambio no acredita que
el origen del fallo sea temporal.

Se compiló con las mismas herramientas de la sección 11, sustituyendo el
directorio de construcción por `FIRMWARE_BUILD=build/pico-hold`. Conversión a UF2:

```sh
/home/jian/.platformio/packages/tool-picotool-rp2040-earlephilhower/picotool \
    uf2 convert build/pico-hold/typist_pico.elf build/pico-hold/typist_pico.uf2 \
    --family 0xe48bff56 --platform rp2040
```

Se comprobó el plazo de 250 ms en el controlador compilado, la referencia Y
`{90,80,165}` de la sección 11 y los 90 bloques UF2 para RP2040 dentro de la flash
de 2 MiB. SHA-256 de `build/pico-hold/typist_pico.uf2`:
`0f52831ffbde19acb340d171700546c10c44cff504191211e8bd8b5731e05145`.
La imagen está preparada y todavía no se ha cargado. Para el ensayo, detener el
servidor, apagar la fuente de servos, cargar este UF2 por BOOTSEL y comprobar el
nodo real antes de volver a usar `armKey` o la integración MPI.

## 13. Ajuste propuesto de U por el usuario — 30/11/2026

El usuario informó que U quedaba entre Y, U y 7 y cambió su base de 80° a 75°.
Se conservó ese valor en la tabla compartida, con hombro 85°, codo de aproximación
165°, límite 38° y marca experimental. El sentido coincide con la base decreciente
de Y hacia I; todavía falta comprobar que la nueva postura centre U y que el
descenso mantenga la punta sobre ella. No se ajustaron otros ejes a partir de esa
descripción.

Pasaron `make test-hardware`, la compilación del firmware y la comprobación del
binario: U `{75,85,165}`, Y `{90,80,165}` y espera de contacto 250 ms. La imagen
preparada es `build/pico-u/typist_pico.uf2`, con 90 bloques RP2040 dentro de la
flash de 2 MiB. SHA-256:
`128e49b35dd3bacb04b5f73e470ba46c53a668034a4f5db5e82f793b38dbebed`.
Se generó con las herramientas de la sección 11 y `FIRMWARE_BUILD=build/pico-u`.
La herramienta `armKey` también se recompiló para mostrar la nueva referencia.
La carga y la validación física de esta revisión siguen pendientes.
