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

"""The console on a Model B: a line in, and everything it prints out."""

from __future__ import annotations

import subprocess
import sys
import time

from beebium.client import Beebium
from beebium.console.record import ConsoleRecord


def _press_break() -> None:
    """Break pressed by someone else, at the machine's own window perhaps."""
    with Beebium.connect(ConsoleRecord.load("default").target) as bbc:
        bbc.keyboard.press_break()


def test_a_command_returns_what_it_printed_and_the_prompt(launch, command):
    assert "BBC Computer 32K" in launch()
    assert command("run", "PRINT 2+2") == (0, "PRINT 2+2\n         4\n>\n")
    # Typed as given, though the machine starts with CAPS LOCK on.
    assert command("run", 'PRINT "Mixed Case"')[1].splitlines()[1] == "Mixed Case"


def test_output_longer_than_the_screen_is_complete_and_in_order(launch, command):
    launch()
    status, output = command("run", 'FORI%=1TO200:PRINT"LINE ";I%:NEXT')
    assert status == 0
    assert output.splitlines()[1:] == [f"LINE {i}" for i in range(1, 201)] + [">"]
    _, screen = command("screen")
    assert "LINE 200" in screen.splitlines() and "LINE 100" not in screen.splitlines()


def test_run_works_after_a_break(launch, command):
    launch()
    _press_break()  # which turns the copy to the serial port off
    assert command("run", "PRINT 6*7") == (0, "PRINT 6*7\n        42\n>\n")


def test_a_break_while_a_program_runs_is_seen(launch, command):
    launch()
    assert command("run", "REPEAT:UNTIL0", "--timeout", "1")[0] == 2
    _press_break()
    status, output = command("read", "--timeout", "10")
    assert status == 0
    assert "BBC Computer" in output and output.splitlines()[-1] == ">"
    assert command("run", "PRINT 1")[0] == 0


def test_escape_stops_a_program_and_returns_what_it_had_printed(launch, command):
    launch()
    assert command("run", 'REPEAT:PRINT"round":UNTIL0', "--timeout", "1")[0] == 2
    status, output = command("escape")
    assert status == 0
    assert "round" in output.splitlines()
    assert output.splitlines()[-3:] == ["", "Escape", ">"]
    assert command("run", "PRINT 1")[0] == 0


def test_break_stops_a_program_that_ignores_escape(launch, command):
    launch()
    command("run", "*FX229,1")  # ESCAPE is an ordinary key
    assert command("run", "REPEAT:UNTIL0", "--timeout", "1")[0] == 2
    assert command("escape", "--timeout", "1")[0] == 2
    status, output = command("break")
    assert status == 0
    assert "BBC Computer" in output and output.splitlines()[-1] == ">"
    assert command("run", "PRINT 1") == (0, "PRINT 1\n         1\n>\n")


def test_ctrl_break_is_a_hard_reset(launch, command):
    launch()
    last_reset = "PRINT ?&28D"  # 0 after Break, 2 after CTRL-Break
    assert command("break")[0] == 0
    assert command("run", last_reset)[1].split()[-2] == "0"
    assert command("break", "--ctrl")[0] == 0
    assert command("run", last_reset)[1].split()[-2] == "2"


def test_shift_break_starts_the_disc(launch, command, tmp_path):
    launch("--model", "model-b-plus")
    (tmp_path / "boot").write_bytes(b"PRINT 6*7\r")
    assert command("put", str(tmp_path / "boot"), "--as", "$.!BOOT")[0] == 0
    assert command("run", "*OPT 4,3")[0] == 0  # EXEC it
    status, output = command("break", "--shift")
    assert status == 0
    assert "        42" in output.splitlines()
    assert "        42" not in command("break")[1].splitlines()


def test_files_go_on_and_off_the_floppy(launch, command, tmp_path):
    launch("--model", "model-b-plus")
    (tmp_path / "chess.h").write_bytes(b"#define SIZE 8\n")
    (tmp_path / "big").write_bytes(bytes(250_000))
    assert command("put", str(tmp_path / "chess.h")) == (0, "h.chess\n")
    assert command("put", str(tmp_path / "big"))[0] == 1  # and the floppy goes back in
    assert "h.chess" in command("run", "*INFO *.*")[1]
    assert command("get", "chess-h", "--to", str(tmp_path / "back"))[0] == 0
    assert (tmp_path / "back" / "chess-h").read_bytes() == b"#define SIZE 8\n"
    assert command("rm", "chess-h")[0] == 0
    assert command("get", "chess-h", "--to", str(tmp_path / "back"))[0] == 1


def test_the_master_128(launch, command):
    assert "Acorn MOS" in launch("--model", "master-128")
    assert command("run", "PRINT 2+2") == (0, "PRINT 2+2\n         4\n>\n")
    assert command("run", "REPEAT:UNTIL0", "--timeout", "1")[0] == 2
    assert command("break")[0] == 0


def test_a_time_out_gives_what_arrived_and_read_gives_the_rest(launch, command):
    launch()
    status, first = command("run", 'PRINT"EARLY":T%=TIME:REPEAT:UNTILTIME>T%+500:PRINT"LATE"', "--timeout", "1")
    assert status == 2
    assert first.splitlines()[1:] == ["EARLY"]
    status, rest = command("read", "--timeout", "20")
    assert status == 0
    assert rest.splitlines() == ["LATE", ">"]
    assert command("read") == (0, "")


def test_output_waits_in_the_machine_when_the_buffer_is_full(launch, command):
    launch("--tx-buffer", "100")
    _, first = command("run", 'FORI%=1TO100:PRINT"LINE ";I%:NEXT', "--timeout", "0")
    with Beebium.connect(ConsoleRecord.load("default").target) as bbc:
        assert bbc.debugger.is_running
        time.sleep(1)  # ten emulated seconds, unread
    status, rest = command("read", "--timeout", "30")
    assert status == 0
    assert len(first) < 100
    # The time may run out in the middle of a line.
    listing = "".join(f"LINE {i}" for i in range(1, 101))
    assert (first + rest).replace("\n", "") == f'FORI%=1TO100:PRINT"LINE ";I%:NEXT{listing}>'


def test_raw_output_keeps_the_vdu_codes(launch):
    launch()
    run = [sys.executable, "-m", "beebium.console.cli", "run", "--raw", "VDU 7"]
    # In a process of its own, which also shows that the machine is not this one's.
    assert subprocess.run(run, capture_output=True, check=True).stdout == b"VDU 7\n\r\x07>"


def test_the_transcript_has_the_lines_typed_and_the_bytes_received(launch, command):
    launch()
    command("run", "PRINT 2+2")
    with open(ConsoleRecord.load("default").transcript_filepath, "rb") as file:
        transcript = file.read()
    assert b"typed 'PRINT 2+2' ]]\nPRINT 2+2\n\r         4\n\r>" in transcript


def test_stop_shuts_the_machine_down(launch, command):
    launch()
    target = ConsoleRecord.load("default").target
    assert command("stop")[0] == 0
    assert ConsoleRecord.load("default") is None
    status, _ = command("attach", "--port", target.rpartition(":")[2])
    assert status == 1


def test_errors_are_not_mistaken_for_a_time_out(launch, command):
    assert command("run", "PRINT 1")[0] == 1  # no machine
    launch()
    assert command("launch")[0] == 1  # already running
    assert command("run", 'CLS:INPUT"NAME",N$', "--timeout", "1")[0] == 2
    assert command("run", "FRED")[0] == 1  # no prompt on the screen
    assert command("run", "FRED", "--prompt", ">")[0] == 0


def test_attach_uses_a_machine_someone_else_started(command, server_installation):
    with Beebium.launch(server=server_installation, extra_args=["--rpc-serial", "--speed", "10"]) as bbc:
        bbc.wait_until_ready()
        assert command("attach", "--port", bbc.target.rpartition(":")[2])[0] == 0
        assert command("run", "PRINT 2+2") == (0, "PRINT 2+2\n         4\n>\n")
    ConsoleRecord.load("default").remove()
