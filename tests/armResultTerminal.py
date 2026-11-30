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


def run_case(mode, word="común", count=6, expected_word="COMUN", expected_keys="COMUNU"):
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
        ["bin/armResultPeer", "/dev/null", word, str(count)],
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
            expected_sequence = expected_keys.encode()
            assert f"confirmed sequence={expected_keys} ({len(expected_keys)} letters)".encode() \
                in output, output
            assert b"".join(re.findall(rb"TEST: press key=([A-Z])", output)) \
                == expected_sequence, output
            transition = output.index(b"numeric mode active: QWERTYUIOP -> 0123456789")
            assert output.count(b"numeric mode active:") == 1, output
            assert f"TYPING: {expected_word}\r\n".encode() in output[:transition], output
            assert f"TYPING: {expected_word} {count}\r\n".encode() in output[transition:], output
            assert f"RESULT: {expected_word} {count}\r\n".encode() in output, output
        else:
            assert b"PASS:" not in output, (mode, output)
            assert b"RESULT:" not in output, (mode, output)
            assert b"numeric mode active:" not in output, (mode, output)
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
    run_case("success", word="q", count=10, expected_word="Q", expected_keys="QWQ")
