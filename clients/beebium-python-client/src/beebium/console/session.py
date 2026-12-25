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

"""One machine operated as a console: a line in, and everything it prints out."""

from __future__ import annotations

import json
import subprocess
import time
from collections.abc import Callable, Iterator
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path
from urllib.parse import urlparse
from urllib.request import url2pathname

from beebium.client import Beebium
from beebium.client.connection import Connection
from beebium.client.debugger import Watchpoint, WatchpointAction, WatchpointWrite
from beebium.client.disc import DriveState
from beebium.client.exceptions import BeebiumError, DiscError
from beebium.client.installation import DEFAULT_VARIANT, ServerInstallation
from beebium.client.system import ShutdownMode
from beebium.console import floppy
from beebium.console.record import ConsoleRecord, Transcript, console_dirpath
from beebium.console.stream import VduText
from beebium.ext.peripheral.rpc_serial import RpcSerial

# BASIC, Pandora, Panos, and the ARM Evaluation System.
PROMPTS = (">", "*", "->", "A*")

DEFAULT_TX_BUFFER = 65536

# Where the MOS sends characters: the variable OSBYTE 236 and *FX3 set, at this
# address in every MOS from 1.20 to 3.50. Bit 0 is the serial port.
_OUTPUT_DESTINATION_ADDRESS = 0x027C
_SERIAL_OUTPUT_BIT = 0x01
_COPY_GOES_OFF = f"write && (value & {_SERIAL_OUTPUT_BIT}) == 0"
# The server turns the copy back on at such a write, keeping the rest of what
# the program wrote, and lets the machine run on: the console never holds it.
_REARM_COPY = WatchpointAction(
    writes=(WatchpointWrite(_OUTPUT_DESTINATION_ADDRESS, expression=f"value | {_SERIAL_OUTPUT_BIT}"),),
    resume=True,
)

# The far end of the line runs at the machine's own rate. 8 is 19200 baud, the
# fastest; the MOS starts at 9600.
_TRANSMIT_RATE_COMMAND = {">": "*FX8,8", "*": "*FX8,8", "A*": "*FX8,8", "->": "star fx8,8"}

_POLL_SECONDS = 0.005  # host time
_SETTLE_SECONDS = 0.2  # emulated: how long a prompt stands before it is one
_STALL_SECONDS = 10.0  # host time without the machine's clock moving
# Emulated: how long keys are held for a Break, as the keyboard's own methods do.
_KEY_SETTLE_SECONDS = 0.002
_BREAK_HOLD_SECONDS = 0.02
_SHIFT_HOLD_SECONDS = 0.5  # the filing system reads SHIFT late in the reset
_RESET_SECONDS = 30.0  # host time for a Break to reach a prompt
_EJECT_SECONDS = 30.0  # host time for a drive's motor to stop


class ConsoleError(BeebiumError):
    """The console could not do what was asked."""


@dataclass(frozen=True)
class RunResult:
    """What a machine printed, and whether it came back to its prompt, or printed what was waited for."""

    data: bytes
    text: str
    at_prompt: bool


class Console:
    """A machine whose serial port the console holds, and its transcript.

    Panos and the programs it starts set the machine's output destination for
    themselves, and a Break resets it, so the serial copy that ``*FX3,1`` asks
    for does not last. While the console waits for output it therefore keeps a
    watchpoint on the MOS's variable: the machine stops at a write that turns
    the copy off, before it has printed anything more, and the console turns
    the copy back on and lets it run.
    """

    def __init__(self, bbc: Beebium, record: ConsoleRecord) -> None:
        self._bbc = bbc
        self._record = record
        if RpcSerial.EXTENSION_NAME not in bbc.extensions:
            raise ConsoleError("the machine has no rpc-serial; start it with --rpc-serial")
        self._serial = bbc.extensions[RpcSerial]
        self.transcript = Transcript(Path(record.transcript_filepath))

    # -- Finding and leaving a machine ----------------------------------------

    @classmethod
    def launch(
        cls,
        name: str,
        *,
        server: str | Path | None = None,
        model: str | None = None,
        preset: str | None = None,
        tx_buffer: int = DEFAULT_TX_BUFFER,
        server_args: list[str] | None = None,
        startup_timeout: float = 30.0,
    ) -> Console:
        """Start a machine that runs on when this process ends, and arm its serial copy.

        Without a ``model`` it is the preset's, or a Model B.
        """
        existing = ConsoleRecord.load(name)
        if existing is not None and _answers(existing.target):
            raise ConsoleError(f"{name!r} is already running at {existing.target}; stop it, or give another --name")
        installation = ServerInstallation.coerce(server) if server else ServerInstallation.default()
        variant = model or (model_of_preset(installation, preset) if preset else None) or DEFAULT_VARIANT
        args = ["--rpc-serial", f"tx_buffer={tx_buffer}", *(server_args or [])]
        bbc = Beebium.launch(
            server=installation, variant=variant, preset=preset, extra_args=args, startup_timeout=startup_timeout
        )
        try:
            console = cls(bbc, _record_of(bbc, name, launched=True))
            console.transcript.note(f"launched at {bbc.target}")
            console._wait_for_start_up()
            console.arm()
            bbc.detach()
        except BaseException:
            bbc.close()
            raise
        console._record.save()
        return console

    @classmethod
    def attach(cls, name: str, target: str) -> Console:
        """Use a machine that is already running with the rpc-serial extension."""
        bbc = Beebium.connect(target)
        console = cls(bbc, _record_of(bbc, name, launched=False))
        console._record.save()
        console.transcript.note(f"attached to {target}")
        console.arm()
        return console

    @classmethod
    def open(cls, name: str) -> Console:
        """The machine launched or attached to earlier under this name."""
        record = ConsoleRecord.load(name)
        if record is None:
            raise ConsoleError(f"there is no machine called {name!r}; launch or attach to one")
        try:
            if record.instance_uuid:
                bbc = Beebium(Connection(record.target, timeout=5.0), instance_uuid=record.instance_uuid)
            else:
                bbc = Beebium.connect(record.target)
        except BeebiumError as e:
            raise ConsoleError(f"{name!r} does not answer at {record.target}: {e}") from e
        return cls(bbc, record)

    def close(self) -> None:
        """Disconnect. The machine runs on."""
        self._bbc.close()

    def stop(self) -> None:
        """Shut the machine down."""
        response = self._bbc.system.request_shutdown(mode=ShutdownMode.GRACEFUL)
        if not response.accepted:
            raise ConsoleError("the server refused to shut down: another client is connected")
        self.transcript.note("stopped")
        self._record.remove()

    @property
    def record(self) -> ConsoleRecord:
        return self._record

    # -- Output ---------------------------------------------------------------

    def screen(self) -> str:
        """The text on the screen, without the cursor or blank lines."""
        return "\n".join(self._screen_lines())

    def run(
        self,
        line: str,
        *,
        prompt: str | None = None,
        until: str | None = None,
        wait: bool = True,
        timeout: float = 60.0,
    ) -> RunResult:
        """Type a line and return what the machine prints, up to its next prompt.

        Args:
            line: The line, without its RETURN. Typed exactly: CAPS LOCK is
                turned off first, and left off.
            prompt: What the machine prints when it is ready for another line,
                at the end of the line it is on. When None, the prompt that is
                on the screen now, alone at the start of its line; when None
                and ``until`` is given, no prompt.
            until: Text to wait for instead, or as well: the run ends as soon as
                it is in the output that follows the line typed.
            wait: False to return as soon as the line is given to the keyboard,
                with only what was already waiting.
            timeout: Emulated seconds to wait, from the end of typing.

        Returns:
            What arrived, from anything that was already waiting onwards. Its
            ``at_prompt`` is False if the time ran out, in which case
            :meth:`read` has the rest.
        """
        self._require_running()
        self._wait_for_reset()
        finished = _never
        if prompt is not None:
            finished = _new_prompt(prompt, at_end=True)
        elif until is None and wait:
            on_screen = self._prompt_on_screen()
            if on_screen is None:
                raise ConsoleError(
                    "there is no known prompt on the screen; say what to wait for with --prompt or --until. "
                    f"On the screen:\n{self.screen()}"
                )
            finished = _new_prompt(on_screen, at_end=False)
        if not self._is_copying():
            self.arm()
        if self._bbc.keyboard.get_lock_state().caps_lock:
            self._bbc.keyboard.tap_caps_lock()
        with self._held_copy() as keep:
            waiting = self._drain()
            self.transcript.note(f"typed {line!r}")
            self._bbc.keyboard.type(line + "\r")
            if not wait:
                keep()  # a program it starts may turn the copy off before the next command
                return _result(waiting, True)
            appeared = None if until is None else (lambda _everything, reply: until in _after_echo(reply))
            return self._collect(finished, timeout, waiting, keep, appeared=appeared)

    def escape(self, *, prompt: str | None = None, timeout: float = 60.0) -> RunResult:
        """Press ESCAPE, and return what the machine prints up to its prompt.

        Args:
            prompt: What to wait for at the bottom of the screen. When None,
                any prompt the console knows.
            timeout: Emulated seconds to wait for it.
        """
        self._require_running()
        with self._held_copy() as keep:
            waiting = self._drain()
            self.transcript.note("pressed ESCAPE")
            self._bbc.keyboard.press_escape()
            return self._collect(self._prompt_showing(prompt), timeout, waiting, keep)

    def press_break(
        self, *, ctrl: bool = False, shift: bool = False, prompt: str | None = None, timeout: float = 60.0
    ) -> RunResult:
        """Press Break, and return what the machine prints up to its prompt.

        Args:
            ctrl: Hold CTRL, for a hard reset.
            shift: Hold SHIFT, to start the disc's !BOOT.
            prompt: As for :meth:`escape`.
            timeout: As for :meth:`escape`.
        """
        self._require_running()
        keyboard = self._bbc.keyboard
        data = bytearray()
        keys = [name for name, held in (("CTRL", ctrl), ("SHIFT", shift), ("BREAK", True)) if held]
        showing = self._prompt_showing(prompt)
        with self._held_copy() as keep:
            data += self._drain()
            self.transcript.note(f"pressed {'-'.join(keys)}")
            # Not the keyboard's own Break methods: what the machine prints while
            # the keys are held, as the reset turns the copy off and on, is
            # collected here.
            try:
                if ctrl:
                    keyboard.ctrl_down()
                if shift:
                    keyboard.shift_down()
                data += self._run_for(_KEY_SETTLE_SECONDS)
                keyboard.break_down()
                try:
                    data += self._run_for(_BREAK_HOLD_SECONDS)
                finally:
                    keyboard.break_up()
                data += self._run_for(_KEY_SETTLE_SECONDS)
                if ctrl:
                    keyboard.ctrl_up()
                if shift:
                    data += self._run_for(_SHIFT_HOLD_SECONDS)
            finally:
                if ctrl:
                    keyboard.ctrl_up()
                if shift:
                    keyboard.shift_up()
            return self._collect(
                lambda reply: keyboard.typing_status().guest_ready and showing(reply), timeout, bytes(data), keep
            )

    def read(self, *, prompt: str | None = None, until: str | None = None, timeout: float = 0.0) -> RunResult:
        """What has arrived and not been read, without typing anything.

        Args:
            prompt: What to wait for, at the end of the bottom line of the
                screen. When None, any prompt the console knows, alone on it;
                when None and ``until`` is given, no prompt.
            until: Text to wait for instead, or as well: the read ends as soon
                as it is in what has arrived since the last command.
            timeout: Emulated seconds to wait. 0 returns what there is.
        """
        finished = _never if prompt is None and until is not None else self._prompt_showing(prompt)
        appeared = None if until is None else (lambda everything, _reply: until in everything.text)
        was_kept = self._find_hold() is not None
        with self._held_copy() as keep:
            waiting = self._drain()
            if timeout > 0:
                return self._collect(finished, timeout, waiting, keep, appeared=appeared)
            result = _result(waiting, False)
            at_prompt = finished(VduText())
            if was_kept and not at_prompt:
                keep()
            found = appeared is not None and appeared(_text(waiting), VduText())
            return RunResult(result.data, result.text, at_prompt or found)

    def arm(self) -> None:
        """Copy the machine's output to the serial port, at 19200 baud.

        The copy is set as ``*FX3,1`` sets it but not by typing, since Panos
        has no star commands at its prompt and undoes it. The rate is typed,
        if the machine is at a prompt that takes it; otherwise it stays as it is.
        """
        self._set_copying()
        prompt = self._prompt_on_screen()
        if prompt is None:
            return
        with self._held_copy() as keep:
            self._bbc.keyboard.type(_TRANSMIT_RATE_COMMAND[prompt] + "\r")
            result = self._collect(_new_prompt(prompt, at_end=False), 10.0, b"", keep)
        if not result.at_prompt:
            raise ConsoleError(f"the machine did not answer on the serial port. On the screen:\n{self.screen()}")

    # -- Files ----------------------------------------------------------------

    def put(self, files: dict[str, bytes]) -> None:
        """Write files, by DFS name, to the floppy in drive 0, or to the console's own.

        With drive 0 empty, the files go on the console's floppy, made for the
        purpose, and it goes in.
        """
        with self._floppy_out(writing=True) as floppy_filepath:
            floppy.put(floppy_filepath, files)

    def get(self, names: list[str]) -> dict[str, bytes]:
        """Read files, by DFS name, from the floppy in drive 0, or from the console's own."""
        with self._floppy_out() as floppy_filepath:
            return floppy.get(floppy_filepath, names)

    def remove(self, names: list[str]) -> None:
        """Delete files, by DFS name, from the floppy in drive 0, or from the console's own."""
        with self._floppy_out(writing=True) as floppy_filepath:
            floppy.remove(floppy_filepath, names)

    @contextmanager
    def _floppy_out(self, *, writing: bool = False) -> Iterator[Path]:
        """Take the floppy out of drive 0 for the host to use, and put it back.

        Yields the image's file: the one in the drive, or the console's own
        when the drive is empty.
        """
        self._require_running()
        drive = self._bbc.disc.drive(0)
        status = drive.status
        if status.disc is None:
            floppy_filepath = self._record.floppy_filepath
            if not writing and not floppy_filepath.exists():
                raise ConsoleError("drive 0 is empty and the console has no floppy yet; put a file first")
        else:
            if status.library_id:
                raise ConsoleError(
                    f"drive 0 holds the library disc {status.disc_name}, whose file the console cannot reach; "
                    "eject it, or save a copy of it and insert that"
                )
            floppy_filepath = _image_filepath(status.disc_url)
            if floppy_filepath is None or not floppy_filepath.is_file():
                raise ConsoleError(f"drive 0 holds {status.disc_name}, which is not a file the console can reach")
            if writing and status.write_protected:
                raise ConsoleError(f"the floppy in drive 0, {status.disc_name}, is write-protected")
            try:
                drive.eject()
            except DiscError as e:
                raise ConsoleError(str(e)) from e
            deadline = time.monotonic() + _EJECT_SECONDS
            while (status := drive.status).disc is not None:
                if status.state == DriveState.LOADED and status.write_failure:
                    raise ConsoleError(status.write_failure)
                if time.monotonic() > deadline:
                    drive.cancel_eject()
                    raise ConsoleError("drive 0 is still running; wait for the machine to finish with it")
                time.sleep(0.05)
        try:
            yield floppy_filepath
        finally:
            if floppy_filepath.exists():
                drive.insert(floppy_filepath)

    # -- The serial copy ------------------------------------------------------

    def _is_copying(self) -> bool:
        return bool(self._bbc.memory.address.peek[_OUTPUT_DESTINATION_ADDRESS] & _SERIAL_OUTPUT_BIT)

    def _set_copying(self) -> None:
        """Turn the copy on, and leave the machine running."""
        self._bbc.debugger.ensure_stopped()
        destination = self._bbc.memory.address.peek[_OUTPUT_DESTINATION_ADDRESS]
        self._bbc.memory.address.bus[_OUTPUT_DESTINATION_ADDRESS] = destination | _SERIAL_OUTPUT_BIT
        self._bbc.debugger.run()

    @contextmanager
    def _held_copy(self) -> Iterator[Callable[[], None]]:
        """Keep the copy on. Yields a function that keeps it so after the block.

        A watchpoint on the output destination does it: when a program turns
        the copy off, the server turns it back on at once and the machine runs
        on, so nothing it prints is lost and no one waits for the console.
        """
        address = _OUTPUT_DESTINATION_ADDRESS
        watchpoint = self._find_hold() or self._bbc.debugger.add_watchpoint(
            address, address + 1, "write", condition=_COPY_GOES_OFF, action=_REARM_COPY
        )
        kept = False

        def keep() -> None:
            nonlocal kept
            kept = True

        try:
            yield keep
        finally:
            if not kept:
                watchpoint.remove()

    def _find_hold(self) -> Watchpoint | None:
        return next(
            (
                w
                for w in self._bbc.debugger.list_watchpoints()
                if (w.start_address, w.condition, w.action)
                == (_OUTPUT_DESTINATION_ADDRESS, _COPY_GOES_OFF, _REARM_COPY)
            ),
            None,
        )

    def _drain(self) -> bytes:
        data = self._serial.receive()
        self.transcript.received(data)
        return data

    def _run_for(self, emulated_seconds: float) -> bytes:
        """Let the machine run on, and return what it prints meanwhile."""
        clock_hz = self._bbc.system.clock_speed_hz or 2_000_000
        until = self._bbc.debugger.cycle_count + int(emulated_seconds * clock_hz)
        deadline = time.monotonic() + _STALL_SECONDS
        data = b""
        while self._bbc.debugger.cycle_count < until:
            data += self._drain()
            if time.monotonic() > deadline:
                raise ConsoleError(f"the machine has made no progress for {_STALL_SECONDS:.0f} seconds")
            time.sleep(_POLL_SECONDS)
        return data

    def _collect(
        self,
        finished: Callable[[VduText], bool],
        timeout: float,
        waiting: bytes,
        keep: Callable[[], None],
        *,
        appeared: Callable[[VduText, VduText], bool] | None = None,
    ) -> RunResult:
        """Receive until the output has paused and ``finished`` says it has ended,
        or ``appeared`` says what was waited for has come, which it need not stop for.

        ``finished`` is given what has arrived since the call, without ``waiting``;
        ``appeared`` is given everything, and what has arrived since the call.
        """
        clock_hz = self._bbc.system.clock_speed_hz or 2_000_000
        data = bytearray(waiting)
        everything, reply = VduText(), VduText()
        everything.feed(waiting)
        typed_at: int | None = None
        last_arrival = last_cycles = self._bbc.debugger.cycle_count
        moved_at = time.monotonic()
        while True:
            state = self._bbc.debugger.get_state()
            arrived = self._drain()
            now = state.cycle_count
            if arrived:
                data += arrived
                everything.feed(arrived)
                reply.feed(arrived)
                last_arrival = now
            if appeared is not None and appeared(everything, reply):
                keep()  # what follows is still on its way
                return RunResult(bytes(data), everything.text, True)
            if now != last_cycles:
                last_cycles, moved_at = now, time.monotonic()
            if not state.is_running:
                keep()
                raise ConsoleError("something else has stopped the machine, a debugger perhaps")
            if time.monotonic() - moved_at > _STALL_SECONDS:
                keep()
                raise ConsoleError(f"the machine has made no progress for {_STALL_SECONDS:.0f} seconds")
            if typed_at is None:
                if self._bbc.keyboard.typing_status().idle:
                    typed_at = now
            elif not arrived and now - last_arrival >= _SETTLE_SECONDS * clock_hz and finished(reply):
                return RunResult(bytes(data), everything.text, True)
            elif now - typed_at > timeout * clock_hz:
                keep()
                return RunResult(bytes(data), everything.text, False)
            if not arrived:
                time.sleep(_POLL_SECONDS)

    # -- The screen -----------------------------------------------------------

    def _screen_lines(self) -> list[str]:
        lines = [line.rstrip() for line in self._bbc.video.screen_text(search="aligned").text.splitlines()]
        lines = [line for line in lines if line]
        if lines:
            lines[-1] = lines[-1].rstrip("_ ")  # the cursor, which flashes
        return [line for line in lines if line]

    def _prompt_showing(self, prompt: str | None) -> Callable[[VduText], bool]:
        """Whether the prompt ends the bottom line of the screen, or any the console knows is that line."""
        if prompt is None:
            return lambda _reply: self._screen_lines()[-1:] in [[p] for p in PROMPTS]
        return lambda _reply: any(line.endswith(prompt) for line in self._screen_lines()[-1:])

    def _prompt_on_screen(self) -> str | None:
        lines = self._screen_lines()
        return lines[-1] if lines and lines[-1] in PROMPTS else None

    def _wait_for_start_up(self) -> None:
        """Wait until the guest wants input and its screen has stopped changing."""
        self._bbc.wait_until_ready(ready_within=30.0)
        clock_hz = self._bbc.system.clock_speed_hz or 2_000_000
        seen, since = None, 0
        while True:
            now, lines = self._bbc.debugger.cycle_count, self._screen_lines()
            if lines != seen:
                seen, since = lines, now
            elif now - since > clock_hz:
                return
            time.sleep(0.05)

    def _wait_for_reset(self) -> None:
        """Let a Break finish: until it has, the copy may be turned off again."""
        deadline = time.monotonic() + _RESET_SECONDS
        while not self._bbc.keyboard.typing_status().guest_ready:
            if time.monotonic() > deadline:
                raise ConsoleError(f"the machine is not asking for input. On the screen:\n{self.screen()}")
            time.sleep(_POLL_SECONDS)

    def _require_running(self) -> None:
        if not self._bbc.debugger.is_running:
            raise ConsoleError("the machine is stopped, by a debugger perhaps")


def _new_prompt(prompt: str, *, at_end: bool) -> Callable[[VduText], bool]:
    """Whether the reply to a typed line ends with the prompt: at the end of the
    unfinished line, or alone on it.

    The line typed is echoed after the old prompt, so a new one is on a later line.
    """
    if at_end:
        return lambda reply: reply.line_count > 1 and reply.last_line.endswith(prompt)
    return lambda reply: reply.line_count > 1 and reply.last_line == prompt


def _never(_reply: VduText) -> bool:
    return False


def _after_echo(reply: VduText) -> str:
    """The reply to a typed line, without the line itself, which the machine echoes."""
    return reply.text.partition("\n")[2]


def _text(data: bytes) -> VduText:
    text = VduText()
    text.feed(data)
    return text


def _result(data: bytes, at_prompt: bool) -> RunResult:
    return RunResult(data, _text(data).text, at_prompt)


def _image_filepath(disc_url: str) -> Path | None:
    """The host file of a disc the DiscService names by URL, if it is one."""
    if disc_url.startswith("file://"):
        return Path(url2pathname(urlparse(disc_url).path))
    if disc_url.startswith("/"):
        return Path(disc_url)
    return None


def _record_of(bbc: Beebium, name: str, *, launched: bool) -> ConsoleRecord:
    return ConsoleRecord(
        name=name,
        target=bbc.target,
        instance_uuid=(bbc.instance_uuid or "") if launched else "",
        machine_dirpath=bbc.system.machine_dirpath,
        # Not in the machine's directory, which goes when an unsaved machine stops.
        transcript_filepath=str(console_dirpath() / f"{name}.transcript"),
    )


def model_of_preset(installation: ServerInstallation, preset: str) -> str | None:
    """The model a preset is for, if it is one the server lists."""
    command = [*installation.command(), "list-presets", "--all-models", "--json"]
    listing = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", check=False)
    rows = [json.loads(line) for line in listing.stdout.splitlines() if line.startswith("{")]
    return next((row["model"] for row in rows if row["id"] == preset and row.get("model")), None)


def _answers(target: str) -> bool:
    try:
        Connection(target, timeout=1.0).close()
    except BeebiumError:
        return False
    return True
