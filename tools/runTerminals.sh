#!/usr/bin/env bash
# Abre el servidor distribuido y, cuando escucha, el cliente en otra ventana.
set -euo pipefail

repoRoot=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
cd "$repoRoot"
address=${ADDRESS:-127.0.0.1}
port=${PORT:-5000}
keyFile=${KEY_FILE:-keys/client.key}
inputDir=${INPUT_DIR:-input}
runner=${THREE_HOST_RUNNER:-build/three-host/run-current.sh}
armDevice=${ARM_DEVICE:-auto}

# Las ventanas reciben la configuración explícita, incluso si GNOME ya estaba abierto.
if [[ ${1:-} == --window ]]; then
    windowRole=$2
    sessionDir=$3
    status=0
    if [[ "$windowRole" == server ]]; then
        armArguments=(server)
        if [[ "$armDevice" != none ]]; then
            armArguments=(arm "$armDevice")
        fi
        printf 'INFO: starting the three-host server\n'
        bash "$runner" "${armArguments[@]}" 2>&1 | tee "$sessionDir/server.log" || status=$?
        printf '%s\n' "$status" > "$sessionDir/server.exit"
    elif [[ "$windowRole" == client ]]; then
        printf 'INFO: send a file with: enviar grande.txt\n'
        TYPIST_KEY_FILE="$keyFile" ./bin/client --interactive "$address" "$port" \
            "$inputDir" 2>&1 | tee "$sessionDir/client.log" || status=$?
    else
        printf 'ERROR: unknown terminal role: %s\n' "$windowRole" >&2
        exit 1
    fi
    printf '\nINFO: process exited with status %s\n' "$status"
    read -r -p 'Press Enter to close this window... ' || true
    exit "$status"
fi

for dependency in gnome-terminal python3; do
    if ! command -v "$dependency" >/dev/null; then
        printf 'ERROR: required program not found: %s\n' "$dependency" >&2
        exit 1
    fi
done
if [[ -z ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]]; then
    printf 'ERROR: run make run from your graphical desktop session\n' >&2
    exit 1
fi
if [[ ! -f "$runner" || ! -r "$keyFile" ]]; then
    printf 'ERROR: the three-host launcher and AES key must exist: %s, %s\n' \
        "$runner" "$keyFile" >&2
    exit 1
fi

# Comprobar el puerto sin conectarse: una conexión vacía bloquearía al servidor.
python3 - "$address" "$port" <<'PY'
import ipaddress
import socket
import sys

try:
    address = ipaddress.IPv4Address(sys.argv[1])
    port = int(sys.argv[2])
    if not address.is_loopback or not 1 <= port <= 65535:
        raise ValueError("use a loopback IPv4 address and a port from 1 to 65535")
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as probe:
        probe.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        probe.bind((str(address), port))
except (ValueError, OSError) as error:
    sys.exit(f"ERROR: cannot start server on {sys.argv[1]}:{sys.argv[2]}: {error}")
PY

if [[ "$armDevice" == auto ]]; then
    shopt -s nullglob
    devices=(/dev/typist[0-9]*)
    if [[ ${#devices[@]} -ne 1 ]]; then
        printf 'ERROR: select the arm with make run ARM_DEVICE=/dev/typistN\n' >&2
        printf 'INFO: for a software-only run, use make run ARM_DEVICE=none\n' >&2
        exit 1
    fi
    armDevice=${devices[0]}
fi
if [[ "$armDevice" != none ]]; then
    if [[ ! "$armDevice" =~ ^/dev/typist[0-9]+$ || ! -c "$armDevice" ]]; then
        printf 'ERROR: invalid arm character device: %s\n' "$armDevice" >&2
        exit 1
    fi
    if [[ ! -r "$armDevice" || ! -w "$armDevice" ]]; then
        printf 'INFO: granting the current user access to %s\n' "$armDevice"
        sudo chown "$(id -un):$(id -gn)" "$armDevice"
    fi
fi

mkdir -p build
sessionDir=$(mktemp -d "$repoRoot/build/terminals.XXXXXX")
terminalCommand=(gnome-terminal)
# VS Code Snap exporta módulos GTK incompatibles con la terminal del sistema.
if [[ ${GTK_PATH:-} == *'/snap/'* || ${GIO_MODULE_DIR:-} == *'/snap/'* ]]; then
    terminalCommand=(env -u GTK_PATH -u GIO_MODULE_DIR -u GSETTINGS_SCHEMA_DIR gnome-terminal)
fi
windowCommand=(env "ADDRESS=$address" "PORT=$port" "KEY_FILE=$keyFile"
    "INPUT_DIR=$inputDir" "ARM_DEVICE=$armDevice" "THREE_HOST_RUNNER=$runner"
    "OUTPUT_FILE=${OUTPUT_FILE:-output/cifrado.bin}"
    "PLAIN_FILE=${PLAIN_FILE:-output/descifrado.txt}"
    "COUNTS_FILE=${COUNTS_FILE:-output/conteos.txt}"
    bash "$repoRoot/tools/runTerminals.sh" --window)

"${terminalCommand[@]}" --wait --window --title='Typist - Servidor MPI (3 computadoras)' \
    --working-directory="$repoRoot" -- "${windowCommand[@]}" server "$sessionDir" \
    > "$sessionDir/server-terminal.log" 2>&1 &
serverTerminalPid=$!
printf 'INFO: waiting for the server; logs: %s\n' "$sessionDir"

# Esperar el mensaje real de escucha; nunca abrir el cliente sobre un arranque fallido.
for ((attempt = 0; attempt < 600; attempt++)); do
    if [[ -f "$sessionDir/server.exit" ]] || ! kill -0 "$serverTerminalPid" 2>/dev/null; then
        cat "$sessionDir/server-terminal.log" >&2
        [[ ! -f "$sessionDir/server.log" ]] || tail -n 20 "$sessionDir/server.log" >&2
        printf 'ERROR: server startup failed; inspect the server window\n' >&2
        exit 1
    fi
    if [[ -f "$sessionDir/server.log" ]] &&
            grep -Fq "INFO: listening on $address:$port (" "$sessionDir/server.log"; then
        "${terminalCommand[@]}" --window --title='Typist - Cliente' --working-directory="$repoRoot" \
            -- "${windowCommand[@]}" client "$sessionDir"
        printf 'INFO: both terminals are open; send a file from the client\n'
        printf 'INFO: then focus the server window and press Enter to authorize the arm\n'
        exit 0
    fi
    sleep 0.1
done

printf 'ERROR: server not ready after 60 seconds; inspect its window and %s\n' \
    "$sessionDir/server.log" >&2
exit 1
