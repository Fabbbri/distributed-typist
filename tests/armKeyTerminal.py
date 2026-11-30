#!/usr/bin/env python3
"""Ejercita la terminal real y la lógica del firmware; no abre dispositivos del brazo."""

import errno
import os
import pty
import select
import signal
import subprocess
import termios
import time


def run_case(mode, key="Q"):
    """Ejecuta un caso con pseudo terminal y verifica salida, paro y restauración."""
    master, slave = pty.openpty()
    original = termios.tcgetattr(slave)
    environment = os.environ.copy()
    if mode == "busy":
        environment["TYPIST_TEST_BUSY"] = "1"
    process = subprocess.Popen(
        ["bin/armKeyPeer", "/dev/null", key],
        stdin=slave, stdout=slave, stderr=slave, env=environment,
    )
    output = b""
    approached = False
    pressed = False
    feedback_sent = False
    deadline = time.monotonic() + 15
    try:
        while process.poll() is None:
            if time.monotonic() >= deadline:
                raise AssertionError(f"{mode}: terminal timed out: {output!r}")
            if select.select([master], [], [], 0.1)[0]:
                try:
                    output += os.read(master, 4096)
                except OSError as error:
                    if error.errno != errno.EIO:
                        raise
            if b"Enter = approach" in output and not approached:
                approached = True
                if mode == "cancel":
                    os.write(master, b"\x1b")
                else:
                    os.write(master, b"\r")
            if f"inspect {key} approach".encode() in output and not pressed:
                pressed = True
                if mode == "signal":
                    process.send_signal(signal.SIGINT)
                else:
                    os.write(master, b"\r")
            if b"state=5" in output and not feedback_sent:
                feedback_sent = True
                if mode == "success":
                    os.write(master, key.lower().encode())
                elif mode == "wrong":
                    os.write(master, b"w")
                elif mode == "repeat":
                    os.write(master, key.lower().encode() * 2)
        while select.select([master], [], [], 0)[0]:
            try:
                chunk = os.read(master, 4096)
            except OSError as error:
                if error.errno == errno.EIO:
                    break
                raise
            if not chunk:
                break
            output += chunk
        expected = 0 if mode == "success" else 1
        assert process.returncode == expected, (mode, process.returncode, output)
        assert (f"PASS: one physical {key}".encode() in output) == (mode == "success"), (mode, output)
        assert b"FAIL:" not in output, (mode, output)
        assert termios.tcgetattr(slave) == original, (mode, "terminal not restored")
        if mode in ("wrong", "repeat", "missing"):
            expected_error = {"wrong": 2, "repeat": 3, "missing": 1}[mode]
            assert f"error={expected_error}".encode() in output, (mode, output)
        if mode == "repeat":
            assert output.count(b"INFO: keyboard feedback") == 2, (mode, output)
        if mode == "success":
            assert output.count(b"INFO: keyboard feedback") == 1, (mode, output)
        if pressed and mode != "signal":
            assert b"INFO: elbow descending" in output, (mode, output)
        if b"state=6 " in output:
            # Una retirada mínima puede terminar entre dos consultas y no aparecer como estado.
            assert b"INFO: elbow retreating" in output, (mode, output)
        if mode != "busy":
            # Cancelar antes de APPROACH no crea una prueba y no debe mandar STOP.
            assert (b"INFO: stopping pulses" in output) == (mode != "cancel"), (mode, output)
        print(f"PASS: terminal {key} trial: {mode}", flush=True)
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()
        os.close(master)
        os.close(slave)


def main():
    """Comprueba también que una entrada redirigida no permita iniciar movimientos."""
    result = subprocess.run(
        ["bin/armKeyPeer", "/dev/null", "Q"], input=b"\n\nq", capture_output=True,
    )
    assert result.returncode == 1 and b"interactive terminal required" in result.stderr
    for mode in ("busy", "cancel", "success", "wrong", "repeat", "missing", "signal"):
        run_case(mode)
    for key in ("W", "E", "R", "A", "Z"):
        run_case("success", key)
    run_case("success", "H")
    run_case("repeat", "H")


if __name__ == "__main__":
    main()
