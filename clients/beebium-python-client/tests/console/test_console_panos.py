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

"""The console on the 32016: Pandora, Panos, and Acorn's C compiler.

Panos, and each program it starts, sets where the machine's output goes and so
turns the copy to the serial port off. The preset's hard disc is the machine's
own copy.
"""

from __future__ import annotations

import pytest

from beebium.console.session import model_of_preset

HELLO = b'#include <stdio.h>\n\nmain()\n{\n    printf("Hello from the 32016\\n");\n    return 0;\n}\n'
BAD = b"main()\n{\n    int x;\n    x = 1;\n    return x +;\n}\n"
PRESET = "model-b-plus-32016-copro"


@pytest.fixture
def panos(launch, command, server_installation):
    if model_of_preset(server_installation, PRESET) is None:
        pytest.skip(f"the server has no {PRESET} preset")
    assert "Pandora" in launch("--preset", PRESET)
    status, catalogue = command("run", "*CAT")
    assert status == 0
    assert "Panos 1.40" in catalogue and catalogue.splitlines()[-1] == "*"
    status, start_up = command("run", "*Panos", "--prompt", "->", "--timeout", "120")
    assert status == 0
    assert "Panos 1.4 (c) Acorn 1986" in start_up
    return command


def test_compile_link_and_run_a_c_program(panos, tmp_path):
    (tmp_path / "hello.c").write_bytes(HELLO)
    (tmp_path / "bad.c").write_bytes(BAD)
    assert panos("put", str(tmp_path / "hello.c"), str(tmp_path / "bad.c"))[0] == 0

    status, output = panos("run", "cc dfs::0.hello", "--timeout", "600")
    assert status == 0
    assert output.splitlines()[1:] == ["Product:CC_NS32016, Version:cc version 1.6", "-> "]
    assert panos("run", "link dfs::0.hello c,pas", "--timeout", "600") == (0, "link dfs::0.hello c,pas\n-> \n")
    assert panos("run", "dfs::0.hello") == (0, "dfs::0.hello\nHello from the 32016\n-> \n")

    _, output = panos("run", "cc dfs::0.bad", "--timeout", "600")
    fault, caret, message, summary = output.splitlines()[2:6]
    assert fault == '*"dfs::0.bad-c", line 5:     return x +;'
    assert caret.strip() == "^"
    assert message == "expression syntax fault"
    assert summary.strip() == "1 error detected"
    assert "16_8FFFFE00" in panos("run", "show var cli$resultcode")[1]

    assert panos("get", "hello-rif", "hello-c", "--to", str(tmp_path / "back"))[0] == 0
    assert (tmp_path / "back" / "hello-c").read_bytes() == HELLO
    assert (tmp_path / "back" / "hello-rif").stat().st_size > 1000


def test_escape_and_break_stop_a_c_program(panos, tmp_path):
    (tmp_path / "loop.c").write_bytes(b"main()\n{\n    for (;;) ;\n}\n")
    assert panos("put", str(tmp_path / "loop.c"))[0] == 0
    assert panos("run", "cc dfs::0.loop", "--timeout", "600")[0] == 0
    assert panos("run", "link dfs::0.loop c,pas", "--timeout", "600")[0] == 0

    assert panos("run", "dfs::0.loop", "--timeout", "5")[0] == 2
    status, output = panos("escape")
    assert status == 0
    assert "Fatal event: Escape" in output and output.splitlines()[-1] == "-> "
    assert panos("run", ".echo back") == (0, ".echo back\nback\n-> \n")

    assert panos("run", "dfs::0.loop", "--timeout", "5")[0] == 2
    status, output = panos("break", "--ctrl")
    assert status == 0
    assert "Pandora" in output and output.splitlines()[-1] == "*"


def test_a_long_listing_and_a_command_file_arrive_complete(panos):
    status, output = panos("run", "cat adfs::0.$.PanosTests -full")
    assert status == 0
    lines = output.splitlines()
    assert lines[-2].startswith("16 files catalogued")
    assert len([line for line in lines if " bytes  " in line]) == 16

    # A command file prints a $ for each of its lines, and starts program after
    # program. Cut short, the machine waits, and nothing is lost.
    status, first = panos("run", "$.PanosTests.check", "--timeout", "2")
    assert status == 2
    status, rest = panos("read", "--timeout", "120")
    assert status == 0
    whole = first + rest
    assert "$ copy -help" in whole and "$ configure -help" in whole
    assert "Panos installation check completed" in rest
    assert rest.splitlines()[-1] == "-> "
