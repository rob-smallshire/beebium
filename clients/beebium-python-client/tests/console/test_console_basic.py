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


def test_files_go_on_either_side_of_the_floppy_the_machine_was_given(launch, command, tmp_path):
    from oaknut import dfs

    image_filepath = tmp_path / "work.dsd"
    with dfs.DFS.create_file(image_filepath, dfs.ACORN_DFS_80T_DOUBLE_SIDED_INTERLEAVED, title="WORK"):
        pass
    launch("--model", "model-b-plus", server_args=("--floppy", f"0:{image_filepath}"))
    (tmp_path / "zmach.c").write_bytes(b"int main() { return 0; }\n")
    (tmp_path / "zmach.h").write_bytes(b"#define Z 1\n")
    assert command("put", str(tmp_path / "zmach.c"), "--as", "::2.zmach-c") == (0, ":2.c.zmach\n")
    assert command("put", str(tmp_path / "zmach.h")) == (0, "h.zmach\n")
    assert "c.zmach" in command("run", "*INFO :2.*.*")[1]
    assert "h.zmach" in command("run", "*INFO :0.*.*")[1]
    assert command("get", "::2.zmach-c", "--to", str(tmp_path / "back"))[0] == 0
    assert (tmp_path / "back" / "zmach-c").read_bytes() == b"int main() { return 0; }\n"
    assert command("rm", ":2.c.zmach")[0] == 0
    assert command("get", "::2.zmach-c", "--to", str(tmp_path / "back"))[0] == 1
    assert command("get", "zmach-h", "--to", str(tmp_path / "back"))[0] == 0
    # The machine's own disc, changed, and back in its drive.
    with Beebium.connect(ConsoleRecord.load("default").target) as bbc:
        assert bbc.disc.drive(0).status.disc_name == "work.dsd"
    with dfs.DFS.from_file(image_filepath) as disc:
        assert disc.path("h.zmach").read_bytes() == b"#define Z 1\n"


def test_a_prompt_given_ends_a_line_whatever_comes_before_it(launch, command):
    launch()
    # The old prompt rule would wait for "ready" alone on its line.
    status, output = command("run", 'PRINT"T1 ready";:A$=GET$', "--prompt", "ready")
    assert status == 0
    assert output.splitlines()[-1] == "T1 ready"
    assert command("escape")[0] == 0


def test_until_returns_when_the_text_appears(launch, command):
    launch()
    status, output = command("run", 'PRINT"T1 ready":A$=GET$', "--until", "T1 ready")
    assert status == 0
    assert "T1 ready" in output.splitlines()
    assert command("escape")[0] == 0
    # The line typed, echoed, is not what is waited for.
    assert command("run", 'PRINT"x"', "--until", "PRINT", "--timeout", "1")[0] == 2


def test_no_wait_returns_at_once_and_read_waits_for_the_text(launch, command):
    launch()
    assert command("run", "--no-wait", 'T%=TIME:REPEAT:UNTILTIME>T%+300:PRINT"LATER":A$=GET$') == (0, "")
    assert command("read", "--until", "NEVER", "--timeout", "0.5")[0] == 2
    status, output = command("read", "--until", "LATER")
    assert status == 0
    assert "LATER" in output.splitlines()
    assert command("escape")[0] == 0


def test_a_program_that_turns_the_copy_off_after_no_wait_runs_on(launch, command):
    # The program turns the copy off once the command has returned. The
    # console's watchpoint turns it back on there and the machine never stops.
    launch()
    line = 'T%=TIME:REPEAT:UNTILTIME>T%+100:OSCLI"FX3,0":PRINT"AFTER"'
    assert command("run", line, "--no-wait")[0] == 0
    with Beebium.connect(ConsoleRecord.load("default").target) as bbc:
        time.sleep(1)  # about ten emulated seconds: the program has turned the copy off
        assert bbc.debugger.is_running
        assert bbc.memory.address.peek[0x027C] & 1
    status, rest = command("read", "--until", "AFTER", "--timeout", "30")
    assert status == 0
    assert "AFTER" in rest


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
    # The first read holds whatever arrived before the keyboard fell idle, which
    # depends on the host's speed, but not the whole listing.
    assert "LINE 100" not in first
    assert rest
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
