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

"""An open SCSI bus-event stream does not hold up the server's shutdown (#354).

The stream's handler waited for a bus event, and with the bus idle none came,
so the server waited on it and the client killed it after five seconds.
"""

from __future__ import annotations

import threading
import time
from pathlib import Path

import pytest

from beebium.client import Beebium
from beebium.client.exceptions import ServerNotFoundError
from beebium.ext.peripheral.acorn_scsi import AcornScsi


def test_close_with_a_bus_event_stream_open_shuts_down_gracefully(
    beebium_server_filepath: Path | None, capsys: pytest.CaptureFixture[str]
) -> None:
    try:
        bbc = Beebium.launch(server=beebium_server_filepath, extra_args=["--acorn-scsi"])
    except ServerNotFoundError as e:
        pytest.skip(str(e))
    events = bbc.extensions[AcornScsi].watch_bus_events()
    opened = threading.Event()

    def watch() -> None:
        opened.set()
        try:
            for _ in events:
                pass
        except Exception:
            pass  # the call ends when the server goes

    watcher = threading.Thread(target=watch, daemon=True)
    watcher.start()
    opened.wait(5)
    time.sleep(0.5)  # the bus is idle: no ADFS, no disc

    start = time.monotonic()
    bbc.close()
    elapsed = time.monotonic() - start
    watcher.join(5)

    assert "ignored a shutdown request" not in capsys.readouterr().err
    assert elapsed < 4.0
