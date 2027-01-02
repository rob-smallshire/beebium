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

"""Main Beebium client class."""

from __future__ import annotations

import contextlib
import time
import uuid
from collections.abc import Iterator, Mapping
from pathlib import Path

import grpc

import beebium.client as beebium
from beebium.client._proto.protocol_fingerprint import PROTOCOL_FINGERPRINT
from beebium.client._repr import facade_repr, read_or_unavailable
from beebium.client.audio import Audio
from beebium.client.basic import Basic
from beebium.client.cassette import Cassette
from beebium.client.connection import Connection
from beebium.client.controller import Controllers
from beebium.client.cpu import CPU
from beebium.client.crtc import Crtc
from beebium.client.debugger import Debugger, ExecutionState, wall_timeout_for
from beebium.client.disc import Disc
from beebium.client.econet import Econet
from beebium.client.econet_transport import EconetTransport
from beebium.client.exceptions import (
    BeebiumError,
    DebuggerError,
    ProtocolMismatchError,
    ScreenExpectTimeout,
)
from beebium.client.exceptions import (
    ConnectionError as BeebiumConnectionError,
)
from beebium.client.extension_rpc import ExtensionChannel
from beebium.client.extension_ui import ExtensionUi
from beebium.client.extensions import Extensions
from beebium.client.indicators import Indicators
from beebium.client.installation import ServerInstallation
from beebium.client.keyboard import Keyboard
from beebium.client.latch import AddressableLatch
from beebium.client.library import Library
from beebium.client.memory import Memory
from beebium.client.nvram import (
    NvramStore,
    NvramValue,
    get_store,
    set_bytes,
    set_configuration,
)
from beebium.client.pointer import Pointer
from beebium.client.real_time_clock import RealTimeClock
from beebium.client.serial import Serial
from beebium.client.server import ServerProcess
from beebium.client.sideways import Sideways
from beebium.client.sound import Sound
from beebium.client.system import System
from beebium.client.tube import Tube
from beebium.client.tube_ula import TubeUlaInspection
from beebium.client.via import Via, ViaId
from beebium.client.video import Video
from beebium.client.saa5050 import Saa5050
from beebium.client.video_ula import VideoUla

# A PAL field at the standard 6845 programming, for sizing wall-clock deadlines.
FIELD_SECONDS = 0.02


class Beebium:
    """Main client for interacting with a beebium emulator instance.

    Can either connect to an existing server or manage its own server process.

    Usage:
        # Connect to existing server
        with Beebium.connect() as bbc:
            bbc.debugger.stop()
            bbc.memory[0x1000] = 0x42

        # Start and manage server
        with Beebium.launch(mos_filepath="/path/to/acorn-mos_1_20.rom") as bbc:
            bbc.keyboard.type("PRINT 42")
            bbc.keyboard.press_return()
    """

    def __init__(
        self,
        connection: Connection,
        server: ServerProcess | None = None,
        instance_uuid: str | None = None,
    ):
        """Create a Beebium client.

        Use the class methods connect() or launch() instead of this constructor.

        Args:
            connection: The gRPC connection to the server.
            server: Optional server process being managed.
            instance_uuid: Optional client instance UUID for shutdown authorization.
                For clients created via launch(), this is set to the server's
                provenance UUID, enabling automatic shutdown authorization.
        """
        self._connection = connection
        self._server = server
        self._instance_uuid = instance_uuid
        self._owns_connection = server is not None  # coprocessor views don't own the connection
        self._debugger_stub_override = None  # set for coprocessor views
        self._debugger: Debugger | None = None
        self._cpu: CPU | None = None
        self._keyboard: Keyboard | None = None
        self._controllers: Controllers | None = None
        self._pointer: Pointer | None = None
        self._video: Video | None = None
        self._memory: Memory | None = None
        self._basic: Basic | None = None
        self._system_via: Via | None = None
        self._user_via: Via | None = None
        self._crtc: Crtc | None = None
        self._real_time_clock: RealTimeClock | None = None
        self._video_ula: VideoUla | None = None
        self._saa5050: Saa5050 | None = None
        self._addressable_latch: AddressableLatch | None = None
        self._sound: Sound | None = None
        self._system: System | None = None
        self._disc: Disc | None = None
        self._cassette: Cassette | None = None
        self._library: Library | None = None
        self._econet: Econet | None = None
        self._serial: Serial | None = None
        self._econet_transport: EconetTransport | None = None
        self._extension_ui: ExtensionUi | None = None
        self._indicators: Indicators | None = None
        self._sideways: Sideways | None = None
        self._tube: Tube | None = None
        self._tube_ula: TubeUlaInspection | None = None
        self._audio: Audio | None = None
        self._extensions: Extensions | None = None

    def __repr__(self) -> str:
        """The target, the machine's model and its name (one read).

        A coprocessor view (:meth:`connect_coprocessor`) says so.
        """
        view = ", coprocessor view" if self._debugger_stub_override is not None else ""
        return facade_repr(
            self, f"{self.target} {read_or_unavailable(self.system._describe_machine)}{view}"
        )

    @classmethod
    def _from_coprocessor_stub(cls, connection: Connection) -> Beebium:
        """Create a coprocessor view sharing the same connection.

        The returned client routes debugger calls to the
        CoprocessorDebuggerControl service. It does not own the connection.
        """
        client = cls(connection)
        client._owns_connection = False
        client._debugger_stub_override = connection.coprocessor_debugger_stub
        return client

    @classmethod
    def connect(cls, target: str | None = None, timeout: float = 5.0) -> Beebium:
        """Connect to an already-running beebium-server.

        Requires: nothing.
        Leaves the machine: unchanged.

        Args:
            target: The gRPC target string (e.g., "localhost:48875").
                   Defaults to localhost on DEFAULT_GRPC_PORT (48875).
            timeout: Connection timeout in seconds.

        Returns:
            A connected Beebium client.

        Raises:
            ConnectionError: If the connection cannot be established.

        Note:
            Clients created via connect() have a unique instance UUID that
            generally won't match the server's launch provenance (unless the
            server was started with --allow-shutdown or only one client connects).
        """
        if target is None:
            target = f"localhost:{beebium.DEFAULT_GRPC_PORT}"
        connection = Connection(target, timeout=timeout)
        # Generate a unique instance UUID for this connection.
        # This won't match the server's provenance unless the server was started
        # with --allow-shutdown or this is the sole client.
        instance_uuid = str(uuid.uuid4())
        client = cls(connection, instance_uuid=instance_uuid)
        client._verify_protocol()
        return client

    @classmethod
    def launch(
        cls,
        mos_filepath: str | Path | None = None,
        basic_filepath: str | Path | None = None,
        server: ServerInstallation | str | Path | None = None,
        variant: str = "model-b",
        port: int = 0,
        startup_timeout: float = 10.0,
        connection_timeout: float = 5.0,
        extra_args: list[str] | None = None,
        preset: str | Path | None = None,
        start_stopped: bool = False,
        exit_with_client: bool = True,
        extra_env: Mapping[str, str] | None = None,
    ) -> Beebium:
        """Start a beebium-server process, connect to it and return the client.

        The server waits for this client, which starts the machine once it has
        connected and verified the protocol, so a launch means the same thing
        in emulated time however long the host took to connect.

        Like connect(), it returns the client, usable bare or under ``with``:
        ``bbc = Beebium.launch()`` then ``bbc.close()``, or
        ``with Beebium.launch() as bbc:``. Either way, closing the client shuts
        down the server it started. If the server starts but the client cannot
        connect to it or verify it, the server is stopped before the error is
        raised.

        The server does not outlive this Python process: by default it exits
        when the process ends, however it ends (a SIGKILL or a crash
        included), and servers still running at a normal interpreter exit are
        stopped. ``detach()`` hands the server off to run on by itself.

        Requires: nothing.
        Leaves the machine: RUNNING.

        Args:
            mos_filepath: Path to the MOS ROM file. When None (the default), the
                server resolves its own default MOS from its ROM directory, so a
                wheel/bundle install launches with no arguments.
            basic_filepath: Path to the BASIC ROM file (optional).
            server: which server to run -- a ServerInstallation, a path to a
                binary, or a path to an install root. When None, the default
                resolution applies (BEEBIUM_SERVER, checkout build, the
                beebium-server wheel, then PATH).
            variant: the machine variant to run ("model-b" default).
            port: Port to listen on. If 0 (default), a free port is allocated.
            startup_timeout: Maximum time to wait for server to start (seconds).
            connection_timeout: Maximum time to wait for connection (seconds).
            extra_args: Additional command-line arguments to pass to the server
                (e.g., ["--tube-65c02"]).
            preset: A preset to configure the machine from, passed as
                ``--preset``: a preset file path, or the id of a system or user
                preset as reported by ``list-presets`` (e.g. "model-b-disc").
                Command-line options, including ``extra_args``, override it.
            start_stopped: Leave the machine stopped, having executed no
                instruction: the reset sequence has run and the PC is at the
                reset vector, so breakpoints and watchpoints set before
                ``debugger.run()`` see everything the guest does. (``run()``
                steps over a breakpoint at the PC it starts from; use
                ``run(stop_at_current=True)`` to stop on one at the reset
                vector itself.)
            exit_with_client: Launch the server with ``--exit-with-parent``,
                so it exits when this process does, however it ends (the
                default). False launches it without, so only ``close()`` or
                the interpreter's normal exit stops it.
            extra_env: Environment variables for the server, on top of this
                process's own (e.g., {"BEEBIUM_NO_PACING": "1"}). This
                process's environment is not changed.

        Returns:
            A connected Beebium client, which owns the server.

        Raises:
            ServerStartupError: If the server fails to start.
            ConnectionError: If the connection cannot be established.
        """
        process = ServerProcess(
            mos_filepath=mos_filepath,
            basic_filepath=basic_filepath,
            server=server,
            variant=variant,
            port=port,
            extra_args=["--wait=api", *(extra_args or [])],
            preset=preset,
            exit_with_parent=exit_with_client,
            extra_env=extra_env,
        )

        client: Beebium | None = None
        try:
            process.start(timeout=startup_timeout)
            connection = Connection(process.target, timeout=connection_timeout)
            # Use the server's provenance UUID so this client is authorized
            # to request shutdown (matches launch provenance).
            client = cls(
                connection,
                server=process,
                instance_uuid=process.provenance_instance_uuid,
            )
            client._verify_protocol(installation_description=process.installation.describe())
            # The server stops the machine at the reset vector before it
            # announces its port, so nothing here can race that.
            if not start_stopped:
                client.debugger.run()
        except BaseException:
            # Shut the server down as a user would, so it keeps what a
            # graceful shutdown keeps (a saved machine's battery-backed state
            # and screen); stopping the process alone is a hard kill on
            # Windows.
            if client is not None:
                client.close()
            else:
                process.stop()
            raise
        return client

    def _verify_protocol(self, installation_description: str | None = None) -> None:
        """Assert the server's wire protocol matches this client's.

        Compares the server's protocol fingerprint (from GetSystemInfo) to the
        client's compiled-in fingerprint and raises on any mismatch, so an
        incompatible pairing fails clearly at connect rather than cryptically
        mid-call later. When launching, ``installation_description`` names the
        installation that was chosen, so a wrong pairing points at it.
        """
        server_fingerprint = self.system.protocol_fingerprint
        if server_fingerprint != PROTOCOL_FINGERPRINT:
            reported = server_fingerprint or "(none reported)"
            # Name the binary, not just the hashes. The question a mismatch
            # raises is which server is actually being talked to -- a stale
            # one left running, an installed one shadowing a development
            # build, or one variant of a bundle rebuilt while its siblings
            # were not. Two hex strings cannot answer that; a path can.
            executable = self.system.executable_path
            where = f" at {executable}" if executable else f" on {self.target}"
            chosen = f" (chosen: {installation_description})" if installation_description else ""
            raise ProtocolMismatchError(
                f"Server{where}{chosen} has protocol fingerprint {reported}, which "
                f"does not match this client's {PROTOCOL_FINGERPRINT}. "
                f"Install a server and client built from the same protocol."
            )

    @property
    def target(self) -> str:
        """The gRPC target string."""
        return self._connection.target

    @property
    def instance_uuid(self) -> str | None:
        """This client's identity. For a client that launched its server it is the
        server's provenance too: a later client constructed with it may shut the
        server down, whoever else is connected."""
        return self._instance_uuid

    @property
    def debugger(self) -> Debugger:
        """Access debugger control (execution, breakpoints)."""
        if self._debugger is None:
            stub = self._debugger_stub_override or self._connection.debugger_stub
            self._debugger = Debugger(stub)
        return self._debugger

    @property
    def cpu(self) -> CPU:
        """Access 6502 CPU registers."""
        if self._cpu is None:
            stub = self._debugger_stub_override or self._connection.debugger_stub
            self._cpu = CPU(stub)
        return self._cpu

    @property
    def keyboard(self) -> Keyboard:
        """Access keyboard input."""
        if self._keyboard is None:
            self._keyboard = Keyboard(self._connection.keyboard_stub, client=self)
        return self._keyboard

    @property
    def controllers(self) -> Controllers:
        """Access the controllers attached to the machine (joysticks, ...)."""
        if self._controllers is None:
            self._controllers = Controllers(self._connection.controller_stub)
        return self._controllers

    @property
    def pointer(self) -> Pointer:
        """Access the pointing device attached to the machine (mouse, tracker ball)."""
        if self._pointer is None:
            self._pointer = Pointer(self._connection.pointer_stub)
        return self._pointer

    @property
    def video(self) -> Video:
        """Access video frame streaming."""
        if self._video is None:
            self._video = Video(self._connection.video_stub)
        return self._video

    @property
    def audio(self) -> Audio:
        """Access audio format and sample streaming."""
        if self._audio is None:
            self._audio = Audio(self._connection.audio_stub)
        return self._audio

    @property
    def extensions(self) -> Extensions:
        """Discover loaded extensions and access their typed client adapters.

        Enumerate with :attr:`Extensions.loaded`; get a typed adapter with
        ``bbc.extensions[AcornRtc]`` (or ``AcornRtc.attach(bbc)``). Econet
        transports (AUN, Piconet) are reached through :attr:`transport`
        instead.
        """
        if self._extensions is None:
            self._extensions = Extensions(
                self._connection.peripheral_extension_stub,
                ExtensionChannel(self._connection.extension_rpc_stub),
            )
        return self._extensions

    @property
    def memory(self) -> Memory:
        """Access memory read/write with subscript notation."""
        if self._memory is None:
            stub = self._debugger_stub_override or self._connection.debugger_stub
            self._memory = Memory(stub)
        return self._memory

    @property
    def basic(self) -> Basic:
        """Access BBC BASIC workflow helpers."""
        if self._basic is None:
            self._basic = Basic(self)
        return self._basic

    @property
    def system_via(self) -> Via:
        """Access System VIA (6522) state."""
        if self._system_via is None:
            self._system_via = Via(self._connection.device_inspection_stub, ViaId.SYSTEM)
        return self._system_via

    @property
    def user_via(self) -> Via:
        """Access User VIA (6522) state."""
        if self._user_via is None:
            self._user_via = Via(self._connection.device_inspection_stub, ViaId.USER)
        return self._user_via

    @property
    def crtc(self) -> Crtc:
        """Access CRTC (6845) state."""
        if self._crtc is None:
            self._crtc = Crtc(self._connection.device_inspection_stub)
        return self._crtc

    @property
    def real_time_clock(self) -> RealTimeClock:
        """Access the machine's own real-time clock chip (the Integra-B's CDP6818)."""
        if self._real_time_clock is None:
            self._real_time_clock = RealTimeClock(self._connection.device_inspection_stub)
        return self._real_time_clock

    @property
    def video_ula(self) -> VideoUla:
        """Access Video ULA state."""
        if self._video_ula is None:
            self._video_ula = VideoUla(self._connection.device_inspection_stub)
        return self._video_ula

    @property
    def saa5050(self) -> Saa5050:
        """Access the SAA5050 teletext character generator's state (Mode 7)."""
        if self._saa5050 is None:
            self._saa5050 = Saa5050(self._connection.device_inspection_stub)
        return self._saa5050

    @property
    def addressable_latch(self) -> AddressableLatch:
        """Access addressable latch state."""
        if self._addressable_latch is None:
            self._addressable_latch = AddressableLatch(self._connection.device_inspection_stub)
        return self._addressable_latch

    @property
    def sound(self) -> Sound:
        """Access SN76489 sound chip state."""
        if self._sound is None:
            self._sound = Sound(self._connection.device_inspection_stub)
        return self._sound

    @property
    def tube_ula(self) -> TubeUlaInspection:
        """Access Tube ULA device state (side-effect-free inspection)."""
        if self._tube_ula is None:
            self._tube_ula = TubeUlaInspection(self._connection.device_inspection_stub)
        return self._tube_ula

    @property
    def system(self) -> System:
        """Access system information and server status."""
        if self._system is None:
            self._system = System(
                self._connection.system_stub,
                instance_uuid=self._instance_uuid,
            )
        return self._system

    @property
    def cassette(self) -> Cassette:
        """Access the cassette deck."""
        if self._cassette is None:
            self._cassette = Cassette(self._connection.cassette_stub)
        return self._cassette

    @property
    def library(self) -> Library:
        """The library of shipped images, judged against this machine (#321)."""
        if self._library is None:
            self._library = Library(self._connection.library_stub)
        return self._library

    @property
    def disc(self) -> Disc:
        """Access floppy disc drive management."""
        if self._disc is None:
            self._disc = Disc(self._connection.disc_stub)
        return self._disc

    @property
    def econet(self) -> Econet:
        """Access transport-agnostic Econet hardware management.

        Use :attr:`transport` to discover which Econet transport is
        active, then drive transport-specific operations through
        :attr:`aun` or :attr:`piconet`.
        """
        if self._econet is None:
            self._econet = Econet(self._connection.econet_stub)
        return self._econet

    @property
    def serial(self) -> Serial:
        """Access on-board serial hardware status (MC6850 ACIA + Serial ULA).

        Reports the ACIA/ULA register state. To act as the device on the far
        end of the BBC's serial wire (inject bytes for it to receive, collect
        bytes it transmits), launch the server with ``--rpc-serial`` and use
        :attr:`rpc_serial`.
        """
        if self._serial is None:
            self._serial = Serial(self._connection.serial_stub)
        return self._serial

    @property
    def transport(self) -> EconetTransport:
        """Discover which Econet transport extension is active."""
        if self._econet_transport is None:
            self._econet_transport = EconetTransport(
                self._connection.econet_transport_stub,
                ExtensionChannel(self._connection.extension_rpc_stub),
            )
        return self._econet_transport

    @property
    def indicators(self) -> Indicators:
        """Access hardware indicators (LEDs, motor activity)."""
        if self._indicators is None:
            self._indicators = Indicators(self._connection.indicator_stub)
        return self._indicators

    @property
    def sideways(self) -> Sideways:
        """Access sideways ROM/RAM slot topology and configuration."""
        if self._sideways is None:
            self._sideways = Sideways(self._connection.sideways_stub)
        return self._sideways

    @property
    def extension_ui(self) -> ExtensionUi:
        """Access the server-driven Extension UI framework.

        Each loaded extension may declare a control panel via its
        ``ExtensionUi`` hook on the server side; this property exposes
        the gRPC SubscribeView / Dispatch path. See
        ``docs/discussion/extension-ui-architecture.md``.
        """
        if self._extension_ui is None:
            self._extension_ui = ExtensionUi(self._connection.extension_ui_stub)
        return self._extension_ui

    @property
    def tube(self) -> Tube:
        """Access Tube coprocessor management."""
        if self._tube is None:
            self._tube = Tube(self._connection.tube_stub)
        return self._tube

    def connect_coprocessor(self) -> Beebium:
        """Get a Beebium client for the coprocessor processor.

        Returns a Beebium instance that shares the same gRPC connection
        but routes debugger calls to the CoprocessorDebuggerControl service.
        The coprocessor client does not own the connection and should not
        be closed independently.

        Returns:
            A Beebium client for the coprocessor processor.

        Raises:
            BeebiumConnectionError: If no Tube coprocessor extension is active.
        """
        if not self.tube.status.coprocessor_connected:
            raise BeebiumConnectionError("No Tube coprocessor is active")
        return Beebium._from_coprocessor_stub(self._connection)

    @contextlib.contextmanager
    def coprocessor(self) -> Iterator[Beebium]:
        """Context manager for the coprocessor processor.

        Usage::

            with bbc.coprocessor() as coprocessor:
                print(coprocessor.cpu.registers)

        Raises:
            BeebiumConnectionError: If no Tube coprocessor is active.
        """
        yield self.connect_coprocessor()

    # =========================================================================
    # Emulated time helpers
    # =========================================================================

    def boot_disc(self, disc_filepath, *, drive: int = 0,
                  hold_time: float = 0.02,
                  shift_hold_after: float = 0.5) -> None:
        """Insert a disc and auto-boot it, as a user does with Shift-Break.

        Mounts ``disc_filepath`` in ``drive`` then performs a Shift-Break, so
        DFS runs the disc's ``!BOOT`` file whatever its ``*OPT 4,n`` boot option
        (``*EXEC``/``*RUN``/``*LOAD``) -- no need to know or type the right
        command. The emulator is left running.

        Requires: any run state.
        Leaves the machine: RUNNING.

        Args:
            disc_filepath: Path to the disc image to boot.
            drive: Drive number to mount into (default 0).
            hold_time: How long to hold Break, in emulated seconds.
            shift_hold_after: How long to keep Shift held after Break so DFS
                reads it during the reset routine, in emulated seconds.
        """
        self.disc.drive(drive).insert(disc_filepath)
        # DFS reads Shift while executing the reset routine, so the CPU must be
        # running through the break -- not stopped (e.g. after a prior
        # run_until_or_timeout) -- or the read never happens and !BOOT is skipped.
        self.debugger.ensure_running()
        self.keyboard.shift_break(hold_time=hold_time,
                                  shift_hold_after=shift_hold_after)

    def boot_tape(self, tape_filepath, *, command: str = 'CHAIN""', channel: str | None = None) -> None:
        """Insert a tape and load it, as a user does at the keyboard.

        Inserts ``tape_filepath``, types ``*TAPE`` and ``command`` (``CHAIN""``
        for a BASIC program, ``*RUN`` for machine code, or ``*TAPE3`` first for
        a 300 baud tape by passing it in ``command``), then presses play. It
        returns at once with the machine running; wait for the screen in
        emulated time to know the load has finished.

        Requires: any run state.
        Leaves the machine: RUNNING.

        Args:
            tape_filepath: Path to the UEF, CSW or WAV tape image.
            command: What to type after ``*TAPE`` to load the tape.
            channel: For a stereo WAV, "left" or "right"; by default the louder.
        """
        self.cassette.insert(tape_filepath, channel=channel)
        self.debugger.ensure_running()
        self.keyboard.type("*TAPE\r" + command + "\r")
        self.cassette.play()

    def expect(self, *texts: str, timeout: float = 30.0,
               sample_interval_seconds: float = 1.0) -> str:
        """Wait until one of `texts` appears in the on-screen text, in any
        display mode, and return the text that matched.

        pexpect-style screen automation: the machine keeps running in real time
        while this polls the recognised screen text -- GetScreenText reads MODEs
        0-7 by glyph recognition, so it works whether the program is in Mode 7
        or a graphics mode with legible text. Use it to wait for a prompt before
        sending keys, instead of blind-timing key presses (games take a while to
        load before they respond to the first keypress).

        Text already on the screen matches whether or not the machine runs.
        Otherwise the machine must be running, since a stopped machine never
        changes the screen: ``run_for_emulated_seconds``,
        ``run_until_or_timeout`` and the debugger's run-to methods all leave it
        stopped, so call ``debugger.run()`` first. A machine found stopped,
        when the wait starts or at any sample, raises at once rather than
        running out the timeout.

        Requires: a running machine, unless the text is already on the screen.
        Leaves the machine: unchanged.

        Args:
            texts: One or more substrings to wait for; the first found wins.
            timeout: Wall-clock seconds to wait before giving up.
            sample_interval_seconds: Seconds between screen reads; the screen
                only changes on the ~50Hz field rate, so a coarse interval is
                plenty and avoids needless GetScreenText work.

        Returns:
            The matched substring.

        Raises:
            ScreenExpectTimeout: if none of `texts` appears within `timeout`.
            DebuggerError: if the machine is stopped with none of `texts` on
                the screen.
        """
        if not texts:
            raise ValueError("expect requires at least one text to wait for")
        deadline = time.monotonic() + timeout
        screen = ""
        while True:
            screen = self.video.screen_text().text
            for text in texts:
                if text in screen:
                    return text
            if not self.debugger.is_running:
                raise DebuggerError(
                    f"machine is stopped; nothing will change the screen while "
                    f"expect waits for {list(texts)!r} -- call debugger.run() "
                    f"first. Screen:\n{screen}")
            if time.monotonic() >= deadline:
                raise ScreenExpectTimeout(
                    f"expect timed out after {timeout:g}s waiting for "
                    f"{list(texts)!r}. Last screen:\n{screen}")
            time.sleep(sample_interval_seconds)

    def wait_until_ready(self, *, ready_within: float | None = 5.0) -> None:
        """Block until the guest has finished resetting and asked for input.

        The server reports the moment, after power-on or a Break, that the
        guest first asks the MOS for typed input (``guest_ready``): until then
        the MOS and its ROMs are still resetting. Typing needs no wait, since
        the server holds type-ahead until that moment; this is for a test that
        wants boot finished before doing something else. Returns at once if the
        guest is already ready. The machine must be running to get there.

        Requires: a running machine.
        Leaves the machine: unchanged.

        Args:
            ready_within: Emulated seconds since the reset for the guest to
                become ready (a normal boot takes well under one); ``None``
                waits indefinitely, for a boot known to be slow. A guest that
                never asks the MOS for input never becomes ready.

        Raises:
            DebuggerError: If the machine is stopped before the guest is ready,
                or the guest is not ready within `ready_within`.
        """
        self.keyboard.wait_until_ready(ready_within=ready_within)

    def run_for_emulated_seconds(self, seconds: float) -> None:
        """Run the emulator for the specified number of emulated seconds.

        Runs the machine at its configured speed to a server-side
        ``cycles >= N`` breakpoint -- the same mechanism as
        :meth:`run_until_or_timeout` -- and stops at the first instruction
        boundary at or after the target, never inside an instruction, so
        registers may be written straight afterwards. Because the machine
        really runs, everything that advances with emulated time (disc drives,
        video, sound) advances too. At the default 1x speed an emulated second
        takes a wall-clock second; a caller wanting to fast-forward can raise
        the speed itself with ``system.set_speed_multiplier()`` (0.0 is
        unlimited) -- this method does not change it. The machine is stopped on
        entry if running, and is left stopped on return.

        The wall-clock deadline scales with `seconds` and the configured speed
        (see :func:`~beebium.client.debugger.wall_timeout_for`); if it expires
        the error says whether the host was slow or the machine made no
        progress.

        Requires: any run state.
        Leaves the machine: STOPPED.

        Args:
            seconds: Number of emulated BBC-time seconds to run.
        """
        clock_hz = self.system.clock_speed_hz or 2_000_000
        self.debugger.ensure_stopped()
        target_cycles = self.debugger.cycle_count + int(seconds * clock_hz)
        try:
            self.debugger.run_to_cycle(
                target_cycles,
                clock_hz=clock_hz,
                wall_timeout=wall_timeout_for(seconds, self._configured_speed_multiplier()),
            )
        finally:
            self.debugger.ensure_stopped()

    def run_fields(self, n: int = 1) -> ExecutionState:
        """Run until ``n`` more fields have started, and stop.

        A field starts at each vsync rising edge; the server counts them as
        the ``field`` condition variable (also ``crtc.state.field``), which no
        reset clears. The machine is stopped first if running; this reads the
        count there, F, and runs to a server-side whole-address-space
        breakpoint on ``field >= F + n`` -- the mechanism of
        :meth:`run_for_emulated_seconds` -- so the machine stops at the first
        instruction boundary at or after the nth vsync rising edge after the
        stop. When that edge completes a frame (every edge does in a
        progressive mode; every other one in an interlaced mode such as MODE
        7), the frame is the one stamped ``field == F + n``, and on the
        stopped machine :meth:`Video.capture_frame` returns it.

        The wall-clock deadline allows for n fields of 20 ms at the configured
        speed (see :func:`~beebium.client.debugger.wall_timeout_for`); if it
        expires the error says how many fields did start.

        Requires: any run state.
        Leaves the machine: STOPPED.

        Args:
            n: Fields to run, at least 1.

        Returns:
            The execution state where the machine stopped.

        Raises:
            ValueError: If ``n`` is less than 1.
            DebuggerError: If the fields do not start within the deadline.
        """
        if n < 1:
            raise ValueError(f"n must be at least 1, not {n}")
        self.debugger.ensure_stopped()
        start_field = self.crtc.state.field
        target_field = start_field + n

        def timed_out(elapsed: float) -> DebuggerError:
            ran = self.crtc.state.field - start_field
            if ran > 0:
                return DebuggerError(
                    f"slow host: {ran} of {n} fields started in {elapsed:.0f} s wall"
                )
            return DebuggerError(
                f"no field started in {elapsed:.0f} s: machine stuck, or the 6845 "
                f"is not producing vertical sync"
            )

        try:
            return self.debugger._run_to_condition(
                f"field >= {target_field}",
                wall_timeout=wall_timeout_for(n * FIELD_SECONDS, self._configured_speed_multiplier()),
                timed_out=timed_out,
            )
        finally:
            self.debugger.ensure_stopped()

    def _configured_speed_multiplier(self) -> float:
        """The server's configured speed multiplier, or 0.0 (unlimited) if
        it cannot be read; only used to size wall-clock deadlines."""
        try:
            return self.system.get_pacing_stats().speed_multiplier
        except (BeebiumError, grpc.RpcError):
            return 0.0

    def run_until_or_timeout(
        self,
        predicate,
        emulated_seconds: float,
        *,
        chunk_seconds: float = 0.1,
        wall_timeout_per_chunk: float | None = None,
    ) -> bool:
        """Run until predicate() returns True or the emulated time budget expires.

        Execution proceeds in chunks of emulated time. At the end of each
        chunk, the machine stops (via a server-side cycle-budget breakpoint,
        so at the first instruction boundary at or after the chunk's target),
        the predicate is evaluated via peek, and if false, the next chunk
        starts. No wall-clock polling -- all timing is in emulated time.

        Requires: any run state.
        Leaves the machine: STOPPED.

        Args:
            predicate: Callable returning True when the condition is met.
                Evaluated via peek (side-effect-free) while the machine is
                stopped between chunks.
            emulated_seconds: Maximum emulated BBC-time seconds to run.
            chunk_seconds: Emulated time per chunk between predicate checks.
                Smaller values check the predicate more often but add
                overhead from stopping and restarting.
            wall_timeout_per_chunk: Wall-clock deadline in seconds for each
                chunk. By default it scales with the chunk's emulated length
                and the configured speed (see
                :func:`~beebium.client.debugger.wall_timeout_for`), so a slow
                host does not time out a long chunk.

        Returns:
            True if the predicate was satisfied, False on timeout.

        Raises:
            DebuggerError: If a chunk's wall-clock deadline expires. The
                message says whether the host was slow (with the emulated
                progress and throughput) or the machine made no progress.
        """
        clock_hz = self.system.clock_speed_hz or 2_000_000
        total_budget = int(emulated_seconds * clock_hz)
        chunk_cycles = int(chunk_seconds * clock_hz)
        start_cycles = self.debugger.cycle_count
        deadline_cycles = start_cycles + total_budget
        speed = self._configured_speed_multiplier()

        try:
            while self.debugger.cycle_count < deadline_cycles:
                current = self.debugger.cycle_count
                chunk_target = min(current + chunk_cycles, deadline_cycles)
                wall_timeout = (
                    wall_timeout_per_chunk
                    if wall_timeout_per_chunk is not None
                    else wall_timeout_for((chunk_target - current) / clock_hz, speed)
                )
                self.debugger.run_to_cycle(
                    chunk_target, clock_hz=clock_hz, wall_timeout=wall_timeout
                )

                if predicate():
                    return True

            return predicate()
        finally:
            self.debugger.ensure_stopped()

    def get_nvram(self) -> NvramStore:
        """The machine's non-volatile configuration store, as it is now.

        On a machine with none (a Model B), ``present`` is False.
        """
        return get_store(self._connection.nonvolatile_stub)

    def set_nvram_bytes(self, values: Mapping[int, int]) -> str:
        """Set bytes of the non-volatile configuration store, by address.

        Returns the server's sentence saying when they take effect.

        Raises:
            NvramError: The machine has no store, an address is beyond it or a
                value is not a byte. Nothing was changed.
        """
        return set_bytes(self._connection.nonvolatile_stub, values)

    def configure(self, options: Mapping[str, NvramValue]) -> str:
        """Set options of the non-volatile configuration, as *CONFIGURE does.

        The keys and values are those of a preset's ``nvram.configure``, which
        ``describe-preset-schema`` lists for the model, and ``station``::

            bbc.configure({"boot": True, "mode": 135, "tv_interlace": False})

        They take effect at the next Ctrl-Break; returns the server's sentence
        saying so.

        Raises:
            NvramError: The machine has no store, or an option or its value is
                not one of its. Nothing was changed.
        """
        return set_configuration(self._connection.nonvolatile_stub, options)

    def detach(self) -> None:
        """Hand the server this client launched off, to run on by itself.

        The server is released (SystemService.ReleaseFromLauncher): it no
        longer exits with this process, nor writes to its pipes. This client
        stops managing it, so ``close()`` then only disconnects, and nothing
        stops it at exit. Reach it again with ``Beebium.connect(target)``.

        Raises:
            BeebiumError: This client did not launch the server.
        """
        if self._server is None:
            raise BeebiumError("cannot detach: this client did not launch the server")
        self.system.release_from_launcher()
        self._server.release()
        self._server = None

    def close(self) -> None:
        """Close the connection and stop any managed server.

        For managed servers (created via launch()), this first requests
        graceful shutdown via RPC before falling back to SIGTERM.
        """
        # Ask a server we manage to shut down gracefully, over RPC, and let it
        # finish: terminating the process is SIGTERM on POSIX, which the server
        # also handles gracefully, but TerminateProcess on Windows, which kills
        # it before it keeps a saved machine's state.
        shutdown_requested = False
        if self._server is not None and self._server.is_running:
            try:
                # Import here to avoid circular dependency
                from beebium.client.system import ShutdownMode

                response = self.system.request_shutdown(mode=ShutdownMode.GRACEFUL)
                shutdown_requested = response.accepted
            except (BeebiumError, grpc.RpcError):
                # If RPC fails, fall back to terminating the process
                pass

        self._connection.close()
        if self._server is not None:
            self._server.stop(shutdown_requested=shutdown_requested)
            self._server = None

    def __enter__(self) -> Beebium:
        return self

    def __exit__(self, *args: object) -> None:
        self.close()
