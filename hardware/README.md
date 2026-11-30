# Demo de calibración del brazo con Pico H

Este demo Arduino Mbed es independiente del firmware USB del proyecto en `firmware/pico/`.
Controla base, hombro y codo por GP18, GP19 y GP21. Conserva las referencias físicas de
Q, W, E y R en `include/keyCalibration.h` y referencias experimentales de T a P.
U/I/O/P ya tienen aproximaciones corregidas manualmente; sus límites inferiores siguen
siendo experimentales, aunque la primera pasada de QWERTYUIOP registró una letra por tecla.
La fila ASDFGHJKL también tiene aproximaciones aportadas por el usuario; las
profundidades de pulsación de esa fila todavía son experimentales.
ZXCVBNM tiene las aproximaciones de la última medición del usuario y una primera
pasada que registró una letra por tecla. Los límites inferiores siguen siendo experimentales.

Las 26 referencias se guardan en `../include/typistArmCalibration.h`, compartido con
el firmware USB en C. `include/keyCalibration.h` adapta esa tabla al formato del demo.
La migración original conservó las aproximaciones, los límites de descenso y
las marcas experimentales. La tabla compartida también incorpora los ajustes
posteriores documentados aquí; los comandos del demo se conservan.

## Pruebas con traslado automático (demo v21)

Compilar y cargar desde PlatformIO con el entorno `pico`. Abrir el monitor a 115200
baudios y pulsar `?` para comprobar que aparece `demo v21`.

1. Pulsar `7` para seleccionar R. La selección no mueve el brazo.
2. Pulsar `g` y esperar `approach commands complete`. Activa los ejes que estén sin
   señal y alcanza automáticamente `{120, 100, 165}`, sin pulsar la tecla.
3. Pulsar `t` para probar una vez, o `b` para ejecutar tres pruebas con pausas de 500 ms.
   Mantener el monitor enfocado y no escribir la letra esperada: el teclado físico
   debe enviarla al puerto mediante el monitor.

Enviar cada comando por separado y esperar su finalización. Durante los movimientos
se descartan otras órdenes para evitar que queden pruebas o traslados en cola.

Con los ejes activos, `t` y `b` también alcanzan automáticamente la aproximación de
la tecla seleccionada. Para cambiar a Q, W o E, seleccionar `4`, `5` o `6` y después
usar `t` o `b`. No es necesario ajustar los tres ejes manualmente.

Cada ciclo desciende hasta recibir la primera letra esperada y se retira rápidamente.
Sin realimentación, llega como máximo al límite guardado, espera hasta 250 ms y se
retira. El lote se cancela si un ciclo no recibe exactamente una letra o se solicita
un paro. Las observaciones no modifican automáticamente las calibraciones.

El margen de contacto aumentó de 80 a 250 ms el 30/11/2026 para probar si el servo
necesita más tiempo para alcanzar la consigna final. Se comparte con el firmware
USB mediante `TYPIST_ARM_CONTACT_WAIT_MS`. La primera letra sigue iniciando la
retirada de inmediato; no se sostiene una tecla ya confirmada. El cambio no aumenta
el par del servo ni la profundidad del descenso y está pendiente de ensayo físico.

## Prueba de T por aproximación empírica

T se selecciona con `8` y figura como estimada. Un ajuste lineal local de W/E/R
produce base 108°, hombro 90° y contacto estimado del codo en 38°; se conserva
provisionalmente el codo de aproximación de E/R, 165°. No se utiliza cinemática
inversa ni se presenta esta estimación como una calibración física confirmada.

1. Pulsar `8` y después `g`, por separado. Esperar a que termine el acercamiento.
2. Observar que la punta quede sobre T sin tocar y que el recorrido esté libre.
   Si la punta no coincide, no iniciar el descenso; informar la desviación para corregirla.
3. Pulsar `v` para una sola prueba con el monitor enfocado. La primera `t` o `T`
   recibida inicia la retirada. Si llega otro carácter imprimible, también se retira
   y registra la tecla incorrecta y sus consignas. El paro conserva prioridad.
4. Compartir la línea `first T received`, `unexpected key` o `no T received`.

La búsqueda no baja de 38°, aunque ese valor es experimental y no acredita un
límite mecánico seguro. Interrumpir si el brazo empuja, se atasca o roza otra tecla.
Para las estimaciones, `t`/`T` fuera del ciclo no inicia movimientos: así una T vecina
o tardía no dispara otra pulsación. `v` sustituye esa orden. `b` se reserva a las referencias
medidas Q/W/E/R; T..P solo permiten pruebas individuales y no modifican su calibración
automáticamente con un resultado favorable.

## Extensión experimental hasta P

T registró una letra por ciclo con base 108°, hombro 90° y codo 54° y 65° en dos pruebas.
Se conserva su aproximación y se extiende desde T el incremento R->T: -12° de base
y -10° de hombro por tecla como primera extrapolación. Después el usuario corrigió
las aproximaciones de U, I, O y P indicadas en la tabla; sus límites inferiores siguen
siendo experimentales.

| Tecla | Selección | Aproximación base/hombro/codo | Límite experimental del codo |
| --- | --- | --- | --- |
| T | `8` | 108 / 90 / 165 | 38 |
| Y | `9` | 90 / 80 / 165 | 38 |
| U | `0` | 75 / 85 / 165 | 38 |
| I | `n` desde U | 65 / 80 / 165 | 38 |
| O | `n` desde I | 50 / 80 / 165 | 38 |
| P | `n` desde O | 35 / 95 / 165 | 38 |

El usuario aclaró la duplicación inicial de O/P y después cambió el codo de aproximación
de I/O/P de 90° a 165°. La tabla refleja esta última corrección.
El límite 38° de U/I/O/P sigue siendo experimental, no una posición de pulsación enseñada.

El 30/11/2026 el usuario informó que Y quedaba entre T e Y durante la secuencia
del resultado distribuido. Se preparó una corrección experimental de base de 96°
a 90°, siguiendo el sentido de la tabla hacia U, sin cambiar hombro, codo ni límite
de descenso. Los 6° son una primera corrección por probar, no una medición del
contacto. Comprobar la aproximación antes de autorizar el descenso. La referencia
sigue marcada como experimental y requiere cargar el firmware actualizado.

Posteriormente el usuario cambió la base de U de 80° a 75° tras observar la punta
entre Y, U y 7. Se conserva su ajuste propuesto con hombro 85°, codo 165° y límite
38°, todavía como referencia experimental. El sentido de base coincide con el
avance de Y hacia I, pero no demuestra que ese valor centre U ni corrija la
desviación hacia la fila numérica. Inspeccionar la aproximación antes de pulsar.

`n` selecciona la siguiente tecla y `m` la anterior en QWERTYUIOP; ninguno mueve el
brazo. En los extremos la selección se conserva, sin volver al otro lado de la fila.
Los comandos `4`..`7` conservan Q/W/E/R. Las selecciones numéricas tampoco mueven.

Para cada nueva tecla: seleccionar, pulsar `g` y esperar, observar la aproximación y
pulsar `v` si coincide. Mantener el monitor enfocado y enviar cada comando por separado.
Si no coincide, no iniciar el descenso y compartir hacia qué tecla apunta.
Se registra la primera letra esperada y se retira; otro carácter imprimible también
inicia la retirada y registra el error. El paro sigue teniendo prioridad.

El límite 38° se reutiliza como tope experimental de búsqueda; no es un contacto
predicho para cada tecla ni un límite mecánico validado. Los contactos observados
de T no respaldan extrapolar el codo hacia cero. El error de base/hombro puede crecer
hacia P. Cada aproximación requiere observarse; U/I/O/P usan el codo a 165°
según la última corrección del usuario.

## Fila ASDFGHJKL

`z` selecciona esta fila y la tecla A, sin mover el brazo. `x` vuelve a QWERTYUIOP
en Q. `n` y `m` recorren únicamente la fila activa, sin envolver sus extremos.
Los selectores `4`..`9` y `0` siguen seleccionando teclas de QWERTYUIOP y activan esa fila.

| Tecla | Aproximación base/hombro/codo | Límite experimental del codo |
| --- | --- | --- |
| A | 165 / 120 / 180 | 38 |
| S | 150 / 100 / 180 | 38 |
| D | 140 / 70 / 180 | 38 |
| F | 125 / 60 / 180 | 38 |
| G | 110 / 50 / 180 | 38 |
| H | 90 / 50 / 180 | 38 |
| J | 70 / 45 / 180 | 38 |
| K | 50 / 45 / 180 | 38 |
| L | 40 / 55 / 180 | 38 |

Las aproximaciones fueron enseñadas sin tocar. El límite 38° se reutiliza para
explorar el descenso y no es una medición del contacto ni un límite mecánico confirmado.

Para probar: `z`, después `>` y esperar el acercamiento. Observar que la punta esté
sobre A sin tocar y pulsar `v` para una prueba individual, manteniendo el monitor
enfocado. Usar `n`, `>` y `v`, por separado, para S y las demás teclas. La primera
letra esperada inicia la retirada. Un carácter imprimible incorrecto también inicia
la retirada y se informa en el registro. El traslado conserva el codo primero a 180°,
la espera de 600 ms, y después hombro y base. `b` no ejecuta lotes en esta fila experimental.

**Durante el ciclo de S, `s` y `S` son la respuesta esperada del teclado.** Espacio y
`!` siguen deteniendo los pulsos en todo momento.
Fuera de ese ciclo, `s` y `S` conservan su función de paro, incluso durante el traslado
hacia S. Durante una prueba de otra tecla, `s` y `S` también paran.

En esta fila las letras ASDFGHJKL no ejecutan órdenes manuales, excepto el paro S
fuera de su ciclo. Esto evita que una A/D tardía cambie un eje o que G active otro
acercamiento. Usar `>` para acercarse, `?` para la ayuda, flechas para ajustes de
5°, `-`/`+` para ajustes de 1° y `*` para el LED. Las órdenes originales `a/d`, `g`,
`h` y `l` siguen disponibles en QWERTYUIOP. `>` y los demás símbolos funcionan en ambas filas.

## Fila ZXCVBNM

`/` selecciona la fila inferior en Z, sin mover el brazo. En esta fila se usan
símbolos para que las letras físicas Z/X/V/B/N/M no se interpreten como comandos.

| Tecla | Aproximación base/hombro/codo | Límite experimental del codo |
| --- | --- | --- |
| Z | 170 / 80 / 180 | 38 |
| X | 155 / 60 / 180 | 38 |
| C | 145 / 50 / 180 | 38 |
| V | 125 / 35 / 180 | 38 |
| B | 105 / 30 / 180 | 38 |
| N | 85 / 30 / 180 | 38 |
| M | 65 / 20 / 180 | 38 |

Las aproximaciones se incorporan como posiciones sin tocar, siguiendo la misma
calibración de las otras filas. La búsqueda hasta 38° es experimental y no acredita
un contacto ni un límite mecánico confirmado para estas siete teclas.

1. Pulsar `/` para seleccionar Z y después `>` para acercarse. Esperar a que termine.
2. Si la punta coincide sin tocar, pulsar `;` para una sola prueba. Mantener el monitor
   enfocado y no escribir la letra esperada durante el ciclo.
3. Pulsar `]` para seleccionar X y repetir `>` y `;`, por separado. Continuar con
   `]` para C, V, B, N y M. `[` selecciona la tecla anterior, sin mover el brazo.
4. Espacio y `!` detienen los pulsos en todo momento.

Cada ciclo se retira al recibir la primera letra esperada o un carácter incorrecto.
Sin realimentación no sobrepasa el límite experimental. Al trasladarse se conserva
el codo primero a 180° con 600 ms de espera antes de hombro/base.

Mientras está seleccionada esta fila, las letras ZXCVBNM y ASDFGHJKL se reservan
como entrada del teclado y no ejecutan órdenes, salvo S, que conserva el paro.
Así una V tardía no dispara otro ciclo y una N/M no cambia la selección. Usar `?`
para ayuda, `>` para aproximación, `;` para prueba, `[`/`]` para navegación, flechas
para ajuste de 5°, `-`/`+` para ajuste de 1° y `*` para el LED.

`@` vuelve a QWERTYUIOP en Q y `#` a ASDFGHJKL en A. Estos selectores y los símbolos
anteriores funcionan en las tres filas. `z`/`x`, `n`/`m` y `v` siguen disponibles
como alias en las filas superior y central. Los selectores numéricos existentes
también permiten volver a la fila superior desde cualquier fila.

## Prueba automática de «hola»

Con el monitor serie enfocado, pulsar una vez `&` para ejecutar H → O → L → A sin
seleccionar ni acercar cada tecla manualmente. La orden puede habilitar los ejes en
el primer traslado, igual que `>`. En los siguientes pasos nunca reactiva motores
detenidos. Observar el primer recorrido completo entre filas.

La secuencia usa las referencias H `{90,50,180}`, O `{50,80,165}`, L `{40,55,180}` y
A `{165,120,180}`. En cada traslado sube primero el codo a 180°, espera 600 ms, mueve
hombro y base por separado y alcanza la aproximación. Después prueba una pulsación
con el mismo límite inferior vigente y se retira al recibir la primera letra esperada.

Cada paso exige exactamente una respuesta y conserva la vigilancia durante una
pausa adicional de 500 ms tras retirarse. Si falta la letra, llega una incorrecta,
se repite o se solicita un paro, se cancela la secuencia restante sin reintentos.
Un paro durante cualquier movimiento o pausa cancela todo. No borra lo que ya escribió.
La última referencia intentada queda seleccionada para inspección o recuperación.

Mantener el monitor enfocado durante toda la secuencia y no escribir H/O/L/A
manualmente. Con Bloq Mayús desactivado y sin Shift, el teclado producirá `hola`.
Las letras físicas se intercalarán con los registros INFO; al completar las cuatro
confirmaciones aparecerá `HOLA sequence complete; confirmed key sequence = hola`.
Todavía depende del retorno del monitor; una aplicación diferente con el foco no
devolverá las letras y la secuencia se cancelará al faltar la primera confirmación.

Espacio, `!` o `s`/`S` cancelan esta prueba. Para volver a probar
hay que enviar una nueva orden `&`; las órdenes recibidas durante movimientos se
consumen y no quedan como pruebas pendientes.

## Recorrido y paro

El traslado solicita primero el codo a 180° y espera 600 ms adicionales antes de
habilitar o mover hombro y base. Para Q mueve primero la base a 160 y al final
el hombro a 150, conservando el codo a 180 para evitar el choque informado por el usuario.
Para las demás letras mueve hombro al destino, base al destino
y finalmente codo a la aproximación guardada. Durante ambos desplazamientos el codo
conserva 180°. La espera también se cumple si la consigna ya era 180°, porque una
retirada anterior puede seguir en curso. Un paro durante esa espera cancela el
traslado sin continuar con los demás ejes. Es un margen temporal, no una confirmación
por sensor de que la punta ya está elevada.

Cambia un eje por vez, en pasos de un grado con
pausas de 18 ms. Q/W/E/R tienen referencias físicas completas; U/I/O/P tienen la
aproximación corregida y una profundidad experimental. El recorrido entre teclas
todavía requiere validación física; 180° es una consigna y no una
altura cartesiana garantizada. Observar el primer traslado y comprobar que la punta
y las barras no rozan el teclado ni otros obstáculos.

Al encender la placa no se emiten pulsos. `>` permite su activación explícita: el codo
recibe primero 180° y completa la espera de retirada de 600 ms. Los demás ejes se
habilitan después, sucesivamente en sus últimas consignas, con 600 ms de asentamiento
antes de continuar. Tras un reinicio esas
consignas de base y hombro son 90°. Sin sensores de posición, la primera habilitación
puede producir un salto desde la posición física real.

Espacio o `!` detienen los pulsos y cancelan la
secuencia pendiente; no cortan la alimentación de los servos. Después de un paro,
`t` y `b` no reactivan los motores. Inspeccionar el montaje y usar deliberadamente
`>` para recuperar la aproximación, o los controles manuales si hace falta corregirla.
`r` y `R` fuera de una prueba se ignoran.
`s`/`S` también paran, excepto cuando se están recibiendo como realimentación durante
el ciclo de prueba de S descrito arriba.
