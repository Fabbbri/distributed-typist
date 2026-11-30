# Resultado distribuido y escritura con el brazo

El coordinador de `clusterServer` puede entregar la palabra ganadora y su conteo
a la biblioteca estática. La biblioteca ordena las pulsaciones mediante el módulo
`typist_usb` y el firmware USB A–Z ya utilizado por `armKey`. Esta integración no
requiere cambiar el firmware, el mapa de posiciones ni el driver.

## Representación del resultado

Se conserva el ganador y el conteo calculados por MPI. Al preparar la escritura,
la biblioteca convierte las letras a A–Z, pliega vocales latinas acentuadas, ñ y ç,
elimina marcas de acento combinadas y omite dígitos de la palabra. Esto solo afecta
la representación física: no cambia los diccionarios ni la comparación de palabras
del algoritmo distribuido. Una entrada UTF-8 inválida o con caracteres sin
representación se rechaza antes del movimiento. Si no quedan letras, tampoco se escribe.

La correspondencia vigente, solicitada el 30/11/2026, empieza en Q=0:

| Dígito | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Tecla | Q | W | E | R | T | Y | U | I | O | P |

Por ejemplo, `común` con conteo 6 pulsa `COMUNU`; `hola` con conteo 10 pulsa
`HOLAWQ`. Durante la palabra la consola presenta las letras confirmadas. Al terminar
la palabra y su pausa de liberación cambia automáticamente a modo numérico, con
`QWERTYUIOP -> 0123456789`. Las confirmaciones del conteo aparecen como dígitos y la
salida completa es `RESULT: COMUN 6` o `RESULT: HOLA 10`. Cada resultado comienza de
nuevo en modo de letras; este modo solo afecta a la presentación en nuestra consola.

Las letras originales del teclado se entregan al firmware para comprobar la tecla
física realmente pulsada. La conversión no inventa eventos ni cambia el mapa global
del teclado. Se mantienen las pausas entre teclas. El espacio visible entre palabra
y cantidad lo presenta la consola; el brazo no pulsa espacio. Se admiten conteos
positivos de 64 bits y palabras de hasta 4096 bytes, sin truncarlos.

## Biblioteca y ejecución

`armPrepareResult(word, count, &result)` valida y prepara el resultado completo.
`armWriteResult(fd, &result, &io)` recibe el teclado y la cancelación del llamador:
espera un único Enter y escribe automáticamente todas las letras. Para cada una
solicita APPROACH, espera READY, solicita PRESS una sola vez y entrega al firmware
los caracteres recibidos del teclado físico. Solo avanza con DONE, una letra
correcta y error cero. Una letra equivocada, repetida, tardía, pérdida de USB,
reinicio, timeout o cancelación detiene la secuencia. No se reintenta una letra ni
se reinicia un resultado automáticamente. La supervisión del host permanece activa.

La biblioteca mantiene las posiciones de Q y su aproximación con hombro al final.
El firmware conserva la revisión PWM que el usuario confirmó funcionando para H.
Las referencias experimentales del mapa conservan su condición original.

La entrada debe proceder del teclado del brazo: escribir manualmente las letras
esperadas haría inválida la comprobación física. Mantener enfocada la consola del
coordinador durante toda la escritura. Espacio, `!`, Esc o Ctrl+C cancelan el
resultado. El paro suprime pulsos y deja de mantener activamente la postura.

## Prueba directa del resultado

Desde la raíz del repositorio:

```sh
make hardware-library test-hardware
sudo ./bin/armResult /dev/typist3 comun 6
```

Usar el nodo real si cambió su número. Con el montaje conservado, el recorrido libre
y la fuente de servos encendida, Enter autoriza el resultado completo. Ya no se
solicita un Enter por tecla. La consola muestra las letras confirmadas y solo al
terminar todos los movimientos, verificaciones y STOP imprime:

```text
RESULT: COMUN 6
PASS: arm result complete; confirmed sequence=COMUNU (6 letters)
```

Una cancelación o error puede dejar un prefijo escrito; inspeccionarlo antes de
decidir si se ejecuta otro resultado. No hay recuperación de la escritura parcial.

## Activación en el servidor MPI

El brazo es opcional. `make cluster-server` conserva el procesamiento distribuido
sin salida física. Para habilitarlo se añade `ARM_DEVICE`; solo el rango 0 abre el
dispositivo y el teclado. Los trabajadores no necesitan la Pico.

Compilar el ejecutable actualizado en los tres equipos cuando se utilicen nodos
remotos. En esta computadora se preparó OpenMPI 4.1.6 en `build/openmpi` para las
pruebas locales. Si se usa OpenMPI instalado en el sistema, se pueden omitir
`MPICC` y `MPIEXEC` de los ejemplos siguientes.

El módulo crea normalmente el dispositivo con acceso exclusivo de root. Para
ejecutar MPI con tu usuario, se puede concederle la propiedad de ese nodo concreto:

```sh
sudo chown "$(id -un):$(id -gn)" /dev/typist3
```

El cambio dura hasta que el nodo se recree al reconectar la Pico o recargar el
módulo. Ejecutar el lanzador MPI con el usuario normal.

Terminal del servidor:

```sh
make cluster-server \
    MPICC="$PWD/build/openmpi/bin/mpicc" \
    MPIEXEC="$PWD/build/openmpi/bin/mpirun" \
    ARM_DEVICE=/dev/typist3
```

El Makefile establece `TYPIST_ARM_TERMINAL` con la ruta de la consola y utiliza
`--stdin none`: MPI no consume las letras del teclado ni compite con el brazo.
Durante cada resultado, el consumidor toma el primer plano de esa consola para
evitar la suspensión del coordinador por el control de trabajos de Linux. Al salir
restaura tanto los atributos de terminal como el grupo que tenía el primer plano.
Un lanzamiento manual o MPMD debe conservar esas dos condiciones. Por ejemplo,
exportar `TYPIST_ARM_TERMINAL="$(tty)"` antes de `mpirun`, añadir `--stdin none` al
lanzador y `--arm /dev/typist3` solo a los argumentos del coordinador. Las rutas y
versiones compatibles de los equipos remotos siguen las guías
[de dos equipos](mpi-two-hosts.md) y [de tres equipos](mpi-three-hosts.md).

En otra terminal se utiliza el cliente existente:

```sh
make client
```

Enviar el documento cifrado como antes. Después de descifrar, combinar los tres
diccionarios y guardar las salidas, el coordinador copia el resultado a una cola
en memoria. La consola del servidor presenta palabra, conteo y petición de Enter.
El consumidor físico es un hilo local; todas las llamadas MPI siguen en el hilo
principal y se solicita `MPI_THREAD_FUNNELED`.

## Confirmaciones, errores y cierre

La escritura física puede tardar minutos y se confirma por separado del procesamiento
MPI. El cliente mantiene diez segundos por operación durante la transferencia y
espera hasta 300 segundos por la confirmación final del procesamiento y encolado.
El estado adicional `TRANSFER_ARM_QUEUED=5` informa «processing confirmed; arm
result queued; physical completion is pending». No significa que el brazo haya
terminado. Solo la consola del coordinador registra la confirmación física final.
Los clientes anteriores deben actualizarse para reconocer el nuevo estado DTP2.

La cola acepta un único resultado pendiente o activo. Si llega otro mientras el
brazo está ocupado, el cliente recibe un error; nunca se sobrescribe la palabra
que se está escribiendo. Los archivos de ese nuevo documento pueden haberse
guardado ya: fallo de salida física no equivale a fallo del descifrado.
Un documento sin palabras no crea un trabajo físico.

El resultado encolado no es persistente: cerrar o perder el proceso puede dejarlo
sin escribir o parcialmente escrito. No reenviar automáticamente un documento
por pérdida de confirmación. La consola y el prefijo físico permiten revisar lo
ocurrido antes de autorizar otra ejecución.

Ctrl+C durante la captura cancela el resultado actual. Para detener el servidor
completo, enviar SIGTERM al PID `cluster coordinator pid=...` desde otra terminal,
como en las pruebas MPI anteriores. El cierre cancela la escritura/espera, solicita
paro si inició una operación y restaura la terminal antes de liberar recursos.

## Verificaciones

```sh
make test-hardware
make test-arm-result
make test-cluster MPICC="$PWD/build/openmpi/bin/mpicc" MPIEXEC="$PWD/build/openmpi/bin/mpirun"
make test-cluster-arm MPICC="$PWD/build/openmpi/bin/mpicc" MPIEXEC="$PWD/build/openmpi/bin/mpirun"
```

`test-hardware` verifica la normalización, todos los dígitos, conteos de 64 bits,
letras consecutivas iguales, secuencias completas, errores y cancelaciones contra
la biblioteca y controlador C reales con reloj y ioctl de prueba. Las pruebas de
terminal utilizan pseudo terminales y comprueban restauración y señales.
`test-cluster-arm` ejecuta el cliente TCP y tres rangos MPI reales; sustituye solo
el ioctl USB y devuelve caracteres simulados del teclado. Esa prueba comprueba
el recorrido de software, no pulsaciones físicas ni tres computadoras distintas.

Pasaron las pruebas nativas y ASan/UBSan de la secuencia, los cuatro casos de
terminal (éxito, repetición, Esc y SIGTERM), las pruebas TCP existentes y las pruebas
MPI existentes con OpenMPI 4.1.6 local. La prueba integral inicial, con el mapa
anterior Q=1, confirmó COMUN/6 → COMUNY, cola llena sin reemplazo, ausencia de
movimiento antes de Enter, cancelación ante repetición sin otra letra y cierre del coordinador restaurando
terminal y primer plano. El ioctl y el teclado de esa prueba son simulados.

Con el nuevo mapa Q=0 pasaron las pruebas nativas, ASan/UBSan de la secuencia sin
LeakSanitizer, cinco casos de terminal y la integración MPI con ioctl simulado.
Se comprobó la transición una sola vez después de toda la palabra, los diez
dígitos, `COMUNU` presentado como `COMUN 6`, y Q conservada como letra en la palabra
seguida de W/Q presentadas como el conteo 10. Cancelar en la transición no envía
ninguna orden de conteo; una repetición en el primer dígito tampoco permite avanzar.
Los fallos de terminal no publican un `RESULT` completo y restauran sus atributos.

La escritura física de una palabra y su conteo mediante esta nueva integración
está pendiente. Las pulsaciones individuales y la consulta USB anteriores están
documentadas en [usb-q.md](usb-q.md). La señal física de finalización y las pruebas
completas de la entrega siguen siendo trabajos aparte.
