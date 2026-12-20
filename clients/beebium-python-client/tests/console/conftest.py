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

"""A console for each test, its records in a directory of the test's own."""

from __future__ import annotations

import pytest

from beebium.client.exceptions import ServerNotFoundError
from beebium.console.cli import main
from beebium.console.record import ConsoleRecord
from beebium.console.session import Console


@pytest.fixture(autouse=True)
def console_records(tmp_path_factory, monkeypatch):
    """Also stops any machine a test leaves running: a console's outlive the process."""
    monkeypatch.setenv("BEEBIUM_CONSOLE_DIRPATH", str(tmp_path_factory.mktemp("console")))
    yield
    if ConsoleRecord.load("default") is not None:
        console = Console.open("default")
        try:
            console.stop()
        finally:
            console.close()


@pytest.fixture
def command(capsys):
    """Runs beebium-console in this process: command("run", "PRINT 1") -> (status, stdout)."""

    def run(*argv: str) -> tuple[int, str]:
        status = main(list(argv))
        output = capsys.readouterr()
        print(f"$ {' '.join(argv)}\n{output.out}{output.err}[{status}]")  # for a failure's report
        capsys.readouterr()
        return status, output.out

    return run


@pytest.fixture
def launch(command, server_installation):
    """Launches a machine, ten times as fast as a real one, and returns its start-up screen."""

    def start(*argv: str, server_args: tuple[str, ...] = ()) -> str:
        try:
            server_filepath = server_installation.executable_filepath()
        except ServerNotFoundError as e:
            pytest.skip(str(e))
        status, screen = command("launch", "--server", str(server_filepath), *argv, "--", "--speed", "10", *server_args)
        assert status == 0
        return screen

    return start
