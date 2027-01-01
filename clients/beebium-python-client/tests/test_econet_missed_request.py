# Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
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

"""A request the file server misses is not lost (#400, #401).

Just after the Level 3 File Server has answered a save there is a short time in
which it takes no request: its guest reads the scout of a packet that arrives
then and declines it. On an Econet the scout goes unacknowledged and the client
sends it again. Here the client believes that its packet arrived: a Piconet has
acknowledged it on the wire, and over AUN the client's own emulated Econet has.
Unless the server offers the packet to its guest again, the client waits for a
reply that never comes and reports "No reply".

Two real servers on this host: the Level 3 File Server preset as station 254,
and a Model B as station 80. A BASIC program on the client saves a file and
asks for its catalogue entry, over and over, pausing for a random time between
requests, and stops at the first error. It saves a set of files several times
over, because it is after replacing a file that the server misses requests. Each
file holds the number of its save, so the disc shows afterwards whether the last
round was done.
"""

from __future__ import annotations

import shutil
import socket
import sys
import time
from collections.abc import Iterator
from pathlib import Path

import pytest
from oaknut.afs import AFS
from oaknut.basic import tokenise
from oaknut.dfs import ACORN_DFS_80T_SINGLE_SIDED, DFS

from beebium.client import Beebium
from beebium.client.pytest_plugin import LaunchBbc
from simulated_piconet import SimulatedPiconet

pytestmark = pytest.mark.slow

REPO_ROOT_DIRPATH = Path(__file__).parents[3]
FILE_SERVER_DISC_FILEPATH = REPO_ROOT_DIRPATH / "discs" / "library" / "l3fs-v1_26c.dat"

FILE_SERVER_STATION = 254
CLIENT_STATION = 80

#: The program saves files F1 to F<FILE_COUNT>, this many times over. Only
#: replacing a file provokes the fault, so the first pass provokes none.
FILE_COUNT = 30
PASS_COUNT = 5

#: Emulated seconds.
FILE_SERVER_BOOT_SECONDS = 120.0
CLIENT_BOOT_SECONDS = 10.0
COMMAND_SECONDS = 60.0
#: The saves and look-ups take about a minute. A client that gets no reply
#: gives up after about 25 and ends the program.
PROGRAM_SECONDS = 150.0

# OSFILE &00 saves the four bytes at &3000 as F<number>, and OSFILE &05 looks
# the file up. It ends with "DONE" or with the first error.
SAVE_PROGRAM = f"""\
10 DIM B% 17,Q% 7
20 ON ERROR PRINT:REPORT:PRINT " AT ";P%;" ";N%:PRINT "STOPPED":END
30 FOR P%=1 TO {PASS_COUNT}:FOR N%=1 TO {FILE_COUNT}
40 $Q%="F"+STR$(N%):!&3000=P%*256+N%
50 !B%=Q%:B%!2=0:B%!6=0:B%!10=&3000:B%!14=&3004
60 A%=0:X%=B%:Y%=B% DIV 256:CALL &FFDD
70 FOR I%=1 TO RND(300):NEXT
80 !B%=Q%:A%=5:CALL &FFDD
90 FOR I%=1 TO RND(300):NEXT
100 NEXT:NEXT
110 PRINT "DONE"
"""


def _free_udp_port() -> int:
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def _aun_args(own_port: int, peer_station: int, peer_port: int) -> list[str]:
    """One explicit peer, no map file and no discovery: nothing is announced
    on, or adopted from, the host's network."""
    return [
        "--aun",
        f"net=0:port={own_port}:map-file=none:discovery=off"
        f":map=0.{peer_station}@127.0.0.1@{peer_port}",
    ]


def _screen_lines(bbc: Beebium) -> list[str]:
    return [line.strip() for line in bbc.video.screen_text().text.splitlines() if line.strip()]


def _wait_for(bbc: Beebium, line: str, emulated_seconds: float) -> None:
    """Run until the last line on the screen is exactly `line`."""
    reached = bbc.run_until_or_timeout(
        lambda: _screen_lines(bbc)[-1:] == [line], emulated_seconds, chunk_seconds=0.25
    )
    bbc.debugger.ensure_running()
    assert reached, f"no {line!r} on the screen:\n" + "\n".join(_screen_lines(bbc))


@pytest.fixture
def save_program_disc_filepath(tmp_path: Path) -> Path:
    disc_filepath = tmp_path / "saves.ssd"
    with DFS.create_file(disc_filepath, ACORN_DFS_80T_SINGLE_SIDED, title="SAVES") as dfs:
        dfs.path("$.SAVES").write_bytes(
            tokenise(SAVE_PROGRAM), load_address=0xFFFF1900, exec_address=0xFFFF8023
        )
    return disc_filepath


@pytest.fixture
def file_server_disc_filepath(tmp_path: Path) -> Path:
    disc_filepath = tmp_path / "server.dat"
    for suffix in (".dat", ".dsc"):  # the image and its geometry
        shutil.copy(FILE_SERVER_DISC_FILEPATH.with_suffix(suffix), disc_filepath.with_suffix(suffix))
    return disc_filepath


@pytest.fixture(params=["piconet", "aun"])
def transport_args(request: pytest.FixtureRequest) -> Iterator[tuple[list[str], list[str]]]:
    """The Econet arguments of the file server and of the client."""
    server_port, client_port = _free_udp_port(), _free_udp_port()
    client_args = _aun_args(client_port, FILE_SERVER_STATION, server_port)
    if request.param == "aun":
        yield _aun_args(server_port, CLIENT_STATION, client_port), client_args
        return
    if sys.platform == "win32":
        pytest.skip("the simulated Piconet needs a pseudo-terminal")
    with SimulatedPiconet(server_port, CLIENT_STATION, client_port) as piconet:
        yield ["--piconet", f"device_path={piconet.device_path}"], client_args


def test_every_request_to_a_busy_file_server_is_answered(
    launch_bbc: LaunchBbc,
    beebium_roms_dirpath: Path,
    transport_args: tuple[list[str], list[str]],
    file_server_disc_filepath: Path,
    save_program_disc_filepath: Path,
) -> None:
    server_econet_args, client_econet_args = transport_args
    file_server = launch_bbc(
        preset="model-b-l3fs-aun",
        extra_args=[
            "--scsi-hdd", f"id=disc:image={file_server_disc_filepath}",
            *server_econet_args,
        ],
        startup_timeout=30.0,
    )
    assert file_server.run_until_or_timeout(
        lambda: "Ready" in file_server.video.screen_text().text,
        FILE_SERVER_BOOT_SECONDS,
        chunk_seconds=1.0,
    ), "the file server did not reach 'Starting - Ready'"
    file_server.debugger.ensure_running()

    client = launch_bbc(
        extra_args=[
            "--fdc", "acorn-1770",
            "--sideways", f"slot=13:type=rom:image={beebium_roms_dirpath / 'acorn-dfs_2_26.rom'}",
            "--sideways", f"slot=14:type=rom:image={beebium_roms_dirpath / 'acorn-anfs_4_18.rom'}",
            "--floppy", f"0:{save_program_disc_filepath}",
            "--station", str(CLIENT_STATION),
            *client_econet_args,
        ],
        startup_timeout=30.0,
    )
    _wait_for(client, ">", CLIENT_BOOT_SECONDS)
    for command in ("*DISC", 'LOAD "SAVES"', "*NET", f"*I AM 0.{FILE_SERVER_STATION} SYST"):
        client.keyboard.type(command + "\r")
        time.sleep(0.5)  # until the prompt on the screen is no longer the last one
        _wait_for(client, ">", COMMAND_SECONDS)

    client.keyboard.type("RUN\r")
    client.run_until_or_timeout(
        lambda: {"DONE", "STOPPED"} & set(_screen_lines(client)), PROGRAM_SECONDS, chunk_seconds=1.0
    )
    screen = "\n".join(_screen_lines(client))
    handshake = file_server.econet.status.handshake
    assert "DONE" in screen.splitlines(), screen
    assert handshake.frames_redelivered > 0, "no request was missed, so this run tested nothing"

    file_server.close()  # which writes the disc image
    with AFS.from_file(file_server_disc_filepath) as afs:
        saved = {n: (afs.root / f"F{n}").read_bytes() for n in range(1, FILE_COUNT + 1)}
    assert saved == {
        n: (PASS_COUNT * 256 + n).to_bytes(4, "little") for n in range(1, FILE_COUNT + 1)
    }
