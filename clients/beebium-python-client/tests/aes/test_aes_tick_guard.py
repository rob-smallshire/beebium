# Copyright 2026 James Sargent <acheton1984@letterboxes.org>
#
# This file is part of AESulator, a plugin for Beebium.
#
# AESulator is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version. AESulator is distributed in the hope that it will
# be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
# You should have received a copy of the GNU General Public License along with AESulator.
# If not, see <https://www.gnu.org/licenses/>.


# AESulator: the Acorn ARM Evaluation System, a Beebium plugin.
# test_aes_tick_guard.py, a whole program's tick total, read by the debugger, against a recorded number
# version 2.3.1, 9 December 2026.

"""The emulator's ticks for one whole Tak(18,12,6), our AsTAK1t on the plugin's test disc, between
two breakpoints: the MOV R1,#18 that starts the call (&102C) and the instruction the BL returns to
(&103C). The tripwire sees only centisecond readings, so a one-tick change in a cycle's cost passes
it; here it moves the total by thousands. A regression guard on the emulator, not evidence about a
real board: the number is what this emulator charged on 2 Dec 2026, re-recorded for 2.2.0's
one-register LDM (5,464,479 before, on 19 Nov 2026)."""
import time

from aes_host import Aes, copy_test_disc

from beebium.client._proto import debugger_pb2 as pb

START, END = 0x102C, 0x103C  # AsTAK1t, read from the disc's binary (INF, a disassembly).
TICKS = 5_660_047  # Recorded 2 Dec 2026 (2.2.0's defaults) and the 1.01 ROM: the middle of
# six runs, 5,659,962 to 5,660,133.
# Refresh runs on its own clock (AesTiming, time.refresh_period 192 ticks), so where the call
# starts against it moves the total. Since 2.2.0 a refresh that lands on the internal cycle of a
# return by LDMFD SP!,{PC} nets 6 ticks, not 9 (AesTiming, the board's test 23), so the start decides how
# many do: the six runs spread over 171 ticks, in steps of 3. 300 either way allows 100 such
# refreshes; one tick more a call would add about 63,600.
REFRESH_SPREAD = 300
TAK = 7  # Tak(18,12,6), the program's own printed result.


def stopped(stub):
    return not stub.GetState(pb.Empty()).is_running


def test_tak_ticks(tmp_path):
    disc = copy_test_disc(tmp_path)
    with Aes(disc=disc) as aes:
        aes.boot(hooks=False)
        stub = aes.bbc._connection.coprocessor_debugger_stub
        for at in (START, END):
            assert stub.AddBreakpoint(pb.AddBreakpointRequest(start_address=at)).success
        aes.type("AsTAK1t\r")
        assert aes.run(lambda: stopped(stub), 30), aes.screen()
        first = stub.GetState(pb.Empty()).cycle_count
        assert {r.name: r.value for r in stub.GetCpuState(pb.Empty()).registers}["R15"] == START
        # A Run is refused while the host is stopped (test_aes_debugger.py), so the host runs too.
        aes.bbc.debugger.run()
        try:
            assert stub.Run(pb.RunRequest()).success
            end = time.monotonic() + 30
            while not stopped(stub) and time.monotonic() < end:
                time.sleep(0.01)
        finally:
            aes.bbc.debugger.stop()
        assert stopped(stub)
        second = stub.GetState(pb.Empty()).cycle_count
        regs = {r.name: r.value for r in stub.GetCpuState(pb.Empty()).registers}
    assert regs["R15"] == END and regs["R0"] == TAK
    assert abs((second - first) - TICKS) <= REFRESH_SPREAD, f"{second - first} ticks, recorded {TICKS}"
