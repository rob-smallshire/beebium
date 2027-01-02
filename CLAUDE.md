# CLAUDE.md

This file provides guidance to Claude Code when working with code in this repository.

## Project Overview

Beebium is a BBC Micro emulator with a radically different architecture inspired by Chromium's multi-process model. Rather than a monolithic application, Beebium separates the emulation core from frontends via gRPC, enabling platform-native UIs and parallel development of components.

## Working Principles

### Test-First Development

Write tests before implementation. The test suite is comprehensive, spanning three languages: ~200 C++ (Catch2) files under `tests/`, plus the Python (`clients/beebium-python-client/tests`) and TypeScript (`clients/beebium-typescript-client/tests`) client suites — several thousand test cases in total, covering 6502 instructions, VIA timing, disc operations, sound chip behaviour, video rendering, keyboard input, and gRPC services. Rather than quoting a total here (it rots), count them: `ctest --test-dir build --show-only=json-v1` for C++, `pytest --collect-only -q` in `clients/beebium-python-client`, and `npx vitest list` in `clients/beebium-typescript-client`. When adding new functionality:

1. Write a failing test that specifies the expected behaviour
2. Implement the minimum code to pass the test
3. Refactor while keeping tests green

Python test module names must be unique across the whole repository, not just within their folder: the test folders have no `__init__.py`, and pytest imports each test file by its bare module name, so two files called `test_debugger.py` in different folders stop collection of the whole suite with "import file mismatch". Give the files of a subsystem a prefix, as `tests/aes/test_aes_*.py` do. Do not import a `conftest.py` as a module; shared helpers go in a uniquely named module (CI checks this).

### Architecture Over Features

Prioritise clean separation of concerns, well-defined interfaces, and maintainable code over feature accumulation. The codebase uses policy-based design with templates for machine variants, allowing compile-time configuration without runtime overhead.

### Cycle Accuracy

The emulator aims for cycle-accurate behaviour where it matters (6502, VIA timers, CRTC timing). Use the extensive BBC Micro documentation in `docs/manuals_text/` as authoritative references.

## Architecture

### Process Model

```
beebium-server, invoked as beebium-model-b, beebium-master-128, ... (one executable; the model names are links to it, or `beebium-server <model>`)
    |
    +-- gRPC Services (VideoService, AudioService, KeyboardService, etc.)
    |
    +-- macOS Frontend (Swift/Metal) via Bonjour discovery
    +-- Linux / Raspberry Pi Frontend (Qt 6 Widgets / QRhi Vulkan) via Avahi discovery
    +-- Python Client (testing, automation)
    +-- Windows Frontend (WinUI 3 / C#, Win2D) via native DNS-SD discovery
```

### Core Design

- **Headless emulator server**: One multi-call executable, `beebium-server`, holds every machine variant and runs the one named by the name it was invoked as (`beebium-model-b`, `beebium-model-b-plus`, `beebium-model-b-plus-128k`, `beebium-model-b-romram`, `beebium-model-b-atpl-sidewise`, `beebium-model-b-watford-rom-ram`, `beebium-model-b-integra-b`, `beebium-master-128` are relative symlinks to it on Linux and macOS, tiny launchers on Windows) or by its first argument (`beebium-server master-128 start ...`). See `docs/deployment.md`, "One Executable"
- **gRPC for control**: All interaction via well-defined protocol buffers
- **Lock-free video/audio**: `OutputQueue` using moodycamel::ReaderWriterQueue for pixel streaming
- **Presets**: JSON documents the server lists (`list-presets`, each row with facets, keywords and a `base` flag marking the plainest machine of each model), resolves and validates; clients order the catalogue base machines first, then the rest, each group in natural order (client specification 5.1)
- **Policy-based machines**: `Machine<Hardware>` template with one hardware policy per variant (`ModelBHardware`, `ModelBPlusHardware`, `ModelBIntegraBHardware`, ...; see Hardware Policies below)

### gRPC Services

| Service | Proto File | Purpose |
|---------|------------|---------|
| VideoService | video.proto | Frame streaming, display configuration |
| AudioService | audio.proto | Audio sample streaming |
| KeyboardService | keyboard.proto | Key press/release, type-ahead |
| ControllerService | controller.proto | Controllers a person holds (joystick, ...): list, get and set their named axes and buttons |
| DiscService | disc.proto | Disc image mounting, drive status |
| CassetteService | cassette.proto | Cassette deck: insert/eject UEF, CSW and WAV tapes, live audio input (StreamAudio), play/record/stop/seek, deck status stream, the tape's signal map (GetTapeSignalMap), the append point (SeekToAppendPoint), blank tape templates (ListBlankTapes/CreateTape) |
| IndicatorService | indicator.proto | LED status (caps lock, disc activity) |
| SidewaysService | sideways.proto | Sideways ROM/RAM slot management |
| SystemService | system.proto | Pause/resume/reset, machine control, SystemInfo/host fingerprint, WatchServerStatus |
| NonvolatileService | nvram.proto | The non-volatile configuration store (the Master's CMOS, the Integra-B's): the bytes, and the firmware's *CONFIGURE options by key |
| DebuggerControl | debugger.proto | Breakpoints, memory access, host CPU state |
| CoprocessorDebuggerControl | debugger.proto | Family-agnostic debugger for a Tube coprocessor |
| DeviceInspection | debugger.proto | Reads device state safely under quiesce |
| TubeService | tube.proto | Tube / second-processor control |
| SerialService | serial.proto | MC6850 ACIA / serial-ULA host-serial bridge |
| EconetService | econet.proto | Econet enable/disable, station number, status and events (WatchEconetStatus) |
| EconetTransportService | econet_transport.proto | Econet transport (AUN/Piconet) configuration and discovery |
| PeripheralExtensionService | peripheral_extension.proto | Peripheral/extension discovery and configuration |
| ExtensionUiService | extension_ui.proto | Extension-supplied sidebar views (SubscribeView) and user actions (Dispatch) |
| ExtensionRpc | extension_rpc.proto | Shared channel for plugin-hosted typed RPCs, e.g. AunService (aun.proto), routed to a transport by instance id |

### Video Pipeline

- CRTC6845 generates timing signals
- VideoULA converts memory to pixel batches
- FrameRenderer assembles batches into BGRA32 framebuffer
- Double-buffered with VSYNC synchronisation
- Mode 7 teletext via SAA5050 character generator

### Clock Architecture

See `docs/clock-architecture.md` for the timing model. Key components:
- `ClockBinding` synchronises peripheral clocks
- `CpuBinding` manages 6502 cycle timing
- `VideoBinding` handles display timing
- `BusStretching` implements 1MHz bus delays

## Code Style

- **C++20** for core library (concepts, std::span, constexpr)
- **C11** for 6502 library (pure C, no C++ dependencies)
- **Swift** for macOS frontend
- **Python** for integration tests and automation
- File extensions: `.h/.c` for C, `.hpp/.cpp` for C++
- Use `_filename`, `_filepath`, `_dirpath`, `_dirname` suffixes (not ambiguous `_file` or `_dir`)

## Git Commit Messages

- Never include emojis
- Attribution trailers (Co-Authored-By, session links) at the end of the message are allowed
- Mentioning AI assistance in a commit message, a comment or a document is fine; there is no rule against it and nothing to check for

## Project Structure

```
beebium/
├── src/
│   ├── 6502/                    # Standalone C library (ported from B2)
│   │   ├── include/6502/6502.h
│   │   └── src/6502.c
│   ├── core/                    # Emulation core (C++)
│   │   ├── include/beebium/
│   │   │   ├── Machine.hpp, Machines.hpp
│   │   │   ├── ModelBHardware.hpp, ModelBPlusHardware.hpp
│   │   │   ├── ModelBPlus128KHardware.hpp, ModelBRomRamBoardHardware.hpp
│   │   │   ├── Via6522.hpp, KeyboardMatrix.hpp
│   │   │   ├── FrameBuffer.hpp, FrameRenderer.hpp
│   │   │   ├── AudioBuffer.hpp, OutputQueue.hpp
│   │   │   ├── Clock*.hpp, *Binding.hpp
│   │   │   └── devices/
│   │   │       ├── Crtc6845.hpp, VideoUla.hpp
│   │   │       ├── Sn76489.hpp, BankedMemory.hpp
│   │   │       └── Ram.hpp, Rom.hpp
│   │   └── src/
│   ├── service/                 # gRPC service implementations
│   │   ├── proto/*.proto
│   │   ├── include/beebium/service/
│   │   └── src/
│   ├── server/                  # The one server executable: a dispatch main plus one run_<model>() per variant
│   │   ├── main.cpp
│   │   ├── main_model_b.cpp
│   │   └── main_<model>.cpp
│   ├── discovery/               # Service advertisement and browse (Bonjour/Avahi/mDNS)
│   └── extensions/              # Plugins: Econet transports (aun, piconet), SCSI, serial, coprocessors, Music 5000
├── clients/
│   ├── macos/                   # Swift/Metal frontend
│   │   └── Beebium/
│   ├── linux/                   # Qt 6 frontend for Linux and Raspberry Pi (src/app, src/connection, src/display, src/preset, tests)
│   ├── windows/                 # WinUI 3 / C# frontend: BeebiumProtocol, BeebiumCore, Beebium, Beebium.Tests
│   └── python/                  # Python client for testing/automation
│       ├── src/
│       └── tests/
├── tests/                       # C++ unit tests (Catch2)
│   ├── test_6502.cpp            # Klaus functional test
│   ├── test_via6522.cpp         # VIA timer/interrupt tests
│   ├── test_sn76489*.cpp        # Sound chip tests
│   ├── test_grpc_*.cpp          # gRPC service tests
│   └── assets/                  # Test ROMs, disc images
├── docs/
│   ├── *.md                     # Component documentation
│   ├── discussion/              # Design discussions
│   └── manuals_text/            # BBC Micro manual transcripts
└── CMakeLists.txt
```

## Build System

### Prerequisites

- CMake 3.16+
- C++20 compiler (GCC 10+, Clang 12+, MSVC 2019+)
- vcpkg for dependencies (gRPC, protobuf)

### Building

```bash
mkdir build && cd build
cmake .. -DCMAKE_TOOLCHAIN_FILE=$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake
make -j$(nproc)
```

### Running Tests

```bash
cd build
ctest --output-on-failure
```

### Build Options

- `-DBEEBIUM_BUILD_TESTS=ON` (default): Build tests
- `-DBEEBIUM_ENABLE_SANITIZERS=ON`: Enable ASan/UBSan

### Build Targets

- `beebium-server`: the one server executable for every machine variant (Model B, B+, B+ 128K, the notional ROM/RAM, ATPL Sidewise, Watford ROM/RAM and Integra-B boards, and the Master 128; MOS 3.20, with preset `master-128-mos-3-50` for MOS 3.50). Its POST_BUILD step creates the eight `beebium-<model>` links beside it, so `build/src/server/beebium-model-b` and friends exist as before
- `beebium-servers`: `beebium-server` plus every plugin

## Key Components

### 6502 Library (`src/6502/`)

Pure C library for 6502 emulation. Supports NMOS and CMOS variants with cycle-accurate timing. Validated against Klaus Dormann's functional test suite.

### Machine Template (`Machine.hpp`)

```cpp
template <typename Hardware>
class Machine {
    // Policy-based design: Hardware defines memory map, peripherals
};
```

### Hardware Policies

- `ModelBHardware`: Standard BBC Model B (32K RAM, 16K sideways ROM)
- `ModelBPlusHardware`: Model B+ (64K RAM, shadow modes, integral BASIC/DFS)
- `ModelBPlus128KHardware`: B+ 128K (64K main RAM + 64K sideways RAM in four banks W/X/Y/Z)
- `ModelBRomRamBoardHardware`: Model B with a notional 16-slot ROM/RAM board
- `ModelBAtplSidewiseHardware`: Model B with the ATPL Sidewise board (slot 15 RAM-or-ROM, write-protect)
- `ModelBWatfordRomRamHardware`: Model B with the Watford Electronics ROM/RAM board
- `ModelBIntegraBHardware`: Model B with the Computech Integra-B board (shadow/private RAM, real-time clock)
- `Master128Hardware`: BBC Master 128 (LYNNE, HAZEL, ANDY, readable ROMSEL and ACCCON, the MC146818 on the System VIA, the keypad, the 1770 at &FE24, two Tubes, cartridge slots), on the `Cmos65C02` CPU policy

### VIA Implementation (`Via6522.hpp`)

Full 6522 VIA emulation including:
- T1/T2 timers with one-shot and continuous modes
- Port A/B with DDR and handshaking
- Interrupt flag/enable registers

### Sound Chip (`Sn76489.hpp`)

Texas Instruments SN76489 emulation with:
- 3 tone channels + 1 noise channel
- Verified against MAME reference implementation

### Disc Controller (`devices/` + `docs/disc-subsystem.md`)

Two controllers for the Model B's FDC socket, chosen with `--fdc`:
- Intel 8271 (`acorn-8271`): the original Model B controller, FM only, for DFS 0.90 to 1.22; modelled on the reverse-engineered chip behaviour
- WD1770 (`acorn-1770`): Type I-IV command set, for DFS 2.xx; built into the B+
- SSD/DSD/HFE image formats with automatic format detection
- A DFS ROM manifest warns when a fitted DFS needs the other controller

## Documentation

### Component Documentation (`docs/`)

- `client-specification.md` - The normative client behavioural specification: what any Beebium client lets a user accomplish and how each capability behaves, derived from the macOS client (the first implementation, not the canon), with Core and optional conformance profiles, mandatory versus platform-latitude versus macOS-only marked, testable scenarios, and the proto-to-capability map; Linux and later clients are built against it
- `clock-architecture.md` - Timing model and synchronisation
- `disc-subsystem.md` - Disc controller and image formats
- `cassette.md` - The cassette interface as built: the Serial ULA's cassette side, the UEF and CSW tape sources, WAV through the front-end model, live audio input, the deck, the signal map and the append point, CassetteService, the motor LED, presets and machine directories, `--tape`, where the GUI clients' deck is specified, and testing
- `live-input-routing.md` - Routing another program's audio into the cassette deck's live input: the macOS procedure with BlackHole and a Multi-Output Device (volume sliders, sample rate, pick the device again after a change), the PipeWire monitor route on Linux, and how to measure what the virtual device receives
- `sound-subsystem.md` - SN76489 and audio pipeline
- `video-subsystem.md` - Display rendering pipeline
- `grpc-server.md` - Service API documentation
- `machine-directory.md` - A machine's directory, transient or saved: layout, machine.json, the document file, battery-backed state (nvram/, extensions/<id>/nvram/), the lock, and Save of a running machine
- `lifecycle-management.md` - Connection liveness (heartbeat, graceful/crash/unreachable), client teardown, window/server shutdown, and the rules behind them
- `screen-text-library.md` - Reading text off the screen: the standalone recognition library and its CLI
- `tube-subsystem.md` - The Tube as built: hardware reference, the coprocessor contract in summary, execution, debugger, plugins and firmware
- `coprocessors-getting-started.md` - The user's path through the coprocessors (#52): the presets, library discs by id, where BASIC runs and Hi-BASIC by `*FX142`, the 65C102 support disc, the AES's `A*` prompt and its six discs, Pandora's `*` prompt and a first panasm program on the 32016, Panos on the preset's hard disc (`*Panos` from the ADFS the preset starts in, the date, a FORTRAN program) and the seven Panos floppies, and how to get out
- `console.md` - The session console (#364): `beebium-console` on the Python client, which types a line at a machine and prints everything it answers through the MOS's serial copy and the `rpc-serial` extension, complete and in order however long; `launch`/`attach`/`run`/`read`/`screen`/`arm`/`put`/`get`/`stop`, prompts per environment, files by a DFS floppy, the watchpoint that keeps the copy on through Panos and Break, speeds, and limits; made for a Claude Code session writing C under Panos on the 32016, and proved by compiling, linking and running from the floppy
- `tube-coprocessor-contract.md` - The normative coprocessor contract and the step-by-step record of the architecture programme
- `coprocessor-extension-guide.md` - How to add a new coprocessor (Z80, 6809, 80186...) as a plugin
- `32016-coprocessor.md` - The Acorn 32016 Co-Processor as built (and, in its own section, the Cambridge Workstation's board as a second plugin), leaning on the public NS32000 Guide and ns32k-probe rather than repeating them: the plugin, flag and preset; the three-layer architecture (a Beebium-free `ns32k/` core ported from the research's timing model, the board as its memory interface, the Beebium side for the run loop, plugin and debugger), what the guide leaves out (the board's decoding, Tube window, undriven lines, interrupt wiring, refresh), running in step with the BBC (three clocks a host cycle, cycle-level Tube deferral with a replay log); fidelity by the 3,067-loop oracle (0.58 % mean, equalled exactly), the probe records and CONFORM as the definition of done, where fidelity stops, and the measured, inferred and guessed behaviours; `rom` and `ram`, `clock`, `chip_revision` (K/D or R/E) and `rom_wait` (the co-processor's LK3 link, 0 to 2 wait states on the ROM; the ACW board has none, its TCU waiting on every cycle), the compile-time switches, Pandora and panasm, the three firmware images, the second oracle (3,681 loops on a 10 MHz R/E board, 0.72 % mean), maintenance rules (generated clocks table pinned to an ns32k-probe commit, oracle regeneration, constants that move together), and the tests
- `emulation-thread-ownership.md` - Who owns emulated state and how a service or extension reaches it safely from a gRPC thread: the pause/quiesce primitive, the busy scope, and the TSan witnesses that enforce it
- `keyboard.md` - Keyboard matrix and input handling
- `keyboard-mapping-files.md` - The cross-client keyboard mapping file format (version 2): physical keys named by W3C code values, host modifiers, BBC keys by catalogue name, platform escape entries, resolution order, the built-in mappings, conformance corpus, and the conversion from the macOS client's version 1 form (#231)
- `frontend-modifier-keys.md` - How a front-end must translate host modifier keys (SHIFT/CTRL) to avoid stuck-modifier desync; platform-independent rules plus macOS specifics, for future front-ends
- `frontend-local-server-gating.md` - How a front-end discovers whether the server shares its filesystem (SystemInfo.host_fingerprint), and which path-exchanging features must be gated on it; platform-independent rules plus macOS specifics, for future front-ends
- `frontend-sleep-wake.md` - How a front-end survives host sleep: present-on-frame for display sleep, and a platform-abstracted wake signal driving active reconnect for full system sleep; for future front-ends
- `performance.md` - Measuring what a headless server costs on a slow host (a Raspberry Pi above all): the three numbers, the pacing statistics, thread names, the profiling build, `tools/perf/profile_server.py`, the Pi baseline and what an SPSC ring needs
- `performance-opportunities.md` - Profiling data from hosts beyond the Pi (the x86-64 symbol-level profile of December 2026: subsystem shares, the Tube, the Master, MODE 2, wake-ups at speed 1), the five ranked optimisation opportunities with what each delivered on the Pi 5 (memory page table, serial quiet path, Tube sliver cost, pixel-batch hand-off; event-driven VIAs still open), the five-host pacing data behind the calibrated 1 ms tick, and the render loop's poll
- `indicators.md` - LED status indicators
- `printer-port.md` - The parallel printer port as built: the hardware and the MOS driver, `PrinterPortDevice` and the `CentronicsReceiver` handshake, busy versus offline, and the four sinks (`file-printer`, `job-file-printer`, `tcp-printer` over raw TCP 9100, `host-parallel-printer` on the host's lp device) with field notes on network printers and USB-to-IEEE 1284 adapters
- `analogue-port.md` - The uPD7002 analogue-to-digital converter as built: the registers at &FEC0-&FEDF, status semantics, the measured conversion-time model (8-bit line, 12-bit sawtooth) in 1 MHz clocks, EOC into System VIA CB1, the no-reset rule across Break, the unplugged-port decision, inspection and testing; the port and its device seam; controllers (devices a person holds, publishing named axes and buttons a client sets through ControllerService), the built-in joystick, and the Voltmace Delta 14B/1 adapter in the analogue and user ports together (#98)
- `music-5000.md` - The Hybrid Music 5000 / 3000 synthesiser as built: its architecture as a plugin on the 1 MHz bus and a source of audio frames, the framework it rests on, its lifecycle and configuration, JIM paging, the register map and the sixteen-channel DSP modelled from the original schematic and the AM6070 datasheet, the fourth-order analogue output filter and the 46875 to 48000 Hz resampler, the audio frame field it fills, presets, and the known simplifications; `docs/music5000/` holds the reference material and `hardware-model.md`, the normative register-transfer description
- `master-128.md` - The BBC Master 128 as built: the memory and the ROMSEL/ACCCON paging rules (X, E's SYNC rule, Y, D, TST, IRR, ITU, IFJ), the SHEILA and 1 MHz maps and the stale data bus, the MC146818 on the System VIA with the Welcome Guide CMOS seed and the master-128-cmos unit, the keypad, the 1770's Master latch, the two Tubes and placement with `at`, FRED/JIM by IFJ, the cartridge slots whose cartridges provide their banks, the modem connector, LK18/LK19, the presets, the debugger names, the tests, and what is unverified (#189)
- `pointing-devices.md` - Pointing devices on the User Port as built (#211): the AMX Mouse's raw-quadrature wiring, the `QuadratureEngine` (a count is a whole four-phase cycle, the level wave settled before each pulse edge, the 2,048-tick ceiling the AMX ROM's interrupt latency dictates, the bounded backlog), `PointerWiring` (the AMX and RB2 maps), the `PointingDevice` seam and registry, the `amx-mouse` and `marconi-rb2-trackerball` plugins over one `QuadraturePointerExtension`, why polling OSWORD 64 loses counts, `PointerService`, the observer that finds the guest's pointer variables (library sidecar `pointers` list tried on every batch, per-user cache, passive search in two regimes) and the follower (converged within a character cell, constrained after 48 motionless counts), the macOS and Linux clients' cursor-by-ownership rule with the View menu's "Host Pointer" states (Hidden, Shown When Apart, Shown), the paced emission of a count or two owed and the frame-phase finding behind it, the two AMX ROM releases (3.41 for the B family, M3.61 for the Master, which starts at Ctrl-Break) and the Model B AMX Mouse preset (the Master has none, by decision) and the AMX software in the library keyed to the hardware, and the tests
- `sideways-slots.md` - Sideways ROM/RAM topology, validation rules, motherboard links, and the PALPROM carrier (#335): a bank-switched 32K to 128K ROM in one socket whose PAL equations come from its library sidecar's `palprom` block, compiled when fitted
- `deployment.md` - Installed layout and runtime ROM/preset discovery
- `python-debugger-repl.md` - Driving a running server from a Python REPL as a command-line debugger: connect, stop and run, registers and disassembly, peek/bus and named-region memory access, stepping, conditional breakpoints and watchpoints with the machine's condition names, run-for-cycles and run_to, with a transcript from a Master 128 session
- `preset-schema.md` - The preset file format: every key, path resolution, which models accept what, CLI-over-preset precedence, resolve-preset and describe-preset-schema
- `packaging.md` - Server distribution: the self-contained static `.deb`/`.tar.gz` bundles, platforms, CI, status
- `versioning-and-compatibility.md` - Monorepo versioning (bump-my-version) and the protocol fingerprint compatibility handshake

### Design Discussions (`docs/discussion/`)

- `debugger-capabilities.md` - Debugging features roadmap
- `windows-client-spike.md` and `windows-client-architecture.md` - The Windows client: the WinUI 3 / C# feasibility spike (discovery by the native DNS-SD API, gRPC, frames on a Win2D swap chain, WASAPI audio with client-side mixing) with its outcome, and the architecture note that carries its findings as decisions, with the threading model, keyboard (AltGr, Alt-based shortcuts), audio, discovery, the per-user tree, build, packaging and milestones (non-normative)
- `raspberry-pi-linux-client-discussion.md` and `linux-client-architecture.md` - The Linux / Raspberry Pi client: the three-contract approach (server capabilities, client specification, platform presentation) and the Qt 6 / Vulkan architecture note (non-normative)
- `memory-interface-design.md` - Python debugger API
- `pointing-devices.md` - The design for pointing devices on the User Port (#211): one quadrature engine behind the AMX and RB2 pin maps, `PointerService`, the correspondence loop that observes the guest's own pointer (passive discovery of its variables in memory, the sprite observer), hover as the one host mode with capture a command, the host cursor hidden by ownership not recognition, and the rule that no client test touches the real cursor; `docs/pointing/emulator-survey.md` is the survey behind it
- `session-console.md` - Driving a machine from a Claude Code session, for writing programs with Acorn C under Panos: keyboard in, the serial copy (`*FX3,1` through `rpc-serial`) as the lossless output stream, files by floppy with oaknut, the screen as a check, a command-line tool on the Python client rather than an MCP server, and why not a Pi1MHz emulation
- `library-design.md` - The library of shipped ROM, floppy disc and tape images (#321): the model (sidecar manifests, bare names as library references, server-decided usability, per-user working copies), the chevron Library menus and ROM pickers, LibraryService and the CLI, CI and curation; the schema is `docs/library-manifest.md`
- `nonvolatile-configuration.md` - The Master's CMOS (and the Integra-B's, and one day the Compact's EEPROM) as a semantic-free store of bytes with a firmware vocabulary on top (`acorn-mos-3`: the `*CONFIGURE` words, their bytes, bits and encodings), the preset key `nvram` with `configure` words and raw `bytes`, the apply order (seed, preset, command line, until the machine has saved its own), `--auto-boot` and `--screen-mode` on every model plus `--configure` in `*CONFIGURE`'s own text and `--nvram-byte`, a small NonvolatileService, the configurator section from the schema, and the rounds (#332, #308)
- `master-128-research.md` - The BBC Master 128 against the B and B+ (65SC12, ACCCON and the shadow rule, the SHEILA map, the 1770 latch, the MC146818 on the System VIA, the keypad, the internal and external Tube, cartridges, the modem connector), how B2, B-Em, BeebEm and beebjit model it, what Beebium adds, decisions, and what to measure on a real Master (#189)
- `acw-32016-board.md` - The Acorn Cambridge Workstation's "Large 32016 Second Processor" board read from the ACW 443 service manual's circuit diagram (rejoined sheets in `acw/`): a different board from the co-processor, not a bigger one; 10 MHz from a 20 MHz crystal, one TCU wait state on every bus cycle, 128 x 41256 in eight 512 KB banks by A19 to A21 with nothing above 4 MB and no provision for more, devices in the top megabyte only with A19 undecoded, the ROM at every address while booting, eight configuration bits, the refresh interval link, the Tube decoded without ST3 so interrupt-acknowledge cycles read its register 1, the clock pause wired in, FPU fitted and an MMU designed for but not fitted; evidence and confidence per statement, what the manual lacks, and the recommendation of a separate extension over the shared core

### Reference Material (`docs/manuals_text/`)

Complete transcripts of BBC Micro documentation:
- BBC User Guide
- Advanced User Guide (hardware details, OS calls)
- ACW 443 Service Manual (the Acorn Cambridge Workstation, 1987: chapter 5 is the 4 MB 32016 board; its circuit diagrams are in `docs/discussion/acw/`, with the I/O processor's sheet, which is in effect the Model B+ circuit diagram)

## Reference Codebases

| Codebase | Location | Notes |
|----------|----------|-------|
| B2 | `/Users/rjs/Code/b2` | Architecture inspiration, 6502 source |
| BeebEm-Mac | `/Users/rjs/Code/beebem-mac` | Peripheral reference |
| B-Em | `/Users/rjs/Code/b-em` | Tube co-processor patterns |

## Known Issues & Workarounds

### Protobuf Map Hash Bug (x86_64 macOS)

**Problem**: `google::protobuf::Map::find()`, `count()`, and `at()` fail to locate keys that exist and are accessible via iteration. This manifests on x86_64 macOS but not arm64.

**Root cause**: Since protobuf v22, `google::protobuf::Map` uses `absl::hash` with a non-deterministic seed. After gRPC serialization/deserialization, the hash buckets can become inconsistent, causing lookups to fail even though the data is intact.

**Symptoms**:
- `map.size()` returns correct count
- Iteration shows correct keys and values
- `map.find(key)` returns `end()`
- `map.count(key)` returns 0
- `map.at(key)` throws "key not found"

**Workaround**: Use iteration-based lookup instead of hash-based lookup. See `tests/test_grpc_indicator.cpp` for helper functions: `proto_map_find()`, `proto_map_contains()`, `proto_map_get()`.

**References**:
- https://github.com/protocolbuffers/protobuf/issues/15069
- https://github.com/protocolbuffers/protobuf/issues/18097

**Affected code**: Any C++ code that receives a `google::protobuf::Map` via gRPC and uses `find()`/`count()`/`at()` for lookup. Currently worked around in indicator service tests; may need similar treatment in client code.

## Current State (February 2026)

### Fully Implemented

- 6502 CPU (NMOS/CMOS, cycle-accurate)
- Eight machine variants (Model B, B+, B+ 128K, Model B with the notional ROM/RAM, ATPL Sidewise, Watford ROM/RAM and Integra-B boards, and the Master 128)
- 6522 VIA (System and User) with full timer and interrupt support
- 6845 CRTC with display timing
- Video ULA with all display modes (0-7)
- SN76489 sound chip
- Intel 8271 and WD1770 disc controllers with SSD/DSD/HFE support
- Cassette interface (UEF and CSW tapes, and WAV recordings through a model of the LM324 input stages) through the Serial ULA's data separator and high-tone detector, with the deck, CassetteService and the motor LED; recording on UEF tapes through the Serial ULA's tone synthesiser, written back to the tape's file; blank tape templates (C15 to C90) with `list-blank-tapes`/`create-tape`; live audio input streamed by a client (StreamAudio) through a primed ring
- Hybrid Music 5000 / 3000 synthesiser on the 1 MHz bus (plugin `hybrid-music-5000`), with the board's analogue output filter; JIM paging is owned by the bus port so several 1 MHz bus devices coexist
- PALPROM carriers in any ROM socket (`PalpromCarrier`, #335): the PAL's equations are data in the ROM's library sidecar, compiled at fit time, so the ten known carriers (Computer Concepts, Acornsoft, PRES, Watford) need no code of their own; thirteen such ROMs are in the library, Inter-Word, SpellMaster, the View trilogy and AMX Design among them
- Pointing devices on the user port, the AMX Mouse (plugin `amx-mouse`) and the Marconi RB2 Tracker Ball (plugin `marconi-rb2-trackerball`), as one shared `QuadraturePointerExtension` body with a wiring and names each: raw quadrature from a `QuadratureEngine` in emulated time, tested against the AMX Super ROM on the Model B and the Master 128 and against the Softball disc's Paintball and the Acorn RB2 Pointer ROM; `PointerService` carries a client's pointer, the server finds the guest's pointer variables (library sidecar, per-user cache, then a passive search that learns a word's gain from settled samples, finds words in any units and places them from their stops at the screen's edges) and keeps the guest pointer under the host's, and the macOS and Linux clients hide the host cursor by ownership, with no capture mode (#211, `docs/pointing-devices.md`)
- Non-volatile configuration (#332, #308): the Master's CMOS and the Integra-B's IBOS store as bytes (`NonvolatileStore`) with the firmware's `*CONFIGURE` words as a vocabulary on top (`acorn-mos-3`, `integra-b-ibos`), a preset's `nvram` key, `--configure`, `--nvram-byte`, `--auto-boot` and `--screen-mode` on every model, `NonvolatileService`, the `nvram` schema section with labelled choices, named values for the numbers that have them (serial speed, data format, printer destination, TV position, IBOS's OS mode), TV position and interlace as two options, and slot options marked `refers_to: sideways_slot`; the Configuration section built from it in the macOS, Linux and Windows New Machine dialogs (#404, #405), which offer a named number as a pop-up and a slot option by what the draft puts in each slot
- Keyboard matrix with type-ahead
- Tube coprocessors as plugins: Acorn 6502 Second Processor (3 MHz), 65C102 Co-processor (4 MHz), the Acorn ARM Evaluation System (`acorn-aes-coprocessor`: a 6.67 MHz ARM1 with 2 or 4 MB, the Executive 1.00 ROM bundled, contributed from James Sargent's AESulator, #313) the Acorn 32016 Second Processor (`acorn-32016-coprocessor`: an NS32016 at 6 MHz, or 8 or 10 by `clock`, with NS32081 and 128 KB to 1 MB, its timing fitted to 3,067 measured loops at 6 MHz and 3,681 at 10 MHz with DRAM refresh and the ROM's wait states modelled, Pandora V0.61/V1.00/V2.00 bundled, preset `model-b-plus-32016-copro` with Panos 1.40 installed on a 30 MB SCSI hard disc under ADFS 1.40, and the seven Panos floppies in the library, which require the `ns32016` coprocessor family) and the Cambridge Workstation's Large 32016 Second Processor (`acorn-acw-32016-coprocessor`, `--tube-acw-32016`: the same core and Pandora over a different board read from the ACW 443 service manual's circuit diagram, 10 MHz or 8 by `clock`, one wait state, 512 KB to 4 MB, RAM once at 0 to 3FFFFF, interrupt acknowledges read the Tube; unmeasured; preset `model-b-plus-large-32016-copro`, the B+ co-processor preset with this board and ADFS 1.30, proven lossless at 8 and 10 MHz; a true ACW 443 preset is later work), single-threaded host-time-driven contract, family-agnostic debugger
- gRPC service layer (20 services)
- macOS frontend with Metal rendering
- Linux / Raspberry Pi frontend (Qt 6 Widgets, QRhi on Vulkan) built against `docs/client-specification.md`: all eight sidebar modes, the New Machine configurator, the preset library, screen text selection and Copy As, Meta / Ctrl+Alt application shortcuts; per-distribution `.deb` packages (Debian 13, Ubuntu 26.04)
- Service advertisement AND browse/discovery over mDNS on all platforms: macOS (Bonjour), Linux (Avahi, dlopen'd), Windows (dual-provider: Apple Bonjour dnssd.dll when installed, else native DnsService*, selected at runtime). Full bidirectional AUN peer discovery everywhere
- Econet: MC6854 ADLC with the four-way handshake, and two transports as plugins: AUN (UDP; mDNS peer discovery, the per-user aun-map.json map file, `--station auto`) and Piconet (a USB bridge to a real Econet network). See `docs/networking.md`
- Python test client

### Future Work

- Windows frontend: milestones 1 to 3 (a machine window that runs, sound and storage, the whole shell) landed December 2026; release follows: packaging, the workflow, registering `beebium://` and the machine document with Windows (#384, `docs/discussion/windows-client-architecture.md`)
- Linux client: Flatpak packaging
- CRT shader pipeline
