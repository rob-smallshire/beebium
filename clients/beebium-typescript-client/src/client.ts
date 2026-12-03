/**
 * Main Beebium client class for the TypeScript client.
 *
 * Provides a unified facade for interacting with a beebium emulator
 * instance, either by connecting to an existing server or by launching
 * and managing a server subprocess.
 */

import { randomUUID } from "node:crypto";
import { Connection } from "./connection.js";
import { ServerProcess, type ServerProcessOptions } from "./server-process.js";
import { Debugger, type ExecutionState } from "./debugger.js";
import { CPU } from "./cpu.js";
import { Memory } from "./memory.js";
import { Keyboard } from "./keyboard.js";
import { Video } from "./video.js";
import { System } from "./system.js";
import { BeebiumError, ProtocolMismatchError } from "./exceptions.js";
import { PROTOCOL_FINGERPRINT } from "./protocol_fingerprint.js";
import { Disc } from "./disc.js";
import { Cassette } from "./cassette.js";
import { Econet } from "./econet.js";
import { Serial } from "./serial.js";
import { ExtensionChannel } from "./extension_rpc.js";
import { RpcSerial } from "./rpc_serial.js";
import { HostSerial } from "./host_serial.js";
import { FilePrinter } from "./file_printer.js";
import { JobFilePrinter } from "./job_file_printer.js";
import { TcpPrinter } from "./tcp_printer.js";
import { HostParallelPrinter } from "./host_parallel_printer.js";
import { Tube } from "./tube.js";
import { Aun } from "./aun.js";
import { Piconet } from "./piconet.js";
import { EconetTransport } from "./econet_transport.js";
import { ExtensionUi } from "./extension_ui.js";
import { Indicators } from "./indicators.js";
import { Controllers } from "./controller.js";
import { Pointer } from "./pointer.js";
import { Via, ViaId } from "./via.js";
import { Crtc } from "./crtc.js";
import { RealTimeClock } from "./real-time-clock.js";
import { VideoUla } from "./video-ula.js";
import { Saa5050 } from "./saa5050.js";
import { AddressableLatch } from "./latch.js";
import { Sound } from "./sound.js";
import { TubeUlaInspection } from "./tube-ula.js";
import { Basic } from "./basic.js";
import { ConnectionError, DebuggerError } from "./exceptions.js";

/** Default gRPC port for the Beebium server (0xBEEB). */
const DEFAULT_GRPC_PORT = 0xBEEB;

/**
 * Main client for interacting with a Beebium emulator instance.
 *
 * Can either connect to an existing server or manage its own server process.
 *
 * Usage:
 *     // Connect to existing server
 *     const bbc = await Beebium.connect();
 *     try {
 *         await bbc.debugger.stop();
 *         await bbc.memory.address.bus.writeByte(0x1000, 0x42);
 *     } finally {
 *         await bbc.close();
 *     }
 *
 *     // Launch and manage server
 *     const bbc = await Beebium.launch({ model: "B" });
 *     try {
 *         await bbc.keyboard.type("PRINT 42\r");
 *     } finally {
 *         await bbc.close();
 *     }
 *
 *     // Using async dispose
 *     await using bbc = await Beebium.launch({ model: "B" });
 *     await bbc.keyboard.type("PRINT 42\r");
 */
export class Beebium {
    private connection: Connection;
    private server: ServerProcess | null;
    private instanceUuid: string;

    // Lazy subsystem caches
    private _debugger?: Debugger;
    private _cpu?: CPU;
    private _memory?: Memory;
    private _keyboard?: Keyboard;
    private _video?: Video;
    private _system?: System;
    private _disc?: Disc;
    private _cassette?: Cassette;
    private _econet?: Econet;
    private _serial?: Serial;
    private _rpcSerial?: RpcSerial;
    private _hostSerial?: HostSerial;
    private _filePrinter?: FilePrinter;
    private _jobFilePrinter?: JobFilePrinter;
    private _tcpPrinter?: TcpPrinter;
    private _hostParallelPrinter?: HostParallelPrinter;
    private _tube?: Tube;
    private _aun?: Aun;
    private _piconet?: Piconet;
    private _transport?: EconetTransport;
    private _extensionUi?: ExtensionUi;
    private _indicators?: Indicators;
    private _controllers?: Controllers;
    private _pointer?: Pointer;
    private _systemVia?: Via;
    private _userVia?: Via;
    private _crtc?: Crtc;
    private _realTimeClock?: RealTimeClock;
    private _videoUla?: VideoUla;
    private _saa5050?: Saa5050;
    private _addressableLatch?: AddressableLatch;
    private _sound?: Sound;
    private _tubeUla?: TubeUlaInspection;
    private _basic?: Basic;
    private _debuggerStubOverride?: unknown;  // CoprocessorDebuggerControlClient

    private constructor(
        connection: Connection,
        server?: ServerProcess,
        instanceUuid?: string,
    ) {
        this.connection = connection;
        this.server = server ?? null;
        this.instanceUuid = instanceUuid ?? randomUUID();
    }

    /**
     * Create a coprocessor view sharing the same connection.
     * Routes debugger calls to the CoprocessorDebuggerControl service.
     */
    private static fromCoprocessorStub(connection: Connection): Beebium {
        const client = new Beebium(connection);
        client._debuggerStubOverride = connection.coprocessorDebuggerStub;
        return client;
    }

    /**
     * Connect to an already-running beebium-server.
     *
     * Requires: nothing.
     * Leaves the machine: unchanged.
     *
     * @param target - The gRPC target string (e.g. "localhost:48875").
     *     Defaults to localhost on DEFAULT_GRPC_PORT (0xBEEB = 48875).
     * @param timeoutMs - Connection timeout in milliseconds (default 5000).
     * @returns A connected Beebium client.
     * @throws TimeoutError if the channel does not become ready in time.
     */
    static async connect(target?: string, timeoutMs = 5000): Promise<Beebium> {
        const effectiveTarget = target ?? `localhost:${DEFAULT_GRPC_PORT}`;
        const connection = new Connection(effectiveTarget);
        await connection.waitForReady(timeoutMs);
        const client = new Beebium(connection);
        await client.verifyProtocol();
        return client;
    }

    /**
     * Assert the server's wire protocol matches this client's. Compares the
     * server's protocol fingerprint (from GetSystemInfo) to the client's
     * compiled-in fingerprint and throws on any mismatch, so an incompatible
     * pairing fails clearly at connect rather than cryptically mid-call.
     */
    private async verifyProtocol(): Promise<void> {
        const serverFingerprint = await this.system.getProtocolFingerprint();
        if (serverFingerprint !== PROTOCOL_FINGERPRINT) {
            const reported = serverFingerprint || "(none reported)";
            // Name the binary, not just the hashes. The question a mismatch
            // raises is which server is actually being talked to -- a stale
            // one left running, an installed one shadowing a development
            // build, or one variant of a bundle rebuilt while its siblings
            // were not. Two hex strings cannot answer that; a path can.
            // Fetched only on this path, so a matching connect stays one call.
            const executablePath = await this.system.getExecutablePath();
            const where = executablePath
                ? ` at ${executablePath}`
                : ` on ${this.target}`;
            throw new ProtocolMismatchError(
                `Server${where} has protocol fingerprint ${reported}, which ` +
                `does not match this client's ${PROTOCOL_FINGERPRINT}. ` +
                `Install a server and client built from the same protocol.`,
            );
        }
    }

    /**
     * Launch a beebium-server subprocess and connect to it.
     *
     * The server waits for this client, which starts the machine once it has
     * connected and verified the protocol, so a launch means the same thing in
     * emulated time however long the host took to connect. The server is
     * managed by this client instance. Calling close() will stop the server
     * process.
     *
     * Requires: nothing.
     * Leaves the machine: RUNNING.
     *
     * @param options - Server process options (model, args, etc.) plus
     *     an optional timeoutMs for the connection (default 5000), and
     *     startStopped to leave the machine stopped having executed no
     *     instruction: the reset sequence has run and the PC is at the reset
     *     vector, so breakpoints and watchpoints set before
     *     `debugger.run()` see everything the guest does. (`run()` steps over
     *     a breakpoint at the PC it starts from; use
     *     `run({ stopAtCurrent: true })` to stop on one at the reset vector
     *     itself.) exitWithClient (default true) launches the server with
     *     --exit-with-parent, so it exits when this Node process ends, however
     *     it ends (a SIGKILL or a crash included); false launches it without,
     *     so only close() or this process's normal exit stops it. detach()
     *     hands the server off to run on by itself.
     * @returns A connected Beebium client managing the server process.
     * @throws ServerStartupError if the server fails to start.
     * @throws TimeoutError if the connection cannot be established.
     */
    static async launch(
        options: ServerProcessOptions & {
            timeoutMs?: number;
            startStopped?: boolean;
            exitWithClient?: boolean;
        },
    ): Promise<Beebium> {
        const {
            timeoutMs = 5000,
            startStopped = false,
            exitWithClient = true,
            ...serverOptions
        } = options;
        const server = new ServerProcess({ ...serverOptions, exitWithParent: exitWithClient });
        await server.start(serverOptions.timeout ?? timeoutMs);

        // From here on the server is running, and on failure no Beebium is
        // returned for the caller to close, so stop it here before rethrowing:
        // a server left waiting for a client (--wait=api) would outlive this
        // process's interest in it.
        let connection: Connection | undefined;
        try {
            connection = new Connection(server.target);
            await connection.waitForReady(timeoutMs);
            const bbc = new Beebium(connection, server, server.provenanceUuid);
            await bbc.verifyProtocol();

            // The server stops the machine at the reset vector before it
            // announces its port, so nothing here can race that.
            if (!startStopped) {
                await bbc.debugger.run();
            }
            return bbc;
        } catch (error) {
            connection?.close();
            await server.stop();
            throw error;
        }
    }

    /** The gRPC target string. */
    get target(): string {
        return this.connection.target;
    }

    // =========================================================================
    // Lazy subsystem properties
    // =========================================================================

    /** Access debugger control (execution, breakpoints). */
    get debugger(): Debugger {
        if (this._debugger === undefined) {
            const stub = this._debuggerStubOverride ?? this.connection.debuggerStub;
            this._debugger = new Debugger(stub as any);
        }
        return this._debugger;
    }

    /** Access 6502 CPU registers. */
    get cpu(): CPU {
        if (this._cpu === undefined) {
            this._cpu = new CPU(this.connection.debuggerStub);
        }
        return this._cpu;
    }

    /** Access memory read/write. */
    get memory(): Memory {
        if (this._memory === undefined) {
            this._memory = new Memory(this.connection.debuggerStub);
        }
        return this._memory;
    }

    /** Access keyboard input. */
    get keyboard(): Keyboard {
        if (this._keyboard === undefined) {
            this._keyboard = new Keyboard(this.connection.keyboardStub, this);
        }
        return this._keyboard;
    }

    /** Access video frame streaming. */
    get video(): Video {
        if (this._video === undefined) {
            this._video = new Video(this.connection.videoStub);
        }
        return this._video;
    }

    /** Access system information and server status. */
    get system(): System {
        if (this._system === undefined) {
            this._system = new System(this.connection.systemStub, this.instanceUuid);
        }
        return this._system;
    }

    /** Access the cassette deck. */
    get cassette(): Cassette {
        if (this._cassette === undefined) {
            this._cassette = new Cassette(this.connection.cassetteStub);
        }
        return this._cassette;
    }

    /**
     * Insert a tape and load it as a user does at the keyboard: insert it,
     * type `*TAPE` and `command` (`CHAIN""` for a BASIC program, `*RUN` for
     * machine code), then press play. Resolves at once; wait for the screen in
     * emulated time to know the load has finished.
     */
    async bootTape(tapeFilepath: string, command = 'CHAIN""', channel?: "left" | "right"): Promise<void> {
        await this.cassette.insert(tapeFilepath, channel);
        await this.keyboard.type("*TAPE\r" + command + "\r");
        await this.cassette.play();
    }

    /** Access floppy disc drive management. */
    get disc(): Disc {
        if (this._disc === undefined) {
            this._disc = new Disc(this.connection.discStub);
        }
        return this._disc;
    }

    /** Access Econet networking management. */
    get econet(): Econet {
        if (this._econet === undefined) {
            this._econet = new Econet(this.connection.econetStub);
        }
        return this._econet;
    }

    /** Access serial port (MC6850 ACIA + Serial ULA) status. */
    get serial(): Serial {
        if (this._serial === undefined) {
            this._serial = new Serial(this.connection.serialStub);
        }
        return this._serial;
    }

    /** Drive the rpc-serial peer (requires the server's --rpc-serial extension). */
    get rpcSerial(): RpcSerial {
        if (this._rpcSerial === undefined) {
            this._rpcSerial = new RpcSerial(
                new ExtensionChannel(this.connection.extensionRpcStub),
            );
        }
        return this._rpcSerial;
    }

    /** Query/re-point the host-serial bridge (requires the server's --host-serial extension). */
    get hostSerial(): HostSerial {
        if (this._hostSerial === undefined) {
            this._hostSerial = new HostSerial(
                new ExtensionChannel(this.connection.extensionRpcStub),
            );
        }
        return this._hostSerial;
    }

    /** Read/switch the file printer (requires the server's --file-printer extension). */
    get filePrinter(): FilePrinter {
        if (this._filePrinter === undefined) {
            this._filePrinter = new FilePrinter(
                new ExtensionChannel(this.connection.extensionRpcStub),
            );
        }
        return this._filePrinter;
    }

    /** Read/switch the job file printer (requires the server's --job-file-printer extension). */
    get jobFilePrinter(): JobFilePrinter {
        if (this._jobFilePrinter === undefined) {
            this._jobFilePrinter = new JobFilePrinter(
                new ExtensionChannel(this.connection.extensionRpcStub),
            );
        }
        return this._jobFilePrinter;
    }

    /** Read the network printer's status (requires the server's --tcp-printer extension). */
    get tcpPrinter(): TcpPrinter {
        if (this._tcpPrinter === undefined) {
            this._tcpPrinter = new TcpPrinter(
                new ExtensionChannel(this.connection.extensionRpcStub),
            );
        }
        return this._tcpPrinter;
    }

    /**
     * Read the host printer's status and list the host's printer devices
     * (requires the server's --host-parallel-printer extension).
     */
    get hostParallelPrinter(): HostParallelPrinter {
        if (this._hostParallelPrinter === undefined) {
            this._hostParallelPrinter = new HostParallelPrinter(
                new ExtensionChannel(this.connection.extensionRpcStub),
            );
        }
        return this._hostParallelPrinter;
    }

    /** Access Tube coprocessor management. */
    get tube(): Tube {
        if (this._tube === undefined) {
            this._tube = new Tube(this.connection.tubeStub);
        }
        return this._tube;
    }

    /**
     * Access AUN-specific Econet operations (peer table, cable plug, port status).
     *
     * Addresses the loaded AUN transport by the instance id that
     * EconetTransportService reports, discovered on first use. On a machine
     * with several AUN transports use aunInstance(id).
     */
    get aun(): Aun {
        if (this._aun === undefined) {
            this._aun = new Aun(
                new ExtensionChannel(this.connection.extensionRpcStub),
                () => this.transport.routingId("aun"),
            );
        }
        return this._aun;
    }

    /**
     * AUN-specific operations on one transport instance, addressed by the
     * id from bbc.transport.list().
     */
    aunInstance(id: string): Aun {
        return new Aun(new ExtensionChannel(this.connection.extensionRpcStub), id);
    }

    /**
     * Access Piconet-specific operations (USB-CDC adapter status).
     *
     * Addresses the loaded Piconet transport by the instance id that
     * EconetTransportService reports, discovered on first use. On a machine
     * with several Piconet transports use piconetInstance(id).
     */
    get piconet(): Piconet {
        if (this._piconet === undefined) {
            this._piconet = new Piconet(
                new ExtensionChannel(this.connection.extensionRpcStub),
                () => this.transport.routingId("piconet"),
            );
        }
        return this._piconet;
    }

    /**
     * Piconet-specific operations on one transport instance, addressed by
     * the id from bbc.transport.list().
     */
    piconetInstance(id: string): Piconet {
        return new Piconet(new ExtensionChannel(this.connection.extensionRpcStub), id);
    }

    /** Discover which Econet transport is active on the server. */
    get transport(): EconetTransport {
        if (this._transport === undefined) {
            this._transport = new EconetTransport(this.connection.econetTransportStub);
        }
        return this._transport;
    }

    /** Access the server-driven Extension UI framework. */
    get extensionUi(): ExtensionUi {
        if (this._extensionUi === undefined) {
            this._extensionUi = new ExtensionUi(this.connection.extensionUiStub);
        }
        return this._extensionUi;
    }

    /** Access the controllers attached to the machine (joysticks, ...). */
    get controllers(): Controllers {
        if (this._controllers === undefined) {
            this._controllers = new Controllers(this.connection.controllerStub);
        }
        return this._controllers;
    }

    /** Access the pointing device attached to the machine (mouse, tracker ball). */
    get pointer(): Pointer {
        if (this._pointer === undefined) {
            this._pointer = new Pointer(this.connection.pointerStub);
        }
        return this._pointer;
    }

    /** Access hardware indicators (LEDs, motor activity). */
    get indicators(): Indicators {
        if (this._indicators === undefined) {
            this._indicators = new Indicators(this.connection.indicatorStub);
        }
        return this._indicators;
    }

    /** Access System VIA (6522) state. */
    get systemVia(): Via {
        if (this._systemVia === undefined) {
            this._systemVia = new Via(this.connection.deviceInspectionStub, ViaId.SYSTEM);
        }
        return this._systemVia;
    }

    /** Access User VIA (6522) state. */
    get userVia(): Via {
        if (this._userVia === undefined) {
            this._userVia = new Via(this.connection.deviceInspectionStub, ViaId.USER);
        }
        return this._userVia;
    }

    /** Access CRTC (6845) state. */
    get crtc(): Crtc {
        if (this._crtc === undefined) {
            this._crtc = new Crtc(this.connection.deviceInspectionStub);
        }
        return this._crtc;
    }

    /** Access the machine's own real-time clock chip (the Integra-B's CDP6818). */
    get realTimeClock(): RealTimeClock {
        if (this._realTimeClock === undefined) {
            this._realTimeClock = new RealTimeClock(this.connection.deviceInspectionStub);
        }
        return this._realTimeClock;
    }

    /** Access Video ULA state. */
    get videoUla(): VideoUla {
        if (this._videoUla === undefined) {
            this._videoUla = new VideoUla(this.connection.deviceInspectionStub);
        }
        return this._videoUla;
    }

    /** The SAA5050 teletext character generator's state (Mode 7). */
    get saa5050(): Saa5050 {
        if (this._saa5050 === undefined) {
            this._saa5050 = new Saa5050(this.connection.deviceInspectionStub);
        }
        return this._saa5050;
    }

    /** Access addressable latch (IC32) state. */
    get addressableLatch(): AddressableLatch {
        if (this._addressableLatch === undefined) {
            this._addressableLatch = new AddressableLatch(this.connection.deviceInspectionStub);
        }
        return this._addressableLatch;
    }

    /** Access SN76489 sound chip state. */
    get sound(): Sound {
        if (this._sound === undefined) {
            this._sound = new Sound(this.connection.deviceInspectionStub);
        }
        return this._sound;
    }

    /** Access Tube ULA device state (side-effect-free inspection). */
    get tubeUla(): TubeUlaInspection {
        if (this._tubeUla === undefined) {
            this._tubeUla = new TubeUlaInspection(this.connection.deviceInspectionStub);
        }
        return this._tubeUla;
    }

    /** Access BBC BASIC workflow helpers. */
    get basic(): Basic {
        if (this._basic === undefined) {
            this._basic = new Basic(this);
        }
        return this._basic;
    }

    /**
     * Connect to the coprocessor's gRPC server.
     *
     * Queries the host's Tube status for the coprocessor's gRPC address,
     * then returns a new Beebium instance connected to the coprocessor.
     *
     * @param timeoutMs - Connection timeout in milliseconds (default 5000).
     * @returns A Beebium client connected to the coprocessor's gRPC server.
     * @throws ConnectionError if the coprocessor is not connected or the
     *     connection cannot be established.
     */
    /**
     * Get a Beebium client for the coprocessor processor.
     *
     * Returns a Beebium instance that shares the same gRPC connection
     * but routes debugger calls to the CoprocessorDebuggerControl service.
     *
     * @throws ConnectionError if no Tube coprocessor extension is active.
     */
    async connectCoprocessor(): Promise<Beebium> {
        const status = await this.tube.getStatus();
        if (!status.coprocessorConnected) {
            throw new ConnectionError("No Tube coprocessor is active");
        }
        return Beebium.fromCoprocessorStub(this.connection);
    }

    // =========================================================================
    // Emulated time helpers
    // =========================================================================

    /**
     * Wait until the guest has finished resetting and asked for typed input.
     *
     * The server reports the moment, after power-on or a Break, that the guest
     * first asks the MOS for typed input; until then the MOS and its ROMs are
     * still resetting. Typing needs no wait, since the server holds type-ahead
     * until then; this is for a caller that wants boot finished before doing
     * something else. Resolves at once if the guest is already ready.
     *
     * Requires: a running machine.
     * Leaves the machine: unchanged.
     *
     * @param options.readyWithin Emulated seconds since the reset for the guest
     *     to become ready (default 5; a normal boot takes well under one);
     *     null waits indefinitely, for a boot known to be slow.
     * @throws DebuggerError If the machine is stopped before the guest is
     *     ready, or the guest is not ready within `readyWithin`.
     */
    async waitUntilReady(options?: { readyWithin?: number | null }): Promise<void> {
        await this.keyboard.waitUntilReady(options);
    }

    /**
     * Run the emulator for the specified number of emulated seconds.
     *
     * Computes the cycle count from the clock speed and steps that many
     * cycles synchronously, stopping the emulator first if it is running.
     *
     * Requires: any run state.
     * Leaves the machine: STOPPED.
     *
     * @param seconds - Number of emulated BBC-time seconds to run.
     */
    async runForEmulatedSeconds(seconds: number): Promise<void> {
        const clockHz = await this.system.getClockSpeedHz() || 2_000_000;
        const cycles = Math.round(seconds * clockHz);
        if (await this.debugger.isRunning()) {
            await this.debugger.stop();
        }
        await this.debugger.stepCycles(cycles);
    }

    /**
     * Run until `n` more fields have started, and stop.
     *
     * A field starts at each vsync rising edge; the server counts them as the
     * `field` condition variable (also `crtc.getState().field`), which no reset
     * clears. The machine is stopped first if running; this reads the count
     * there, F, and runs to a server-side whole-address-space breakpoint on
     * `field >= F + n`, so the machine stops at the first instruction boundary
     * at or after the nth vsync rising edge after the stop. When that edge
     * completes a frame (every edge does in a progressive mode; every other one
     * in an interlaced mode such as MODE 7), the frame is the one stamped
     * `field == F + n`, and on the stopped machine `video.captureFrame()`
     * returns it.
     *
     * Requires: any run state.
     * Leaves the machine: STOPPED.
     *
     * @param n - Fields to run, at least 1.
     * @returns The execution state where the machine stopped.
     */
    async runFields(n: number = 1): Promise<ExecutionState> {
        if (!Number.isInteger(n) || n < 1) {
            throw new RangeError(`n must be an integer of at least 1, not ${n}`);
        }
        if (await this.debugger.isRunning()) {
            await this.debugger.stop();
        }
        const target = (await this.crtc.getState()).field + n;
        const bpId = await this.debugger.addBreakpoint(0x0000, {
            endAddress: 0x10000,
            condition: `field >= ${target}`,
        });
        try {
            // Subscribe, then run: a stop with a later sequence is this one.
            const iter = this.debugger.watchExecutionState();
            const initial = await iter.next();
            const runSequence = initial.value!.state.sequence;
            await this.debugger.run();
            for await (const event of iter) {
                if (!event.state.isRunning && event.state.sequence > runSequence) {
                    return event.state;
                }
            }
            throw new DebuggerError("Execution state stream ended without a stop event");
        } finally {
            await this.debugger.removeBreakpoint(bpId);
            if (await this.debugger.isRunning()) {
                await this.debugger.stop();
            }
        }
    }

    /**
     * Run the emulator until predicate returns true or the emulated time
     * budget expires.
     *
     * Execution proceeds in chunks of emulated time. At the end of each
     * chunk, the machine stops (via a server-side cycle-budget breakpoint),
     * the predicate is evaluated, and if false, the next chunk starts.
     * No wall-clock polling -- all timing is in emulated time.
     *
     * Requires: any run state.
     * Leaves the machine: STOPPED.
     *
     * @param predicate - Async function returning true when the condition is met.
     * @param emulatedSeconds - Maximum emulated time to run.
     * @param options.chunkSeconds - Emulated time per chunk (default 0.1s).
     * @returns true if the predicate was satisfied, false on timeout.
     */
    async runUntilOrTimeout(
        predicate: () => Promise<boolean>,
        emulatedSeconds: number,
        options: { chunkSeconds?: number } = {},
    ): Promise<boolean> {
        const { chunkSeconds = 0.1 } = options;
        const clockHz = await this.system.getClockSpeedHz() || 2_000_000;
        const totalBudget = Math.round(emulatedSeconds * clockHz);
        const chunkCycles = Math.round(chunkSeconds * clockHz);
        const startCycles = (await this.debugger.getState()).cycleCount;
        const deadlineCycles = startCycles + totalBudget;

        try {
            while ((await this.debugger.getState()).cycleCount < deadlineCycles) {
                const currentCycles = (await this.debugger.getState()).cycleCount;
                const chunkTarget = Math.min(currentCycles + chunkCycles, deadlineCycles);

                const bpId = await this.debugger.addBreakpoint(0x0000, {
                    endAddress: 0x10000,
                    condition: `cycles >= ${chunkTarget}`,
                });

                // Ensure stopped, subscribe to the stream, record the
                // sequence, THEN run. Any stopped event with a sequence
                // higher than the one recorded after run() is our breakpoint.
                if (await this.debugger.isRunning()) {
                    await this.debugger.stop();
                }
                const iter = this.debugger.watchExecutionState();
                const initial = await iter.next(); // consume initial state
                const runSequence = initial.value!.state.sequence;
                await this.debugger.run();
                for await (const event of iter) {
                    if (!event.state.isRunning && event.state.sequence > runSequence) break;
                }

                await this.debugger.removeBreakpoint(bpId);

                if (await predicate()) {
                    return true;
                }
            }
            return predicate();
        } finally {
            if (await this.debugger.isRunning()) {
                await this.debugger.stop();
            }
        }
    }

    /**
     * Hand the server this client launched off, to run on by itself.
     *
     * The server is released (SystemService.ReleaseFromLauncher): it no
     * longer exits with this process, nor writes to its pipes. This client
     * stops managing it, so close() then only disconnects, and nothing stops
     * it when this process exits. Reach it again with Beebium.connect(target).
     *
     * @throws BeebiumError if this client did not launch the server.
     */
    async detach(): Promise<void> {
        if (this.server === null) {
            throw new BeebiumError("cannot detach: this client did not launch the server");
        }
        await this.system.releaseFromLauncher();
        this.server.release();
        this.server = null;
    }

    /**
     * Close the connection and stop any managed server process.
     *
     * For managed servers (created via launch()), this first requests
     * graceful shutdown via RPC before stopping the process.
     */
    async close(): Promise<void> {
        // Try graceful RPC shutdown first if we're managing a server
        if (this.server !== null && this.server.isRunning) {
            try {
                const { ShutdownMode } = await import("./system.js");
                const response = await this.system.requestShutdown(
                    ShutdownMode.GRACEFUL,
                );
                if (response.accepted) {
                    await new Promise((r) => setTimeout(r, 100));
                }
            } catch {
                // If RPC fails, fall back to SIGTERM via stop()
            }
        }

        this.connection.close();

        if (this.server !== null) {
            await this.server.stop();
            this.server = null;
        }
    }

    /** Async dispose support (using `await using`). */
    async [Symbol.asyncDispose](): Promise<void> {
        await this.close();
    }
}
