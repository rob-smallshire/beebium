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

"""What every Acorn 32016 Co-Processor test shares: the server under test and the host's ROM folder,
taken from Beebium's own test options and handed to ns32016_host. Beebium's own conftest.py gives
every test a private user folder. The paths go to ns32016_host, never into os.environ, because
these tests run in the same pytest process as the rest of the suite.
"""
import os
from pathlib import Path

from beebium.client.installation import ServerInstallation

_PLUGIN_DIRPATH = Path(__file__).resolve().parents[4] / "src" / "extensions" / "acorn-32016-coprocessor"


def _server_filepath(config):
    """--beebium-server, as Beebium's tests take it, or the server they would launch."""
    server = config.getoption("--beebium-server")
    if server:
        # absolute(), not resolve(): a model link names the model the multi-call server runs.
        return Path(server).absolute()
    try:
        return ServerInstallation.default().executable_filepath("model-b")
    except Exception:
        return None


def _rom_dirpath(config):
    """--beebium-rom-dir, then BEEBIUM_ROM_DIR, then the checkout's roms/."""
    rom_dirpath = config.getoption("--beebium-rom-dir") or os.environ.get("BEEBIUM_ROM_DIR")
    return Path(rom_dirpath).absolute() if rom_dirpath else _PLUGIN_DIRPATH.parents[2] / "roms"


def pytest_configure(config):
    """Runs before the tests use ns32016_host's paths."""
    import ns32016_host

    ns32016_host.configure(_server_filepath(config), _rom_dirpath(config))
