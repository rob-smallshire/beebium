# Copyright 2026 Robert Smallshire <robert@smallshire.org.uk>
#
# This file is part of Beebium.
#
# Beebium is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. Beebium is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with Beebium.
# If not, see <https://www.gnu.org/licenses/>.

"""A server can always be asked to stop, whatever the machine is doing.

These tests drive the real server executable, because the property under test
is a property of the process: an operating-system shutdown request must be
honoured even when the emulation loop is not running -- when the machine is
paused at its first instruction awaiting Run(), paused by the debugger, or has
not been started at all because the server is still waiting for RETURN.

The shutdown request is whatever the platform actually delivers: SIGTERM on
POSIX, a console CTRL_BREAK event on Windows (which needs the server in its own
process group, hence the creation flag).
"""

from __future__ import annotations

import os
import signal
import socket
import subprocess
import sys
import time
from collections.abc import Callable
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.exceptions import ServerNotFoundError
from beebium.client.server import ServerProcess

pytestmark = pytest.mark.smoke

# Generous enough that a loaded CI runner does not produce a false failure,
# short enough that a genuine hang (which lasts forever) is still caught.
SHUTDOWN_TIMEOUT_SECONDS = 15.0

STARTUP_TIMEOUT_SECONDS = 20.0


@pytest.fixture
def server_command(mos_filepath: Path, beebium_server_filepath: Path | None) -> list[str]:
    """The command these tests spawn directly. On Windows it is beebium-server
    with the model as its first argument (see ServerInstallation.command)."""
    try:
        process = ServerProcess(mos_filepath=mos_filepath, server=beebium_server_filepath)
        return process.installation.command(process.variant)
    except ServerNotFoundError as e:
        pytest.skip(str(e))


def _free_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("", 0))
        s.listen(1)
        return int(s.getsockname()[1])


def _spawn(
    server_command: list[str], mos_filepath: Path, port: int, wait_mode: str, *extra_args: str
):
    """Start a server in its own process group, with stdin not a terminal."""
    command = [
        *server_command,
        "start",
        "--mos",
        str(mos_filepath),
        "--port",
        str(port),
        f"--wait={wait_mode}",
        *extra_args,
    ]
    creation_flags = subprocess.CREATE_NEW_PROCESS_GROUP if sys.platform == "win32" else 0
    return subprocess.Popen(
        command,
        stdin=subprocess.PIPE,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        creationflags=creation_flags,
    )


def _wait_until_listening(process: subprocess.Popen, port: int) -> None:
    deadline = time.monotonic() + STARTUP_TIMEOUT_SECONDS
    while time.monotonic() < deadline:
        if process.poll() is not None:
            pytest.fail(f"Server exited during startup with code {process.returncode}")
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.settimeout(0.25)
            if s.connect_ex(("127.0.0.1", port)) == 0:
                return
        time.sleep(0.1)
    pytest.fail(f"Server did not listen on port {port} within {STARTUP_TIMEOUT_SECONDS}s")


def _request_shutdown(process: subprocess.Popen) -> None:
    """Ask the process to stop the way the operating system does."""
    if sys.platform == "win32":
        os.kill(process.pid, signal.CTRL_BREAK_EVENT)
    else:
        process.send_signal(signal.SIGTERM)


def _assert_stops(process: subprocess.Popen, description: str) -> None:
    """Require the process to exit of its own accord; kill it if it does not."""
    try:
        process.wait(timeout=SHUTDOWN_TIMEOUT_SECONDS)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait(timeout=5.0)
        pytest.fail(
            f"{description}: server ignored the shutdown request for "
            f"{SHUTDOWN_TIMEOUT_SECONDS}s and had to be killed"
        )


def test_stops_when_paused_awaiting_run(server_command: list[str], mos_filepath: Path) -> None:
    """--wait=api pauses at the first instruction; it must still be stoppable.

    This is the default wait mode whenever stdin is not a terminal, which is
    how graphical front ends and test harnesses launch servers. A server that
    has not yet been told to run must still be able to be told to stop.
    """
    port = _free_port()
    process = _spawn(server_command, mos_filepath, port, "api")
    try:
        _wait_until_listening(process, port)
        _request_shutdown(process)
        _assert_stops(process, "paused awaiting Run()")
    finally:
        if process.poll() is None:
            process.kill()


def test_stops_when_waiting_for_return(server_command: list[str], mos_filepath: Path) -> None:
    """--wait=cli blocks before the emulation loop exists; still stoppable.

    Nothing is ever written to the server's stdin here, so the wait is only
    ended by the shutdown request.
    """
    port = _free_port()
    process = _spawn(server_command, mos_filepath, port, "cli")
    try:
        _wait_until_listening(process, port)
        _request_shutdown(process)
        _assert_stops(process, "waiting for RETURN")
    finally:
        if process.poll() is None:
            process.kill()


def test_stops_when_paused_by_debugger(server_command: list[str], mos_filepath: Path) -> None:
    """A machine stopped by the debugger must still be stoppable.

    This is the case that orphaned servers in practice: a test fixture leaves
    the machine stopped, and teardown's shutdown request then goes unheard.
    """
    port = _free_port()
    process = _spawn(server_command, mos_filepath, port, "api")
    try:
        _wait_until_listening(process, port)
        with Beebium.connect(target=f"localhost:{port}") as bbc:
            bbc.debugger.ensure_running()
            time.sleep(0.5)  # Let the emulation loop actually get going.
            bbc.debugger.stop()
            assert not bbc.debugger.is_running
        _request_shutdown(process)
        _assert_stops(process, "paused by the debugger")
    finally:
        if process.poll() is None:
            process.kill()


def test_stops_while_running(server_command: list[str], mos_filepath: Path) -> None:
    """The unpaused case, as a control: this worked before and must keep working."""
    port = _free_port()
    process = _spawn(server_command, mos_filepath, port, "api")
    try:
        _wait_until_listening(process, port)
        with Beebium.connect(target=f"localhost:{port}") as bbc:
            bbc.debugger.ensure_running()
            time.sleep(0.5)
            assert bbc.debugger.is_running
        _request_shutdown(process)
        _assert_stops(process, "running")
    finally:
        if process.poll() is None:
            process.kill()


def _hold_pointer_events(bbc: Beebium) -> object:
    """A stream from the client, which the server sits reading."""
    sequence = bbc.pointer.move_to(10, 10)
    while bbc.pointer.status().last_sequence != sequence:
        time.sleep(0.02)
    return bbc.pointer


def _hold(stream) -> object:
    """A stream from the server, open once its first message has come."""
    next(stream)
    return stream


@pytest.mark.parametrize(
    "open_stream",
    [
        pytest.param(lambda bbc: _hold(bbc.pointer.watch_status()), id="pointer-status"),
        pytest.param(_hold_pointer_events, id="pointer-events"),
        pytest.param(lambda bbc: _hold(bbc.econet.watch_status()), id="econet-status"),
        pytest.param(lambda bbc: _hold(bbc.keyboard.watch_typing_status()), id="typing-status"),
    ],
)
def test_stops_while_a_client_holds_a_stream_open(
    server_command: list[str], mos_filepath: Path, open_stream: Callable[[Beebium], object]
) -> None:
    """A client that stays connected must not keep the server alive."""
    port = _free_port()
    process = _spawn(server_command, mos_filepath, port, "api", "--amx-mouse")
    try:
        _wait_until_listening(process, port)
        with Beebium.connect(target=f"localhost:{port}") as bbc:
            bbc.debugger.ensure_running()
            stream = open_stream(bbc)
            _request_shutdown(process)
            _assert_stops(process, "a client holding a stream open")
            del stream
    finally:
        if process.poll() is None:
            process.kill()
