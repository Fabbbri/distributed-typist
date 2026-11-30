#!/usr/bin/env python3
"""Cliente TCP y tres rangos MPI reales con biblioteca/controlador C y teclado simulado."""

import errno
import fcntl
import os
from pathlib import Path
import pty
import re
import select
import signal
import socket
import subprocess
import tempfile
import termios
import time


def main():
    """Verifica cola, confirmaciones, fallo físico simulado y cierre durante autorización."""
    launcher = os.environ.get("MPIEXEC", "mpirun")
    master, slave = pty.openpty()
    original = termios.tcgetattr(slave)
    output = bytearray()
    fed = 0
    coordinator = None
    with tempfile.TemporaryDirectory(prefix="typist-cluster-arm-") as directory:
        root = Path(directory)
        key = root / "key"
        key.write_bytes(os.urandom(32))
        key.chmod(0o600)
        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            port = str(listener.getsockname()[1])
        environment = os.environ.copy()
        environment.update(TYPIST_KEY_FILE=str(key), TYPIST_TEST_NOTIFY_PRESS="1",
                           TYPIST_ARM_TERMINAL=os.ttyname(slave))

        def connect_terminal():
            """Conserva una consola propia; MPI no consume el teclado mediante stdin."""
            os.setsid()
            fcntl.ioctl(slave, termios.TIOCSCTTY, 0)

        process = subprocess.Popen(
            [launcher, "--oversubscribe", "--tag-output", "--stdin", "none", "-np", "3",
             "bin/clusterServerPeer", "127.0.0.1", port, str(root / "cipher"),
             str(root / "plain"), str(root / "counts"), str(key), "--arm", "/dev/null"],
            stdin=slave, stdout=slave, stderr=slave, env=environment, preexec_fn=connect_terminal,
        )

        def pump_until(needle, mode=None, timeout=90):
            """Recibe registros y devuelve solo los eventos de teclado solicitados por la prueba."""
            nonlocal fed
            deadline = time.monotonic() + timeout
            while needle not in output:
                assert process.poll() is None, output.decode(errors="replace")
                assert time.monotonic() < deadline, output.decode(errors="replace")
                if select.select([master], [], [], 0.1)[0]:
                    try:
                        output.extend(os.read(master, 16384))
                    except OSError as error:
                        if error.errno != errno.EIO:
                            raise
                presses = re.findall(rb"TEST: press key=([A-Z])", output)
                while fed < len(presses):
                    assert mode is not None, ("movement before Enter", output)
                    os.write(master, presses[fed].lower() * (2 if mode == "repeat" else 1))
                    fed += 1

        def upload(text, success=True):
            """Utiliza el cliente cifrado real y comprueba aceptación o rechazo de cola llena."""
            source = root / "input.txt"
            source.write_text(text)
            client = subprocess.run(["bin/client", "127.0.0.1", port, str(source)],
                                    env=environment, capture_output=True, timeout=15)
            assert client.returncode == (0 if success else 1), (client.stdout, client.stderr)
            if success:
                assert b"arm result queued; physical completion is pending" in client.stdout
            assert (root / "plain").read_text() == text

        try:
            pump_until(b"INFO: listening", timeout=20)
            coordinator = int(re.search(rb"cluster coordinator pid=(\d+)", output)[1])
            upload("aaa aaa comun comun\nbbb bbb comun comun\nccc ccc comun comun\n")
            pump_until(b"Enter starts the whole result")
            assert b"TEST: press" not in output
            # La cola conserva el primer resultado aunque otro archivo termine mientras espera Enter.
            upload("otro otro", success=False)
            os.write(master, b"\r")
            pump_until(b"arm result physically confirmed word=COMUN count=6", mode="success")
            assert b"confirmed sequence=COMUNU (6 letters)" in output
            assert b"".join(re.findall(rb"TEST: press key=([A-Z])", output)) == b"COMUNU"
            assert output.count(b"numeric mode active: QWERTYUIOP -> 0123456789") == 1
            assert b"RESULT: COMUN 6" in output
            print("PASS: real TCP + three MPI ranks + numeric mode + displayed COMUN 6", flush=True)
            print("PASS: queue full rejects replacement; no movement before Enter", flush=True)

            output.clear()
            fed = 0
            upload("hh hh")
            pump_until(b"Enter starts the whole result")
            os.write(master, b"\r")
            pump_until(b"no automatic retry", mode="repeat")
            assert len(re.findall(rb"TEST: press", output)) == 1
            assert b"PASS:" not in output
            assert b"RESULT:" not in output and b"numeric mode active:" not in output
            print("PASS: repeated key cancels result without replay or next letter", flush=True)

            output.clear()
            fed = 0
            upload("r r r")
            pump_until(b"Enter starts the whole result")
            assert b"TEST: press" not in output
            os.kill(coordinator, signal.SIGTERM)
            process.wait(timeout=10)
            assert process.returncode == 0
            assert termios.tcgetattr(slave) == original
            print("PASS: coordinator shutdown cancels pending result and restores terminal", flush=True)
        finally:
            if process.poll() is None:
                if coordinator is not None:
                    try:
                        os.kill(coordinator, signal.SIGTERM)
                    except ProcessLookupError:
                        pass
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait()
            os.close(master)
            os.close(slave)


if __name__ == "__main__":
    main()
