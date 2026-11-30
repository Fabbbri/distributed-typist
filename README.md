# distributed-typist

Proyecto 2 de Principios de Sistemas Operativos (CE4303), desarrollado en C para Linux.
Permite enviar archivos por TCP desde un cliente de consola, cifrándolos carácter por
carácter de C con AES-256-GCM y OpenSSL. El servidor puede almacenar solamente o ejecutar
el descifrado y conteo de palabras con tres procesos OpenMPI. La integración se ha probado
localmente y entre dos y tres computadoras físicas, con tres procesos MPI y el cliente
TCP en loopback en el coordinador. La salida física opcional del resultado mediante
biblioteca y driver propio se describe en [cluster-arm.md](docs/cluster-arm.md).

## Preparación

En Debian/Ubuntu, instalar las dependencias y compilar desde la raíz del repositorio:

```sh
sudo apt install build-essential libssl-dev openssl
make
make keygen  # Solo una vez, si todavía no existe la clave
```

Conservar `keys/client.key`: el cliente la reutiliza y será necesaria para descifrar los archivos.
La clave está excluida de Git y `keygen` no sobrescribe una existente.

## Ejecución

Para la configuración de **las tres computadoras ya preparadas**, abrir automáticamente
una ventana para el servidor MPI y otra para el cliente:

```sh
make run
```

Requiere el escritorio GNOME y la configuración local `build/three-host/run-current.sh`
con las direcciones y rutas de los tres equipos. Las otras computadoras deben estar
encendidas y accesibles por SSH. Detecta el único `/dev/typistN` conectado y, si hace
falta, solicita la contraseña de `sudo` para dar acceso al usuario actual al dispositivo.
Para elegirlo explícitamente: `make run ARM_DEVICE=/dev/typist1`.
Para probar sin brazo: `make run ARM_DEVICE=none`.

El cliente se abre cuando el servidor anuncia que está escuchando; un puerto ocupado
produce un aviso. En el cliente, escribir `enviar grande.txt` (o el archivo deseado);
después dar foco a la ventana del servidor y pulsar Enter para autorizar el brazo.
Los registros de cada ejecución quedan en `build/terminals.*/`. Este comando compila
los ejecutables locales; conserva la preparación existente de los nodos remotos.

Para iniciar manualmente el servidor de solo almacenamiento, usar la terminal 1:

```sh
make server
```

Terminal 2, abrir el cliente:

```sh
make client
```

Dentro del cliente:

```text
enviar example.txt
salir
```

Colocar los archivos en `input/` o indicar una ruta explícita, como `enviar /tmp/archivo.txt`.
El servidor escucha en `127.0.0.1:5000` y guarda cada envío en `output/cifrado.bin`,
reemplazando el anterior. Detenerlo con `Ctrl+C`.

Para usar otro puerto, configurarlo en ambas terminales:

```sh
make server PORT=6000
make client PORT=6000
```

También se pueden configurar `ADDRESS`, `INPUT_DIR`, `OUTPUT_FILE` y `KEY_FILE`.

El cliente mantiene diez segundos por operación de red durante la transferencia.
Después de subir el archivo muestra un aviso y espera hasta **cinco minutos** por
la confirmación final, para permitir el procesamiento MPI de archivos grandes.
Si se pierde esa confirmación, revisar el servidor antes de reenviar: el trabajo
puede haber terminado y estar esperando autorización para el brazo.

## Pruebas y limpieza

```sh
make test   # Ejecuta las pruebas de cifrado y transferencia
make clean  # Elimina ejecutables; conserva la clave y los archivos
```

## Cliente y servidor con tres procesos OpenMPI

En Debian/Ubuntu:

```sh
sudo apt install openmpi-bin libopenmpi-dev
```

Con la clave ya generada, iniciar en la terminal 1:

```sh
make cluster-server
```

En la terminal 2:

```sh
make client
```

Enviar un archivo mediante `enviar example.txt`. El rango 0 atiende TCP y procesa un
fragmento; los rangos 1 y 2 procesan los otros dos. El servidor muestra el equipo, PID
y conteos de cada rango, y la palabra más frecuente global con su cantidad. El cliente
confirma éxito cuando termina el procesamiento. Se generan:

- `output/cifrado.bin`: contenedor original recibido.
- `output/descifrado.txt`: texto autenticado idéntico al original.
- `output/conteos.txt`: diccionario global en formato DTC1 (`cantidad<TAB>palabra`).

Cada envío reemplaza las salidas. `make server` conserva el modo de solo almacenamiento;
utilizar uno de los dos servidores a la vez si comparten puerto. La prueba automática
integral es `make test-cluster`; `make test-mpi` sigue siendo un diagnóstico independiente.
No es necesario conectar la Raspberry Pi Pico H ni el brazo para estas pruebas;
la salida física se activa por separado con `ARM_DEVICE=/dev/typistN` y requiere
una consola local para recibir el teclado.

Detalles, criterios de conteo y límites: [guía de pruebas MPI](docs/mpi-testing.md).
Preparación y comandos para dos equipos: [prueba entre computadoras](docs/mpi-two-hosts.md).
Configuración validada con un rango por equipo: [prueba en tres computadoras](docs/mpi-three-hosts.md).
Detalles del algoritmo: [documentación del cifrado](docs/encryption.md).

## Hardware y componentes pendientes

El diseño actual utiliza una **Raspberry Pi Pico H original, basada en RP2040**,
un brazo de acrílico de MicroJPM y tres servomotores: **dos SG92R y un MG90S**.
La Pico H ejecuta firmware en C con el Pico SDK; Linux y OpenMPI se ejecutan en
las computadoras. La placa seleccionada no tiene Wi-Fi ni Bluetooth integrado.

La conexión es computadora Linux → **USB propio** → Pico H → **GPIO PWM** → servos.
El brazo pulsa directamente letras de un teclado conectado al equipo Linux; se
descartó la navegación J/K/L y la pantalla de selección. No se requiere pulsador externo.

La biblioteca estática, el módulo propio del kernel y el firmware implementan pruebas
individuales de las 26 letras A–Z mapeadas en el demo. La herramienta `armKey` solicita un Enter para aproximar
y otro, tras inspeccionar la punta, para descender. Recibe la letra del teclado real
y la confirma mediante la biblioteca y el driver. Se probaron físicamente Q y su
cancelación con Ctrl+C, y después W/E/R con la ampliación. La evidencia está en
[pruebas por USB](docs/usb-q.md). Todas las referencias están compartidas con el demo,
conservando sus posiciones y marcas experimentales; copiarlas no acredita nuevas pruebas físicas.

Se utiliza una interfaz USB de fabricante y protocolo v2 de 16 bytes, con capacidades
`0x1f` para A–Z. Actualizar juntos módulo, biblioteca y firmware. Los parámetros
USB siguen siendo de laboratorio. Al terminar la palabra, la consola activa el modo
numérico: QWERTYUIOP representa 0123456789 y muestra el conteo como dígitos.
Por ejemplo, COMUN más la tecla U se presenta como `COMUN 6`. La integración MPI ya permite
encolar el resultado para el brazo; falta validar físicamente una secuencia
completa y definir la señal final.
Las referencias y los límites del montaje necesitan validación física por tecla.

Para compilar la biblioteca y ejecutar sus pruebas nativas, sin conectar la placa:

```sh
make hardware-library
make test-hardware
make test-arm-terminal
```

`make driver` compila `driver/typist_usb.ko` con los encabezados del kernel. No lo carga.
`make firmware` requiere Pico SDK y los parámetros USB explícitos. Compilación del
firmware y pruebas actuales: [A–Z por USB](docs/usb-q.md).
La consulta inicial v1 se conserva como antecedente en [usb-bringup.md](docs/usb-bringup.md).

`armResult` recibe palabra y cantidad y solicita un único Enter para escribirlas:

```sh
sudo ./bin/armResult /dev/typist3 comun 6
```

Para el servidor distribuido, `make cluster-server ARM_DEVICE=/dev/typist3` habilita
la cola de salida en el coordinador. El cliente confirma el procesamiento y la
aceptación de la cola; la consola del servidor confirma la escritura física.
Preparación de permisos, OpenMPI y pruebas: [integración del brazo](docs/cluster-arm.md).
