#!/usr/bin/env python3
"""Prueba la terminal de palabra/conteo con biblioteca y controlador reales, sin USB ni servos."""

import errno
import fcntl
import os
import pty
import re
import select
import signal
import subprocess
import termios
import time


def run_case(mode):
    """Comprueba autorización única, secuencia completa, repetición y restauración de terminal."""
    master, slave = pty.openpty()
    original = termios.tcgetattr(slave)

    def connect_terminal():
        """Asigna la pseudo terminal al proceso para que /dev/tty corresponda al teclado de prueba."""
        os.setsid()
        fcntl.ioctl(slave, termios.TIOCSCTTY, 0)

    environment = os.environ.copy()
    environment["TYPIST_TEST_NOTIFY_PRESS"] = "1"
    process = subprocess.Popen(
        ["bin/armResultPeer", "/dev/null", "común", "6"],
        stdin=slave, stdout=slave, stderr=slave, env=environment,
        preexec_fn=connect_terminal,
    )
    output = b""
    started = False
    fed = 0
    deadline = time.monotonic() + 90
    try:
        while process.poll() is None:
            assert time.monotonic() < deadline, (mode, "timeout", output)
            if select.select([master], [], [], 0.1)[0]:
                try:
                    output += os.read(master, 8192)
                except OSError as error:
                    if error.errno != errno.EIO:
                        raise
            if b"Enter starts the whole result" in output and not started:
                started = True
                if mode == "signal":
                    process.send_signal(signal.SIGTERM)
                else:
                    os.write(master, b"\x1b" if mode == "cancel" else b"\r")
            presses = re.findall(rb"TEST: press key=([A-Z])", output)
            while fed < len(presses):
                character = presses[fed].lower()
                os.write(master, character * (2 if mode == "repeat" else 1))
                fed += 1
        while select.select([master], [], [], 0)[0]:
            try:
                chunk = os.read(master, 8192)
            except OSError as error:
                if error.errno == errno.EIO:
                    break
                raise
            if not chunk:
                break
            output += chunk
        assert process.returncode == (0 if mode == "success" else 1), (mode, output)
        assert termios.tcgetattr(slave) == original, (mode, "terminal not restored", output)
        if mode == "success":
            assert b"confirmed sequence=COMUNY (6 letters)" in output, output
            assert b"".join(re.findall(rb"TEST: press key=([A-Z])", output)) == b"COMUNY", output
        else:
            assert b"PASS:" not in output, (mode, output)
            assert fed <= 1, (mode, output)
        print(f"PASS: result terminal {mode}", flush=True)
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=5)
        os.close(master)
        os.close(slave)


if __name__ == "__main__":
    for case in ("success", "repeat", "cancel", "signal"):
        run_case(case)
