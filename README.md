<p align="center">
  <img src="docs/images/beebium-logo.png" alt="The Shape of Beebium: a sunset over a mirrored floor with a cylinder, a cuboid and a pyramid" width="256">
</p>

# Beebium

<p align="center">
  <a href="https://github.com/rob-smallshire/beebium/actions/workflows/ci.yml"><img src="https://github.com/rob-smallshire/beebium/actions/workflows/ci.yml/badge.svg?branch=master" alt="CI"></a>
  <a href="https://github.com/rob-smallshire/beebium/actions/workflows/ci.yml"><img src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2Frob-smallshire%2Fbeebium%2Fbadges%2Ftests.json" alt="Test count"></a>
</p>

A different take on a BBC Micro emulator, with a Chromium-inspired architecture.

## Overview

Beebium emulates the BBC Micro family as a **headless server** that clients drive over gRPC. The server knows nothing about windows or menus; the clients know nothing about 6502s. That split is why there is a native Swift/Metal app on macOS, a Qt/Vulkan app on Linux and the Raspberry Pi, a WinUI 3 app on Windows, a Python library and a TypeScript library, each idiomatic on its platform and all driving the same emulation. It is also why a server can run on a Raspberry Pi while the app runs on a laptop, found over Bonjour; why a test suite, a CI pipeline or an IDE can drive a machine with no screen at all; and why an emulated Level 3 file server can serve a real Econet.

**Beebium's primary goal is to serve as a foundation for tools for creating new software for the BBC Micro and its coprocessors.** Games run, and run accurately, but the emphasis is on the machine as a thing to program, measure, inspect and automate.

### The machines

Eight variants, each a compile-time hardware policy: the **Model B**, the **B+**, the **B+ 128K**, the **Master 128** (MOS 3.20 or 3.50, with its CMOS configuration, keypad, ACCCON paging, the 1770 latch, both Tubes and the cartridge slots; [docs/master-128.md](docs/master-128.md)), and a Model B with the **ATPL Sidewise**, **Watford ROM/RAM** or **Computech Integra-B** board, or a notional 16-slot ROM/RAM board.

- **Cycle-accurate 6502 and 65C12**, with the 6522 VIAs, 6845 CRTC, Video ULA, SN76489 and 1 MHz bus stretching verified against hardware measurements: dp111's instruction timing suite, beebjit's VIA data, jsbeeb's tests and MAME's sound-chip research ([docs/clock-architecture.md](docs/clock-architecture.md))
- **Discs** — Intel 8271 and WD1770 controllers; SSD and DSD (DFS), ADFS (`.adf`/`.adl`/`.adm`/`.ads`) and HFE flux-level images, all with read/write ([docs/disc-subsystem.md](docs/disc-subsystem.md))
- **Cassettes** — UEF and CSW tapes and WAV recordings, decoded through a model of the machine's analogue input stages and the Serial ULA; recording back to tape; live audio in ([docs/cassette.md](docs/cassette.md))
- **Video** — every display mode, Mode 7 through a SAA5050 model with its own line counter, and screen text you can read back in any mode ([docs/video-subsystem.md](docs/video-subsystem.md), [docs/screen-text-library.md](docs/screen-text-library.md))
- **Non-volatile configuration** — the Master 128's CMOS and the Integra-B's IBOS settings as the firmware's own `*CONFIGURE` words: in a preset, on the command line (`--configure "BOOT, FILE 13"`, `--auto-boot`, `--screen-mode`), over gRPC and in every app's New Machine dialog, with the raw bytes underneath for any other operating system

### Peripherals, as plug-ins

Every peripheral is a loadable extension on one of the machine's connectors: the Tube, the user port, the 1 MHz bus, the serial port, the analogue port, the Econet socket ([docs/sideways-slots.md](docs/sideways-slots.md), [docs/coprocessor-extension-guide.md](docs/coprocessor-extension-guide.md)).

- **Coprocessors** — the Acorn 6502 Second Processor and 65C102 Co-processor; the Acorn ARM Evaluation System (an ARM1 with 2 or 4 MB, from James Sargent's [AESulator](https://github.com/acheton1984/AESulator)); the Acorn 32016 Second Processor (NS32016 and NS32081 with Pandora, its instruction timings fitted to thousands of loops measured on a real board, and Panos 1.40 on a hard disc in its preset; [docs/32016-coprocessor.md](docs/32016-coprocessor.md)); and the Cambridge Workstation's 4 MB 32016 board, read from the ACW 443 service manual ([docs/tube-subsystem.md](docs/tube-subsystem.md), [docs/coprocessors-getting-started.md](docs/coprocessors-getting-started.md))
- **Econet** — a 68B54 ADLC with the four-way handshake over two transports: **AUN** over UDP, with peers found over mDNS; and **Piconet**, a USB bridge to a real Econet, so an emulated machine, a Level 3 file server among them, is a station on your real network ([docs/networking.md](docs/networking.md))
- **Storage** — the Acorn SCSI host adapter and hard-disc images; per-user working copies of the shipped discs; machines saved with their discs and battery-backed state in a directory you can move ([docs/machine-directory.md](docs/machine-directory.md))
- **Sound** — the Hybrid Music 5000 and Music 3000 on the 1 MHz bus, modelled from the schematic down to the analogue output filter ([docs/music-5000.md](docs/music-5000.md))
- **Pointing devices** — the AMX Mouse and the Marconi RB2 Tracker Ball as raw quadrature in emulated time; the server finds the guest's own pointer and keeps it under the host's, so there is no capture mode ([docs/pointing-devices.md](docs/pointing-devices.md))
- **Serial and printer** — the 6850 ACIA to a host serial port, IP232, RFC 2217 or a loopback; the Centronics port to a file, a network printer or a USB parallel adapter ([docs/printer-port.md](docs/printer-port.md))
- **Analogue port** — the uPD7002 with its measured conversion times, a joystick, and the Voltmace Delta 14B/1 adapter ([docs/analogue-port.md](docs/analogue-port.md))
- **ROMs** — a library of ROM, disc and tape images with provenance sidecars ([docs/discussion/library-design.md](docs/discussion/library-design.md)); PALPROM carriers whose bank-switching PAL equations are data in the sidecar, so Inter-Word, SpellMaster and the View suite fit any socket

### The apps

Three native apps built to one behavioural specification ([docs/client-specification.md](docs/client-specification.md)), variations on a theme rather than ports of each other: a machine window with a sidebar for storage, memory, sound, peripherals and the debugger; a New Machine dialog generated from the server's own description of what a model accepts; a catalogue of ready-made presets with screenshots; screen text selection and copy in any mode, teletext included; and a machine document you can save, reopen and pass on.

### For programmers

The Python and TypeScript clients launch a machine, type at it, read its screen in any mode, peek and poke memory, mount discs and drive a debugger with breakpoints, watchpoints and conditions named after the machine's own signals ([docs/python-debugger-repl.md](docs/python-debugger-repl.md)). A session console types a line at a machine and returns everything it prints, complete and in order ([docs/console.md](docs/console.md)). Twenty gRPC services define the boundary ([docs/grpc-server.md](docs/grpc-server.md)), with a protocol fingerprint so a mismatched client and server refuse each other politely ([docs/versioning-and-compatibility.md](docs/versioning-and-compatibility.md)).

## Get Beebium

The complete emulator — the app, the servers, the ROMs, presets and extensions — is published on the [releases page](https://github.com/rob-smallshire/beebium/releases/latest).

### The macOS app

The full BBC Micro emulator in a single download. Grab the DMG for your Mac from the [latest release](https://github.com/rob-smallshire/beebium/releases/latest), open it, and drag **Beebium** into your Applications folder — there are separate builds for Apple Silicon (`macos-arm64`) and Intel (`macos-x86_64`). Or install it with Homebrew:

```bash
brew install --cask rob-smallshire/beebium/beebium-gui
```

Requires macOS 13 (Ventura) or newer.

### The Linux app

On Debian 13 (trixie) and Raspberry Pi OS (trixie), or Ubuntu 26.04 LTS, `amd64` or `arm64`, download the `beebium-client` package for your distribution (`.debian13` or `.ubuntu26.04` in its name) and `beebium-server` from the [latest release](https://github.com/rob-smallshire/beebium/releases/latest), and install both with `apt`, so their dependencies come too:

```bash
sudo apt install ./beebium-client_*.debian13_arm64.deb ./beebium-server_*_arm64.deb
```

Then start **Beebium** from the desktop's menu. The app finds the servers by itself; if you keep them somewhere else, say where in *Settings > Configure Beebium*.

### The Windows app

On Windows 10 (version 1809 or newer) or Windows 11, x64 or Arm64 (Windows 11 only), download the `Beebium-<version>-windows-x64-setup.exe` or `-arm64-setup.exe` installer from the [latest release](https://github.com/rob-smallshire/beebium/releases/latest) and run it, or install both the app and the servers with Scoop:

```powershell
scoop bucket add beebium https://github.com/rob-smallshire/scoop-beebium
scoop install beebium-gui beebium-server
```

Neither the installer nor the app is code-signed, so Windows may warn before a downloaded copy first runs: choose More info, then Run anyway. Scoop's copies give no warning. The app finds the servers by itself when Scoop installed them, when they are on the `PATH`, or when they sit in a `server` folder beside it; otherwise choose their folder with *File > Settings...*. See `clients/windows/README.md` for the zips.

### Headless servers, for developers

Drive Beebium from the **Python** or **TypeScript** client, from **CI**, or from your own **gRPC** client — or point the macOS app above at a server running on another machine (it discovers them on your LAN automatically via mDNS/Bonjour). Each package puts `beebium-server`, which runs every machine variant, on your `PATH` under each model's name (`beebium-model-b`, `beebium-master-128`, ...), with the ROMs, presets, library and extensions bundled.

- **Any platform (Python)** — `pip install beebium beebium-server` (`beebium` is the client library; `beebium-server` ships the servers)
- **Linux** — self-contained `.deb` (Debian / Ubuntu / Raspberry Pi OS) and `.rpm` (Fedora / RHEL / openSUSE) for `amd64` and `arm64`, or a `.tar.gz` for any distro
- **macOS** — `brew install rob-smallshire/beebium/beebium-server` on Apple Silicon, or a self-contained tarball (Apple Silicon or Intel)
- **Windows** — `scoop bucket add beebium https://github.com/rob-smallshire/scoop-beebium` then `scoop install beebium-server`, or a self-contained zip

Direct download links for every package are on the [releases page](https://github.com/rob-smallshire/beebium/releases/latest).

## Architecture

![Beebium architecture: clients drive headless emulator servers over gRPC](docs/images/architecture.svg)

One executable, `beebium-server`, holds every machine variant as a compile-time hardware policy and runs the one it is invoked as. Twenty gRPC services are the whole boundary between it and any client: video frames and audio through lock-free queues, so a client may drop frames while the emulation runs on; keyboard, discs, cassette, controllers and pointers in; the debugger, device inspection and the non-volatile store under a pause-and-quiesce discipline that keeps gRPC threads off emulated state ([docs/emulation-thread-ownership.md](docs/emulation-thread-ownership.md)). Peripherals are plug-ins loaded onto the machine's connectors. Servers advertise themselves over mDNS (Bonjour, Avahi, DNS-SD) and the apps find them, on this machine or another.

## Usage

If you installed the **macOS app**, just launch it and choose a machine — everything it needs is inside the bundle.

To drive Beebium programmatically — for testing, automation, or CI — use the Python client. Install it, with the optional server wheel, from PyPI:

```bash
pip install beebium beebium-server
```

With `beebium-server` present, `launch()` needs no arguments: it finds the server and its ROMs in that wheel.

```python
from beebium.client import Beebium

with Beebium.launch() as bbc:
    bbc.expect("BASIC")             # wait for the BASIC prompt
    bbc.keyboard.type("PRINT 2+2")
    bbc.keyboard.press_return()
    print(bbc.expect("4"))          # -> 4
```

The client can type on the keyboard, read the screen in any display mode, peek and poke memory, drive the debugger, and mount discs. See the [Python client README](https://github.com/rob-smallshire/beebium/tree/master/clients/beebium-python-client) for the full API, the pytest `bbc` fixture, and more examples. A [TypeScript client](https://github.com/rob-smallshire/beebium/tree/master/clients/beebium-typescript-client) (`npm install @beebium/client`) offers the same control from Node.

## Building from source

You need this only to **contribute to Beebium** or to run an unreleased version — users should install from the channels under [Get Beebium](#get-beebium).

### Prerequisites

- CMake 3.16+ and a C++20 compiler (Clang 14+, GCC 11+)
- gRPC and Protobuf — via Homebrew on macOS (`brew install cmake grpc protobuf`), your distro's `-dev` packages on Linux, or vcpkg on Windows
- Catch2 v3.x is fetched automatically
- For the Python client: Python 3.12+

### Server and core

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

The server executable, `beebium-server`, lands in `build/src/server/` with each machine model's name beside it (`beebium-model-b`, `beebium-master-128`, ...); the `beebium-servers` target builds it and every plugin. Run the test suite with:

```bash
ctest --test-dir build --output-on-failure
```

Some integration tests run only when an optional tool (`beebasm`, `pySerial`, `tcpser`) is on the `PATH`, and skip cleanly otherwise — see [Testing with real 6502 code](docs/testing-from-disc.md).

### macOS app

The app **embeds the server executables in its bundle**, so the servers are built first. The CMake `macos-app` target does both:

```bash
cmake --build build --target macos-app    # build servers + app
cmake --build build --target macos-run    # ... and launch it
```

To work in Xcode directly, or for self-contained distribution builds, see [docs/building.md](docs/building.md) and [docs/macos-app-packaging.md](docs/macos-app-packaging.md).

### Python client

For development, install the client editable against your checkout:

```bash
pip install -e clients/beebium-python-client
```

## Project Structure

```
beebium/
├── src/
│   ├── 6502/           # Cycle-accurate 6502 library (C)
│   ├── core/           # Emulator core library (C++)
│   ├── service/        # gRPC services and their .proto files
│   ├── server/         # The one server executable, and the presets
│   ├── discovery/      # mDNS advertisement and browse
│   └── extensions/     # Plug-ins: coprocessors, Econet transports, SCSI, serial, printers, pointers, sound
├── clients/
│   ├── macos/                      # Native macOS app (Swift, Metal)
│   ├── linux/                      # Linux and Raspberry Pi app (Qt 6, Vulkan)
│   ├── windows/                    # Windows app (WinUI 3, C#)
│   ├── beebium-python-client/      # Python client library and the session console
│   └── beebium-typescript-client/  # TypeScript client library
├── roms/, discs/, tapes/ # The library of shipped images with their provenance sidecars
├── tests/              # Catch2 test suite
├── docs/               # Documentation and design discussions
└── scripts/, tools/    # Development scripts and tools
```

## Documentation

Component and subsystem documentation lives in [`docs/`](docs/), with the design discussions behind it in [`docs/discussion/`](docs/discussion/). Some entry points:

- [The client specification](docs/client-specification.md) — what any Beebium app lets a user do, and how; the Linux and Windows apps are built against it
- [Building from source](docs/building.md) — prerequisites, per-platform and cross-architecture builds, targets
- [Deployment and resource discovery](docs/deployment.md) — installed layout; how a server finds ROMs, presets and the library
- [Presets](docs/preset-schema.md) — the preset file format, every key, and which models accept what
- [gRPC server interface](docs/grpc-server.md) — the service API
- [Networking](docs/networking.md) — Econet, AUN and Piconet
- [The Master 128](docs/master-128.md) — the machine as built, its configuration included
- [The Tube and the coprocessors](docs/tube-subsystem.md), [getting started with them](docs/coprocessors-getting-started.md), and [adding one](docs/coprocessor-extension-guide.md)
- [The session console](docs/console.md) — driving a machine from a script or an automated session
- [Packaging and distribution](docs/packaging.md) — the self-contained bundles and how they are built
- [Versioning and compatibility](docs/versioning-and-compatibility.md) — release versioning and the protocol handshake

## Development

To contribute, read [CONTRIBUTING.md](CONTRIBUTING.md): start with a fork that follows master, work on branches, open a draft pull request early, and the rules the repository holds a change to.

After cloning, install the git hooks:

```bash
./scripts/install-hooks
```

This sets up a pre-commit hook that verifies copyright notices in source files.

## License

Beebium is licensed under the [GNU General Public License v3.0](COPYING.txt).
Files derived from sources licensed under GPL-3.0 only carry that licence instead of "or any later version": currently `src/core/include/beebium/disc/Intel8271.hpp`, derived from beebjit.

The Windows app's packages carry copies of Microsoft's .NET runtime (MIT licence) and Windows App SDK runtime (Microsoft's own terms), which the app runs on. Beebium's licence covers Beebium; it makes no claim over those runtimes, which remain under their own licences and are included only so that the app runs without a separate install. The packages carry their notices.

## Acknowledgments

- **Tom Seddon** - The 6502 library is ported from [B2](https://github.com/tom-seddon/b2), Tom's excellent BBC Micro emulator
- **Matt Godbolt** - Creator of [jsbeeb](https://github.com/mattgodbolt/jsbeeb), from which VIA timing tests and 1MHz bus stretching logic were adapted
- **Chris Evans** (@scarybeasts) - Hardware-validated VIA timing data measured on real BBC Master hardware, and CRTC 6845 edge case tests from [beebjit](https://github.com/scarybeasts/beebjit). Beebium's Intel 8271 disc controller model is derived from beebjit's, which Chris built from his [reverse engineering of the chip](https://scarybeastsecurity.blogspot.com/2020/11/reverse-engineering-forgotten-1970s.html); `Intel8271.hpp` is therefore GPL-3.0 only
- **Nicola Salmoria and MAME contributors** - Hardware-verified SN76489/SN76496 sound chip behaviors documented in [MAME](https://github.com/mamedev/mame), including LFSR tap positions, noise reset behavior, and chip variant differences
- **David Banks** (hoglet) - The Tube ULA register 3 FIFO test program from his [Tube ULA Re-Implementation](https://stardot.org.uk/forums/viewtopic.php?t=28080) thread, with measurements of a real Ferranti Tube ULA that Beebium's Tube register behaviour is validated against
- **James** (acheton1984) - The [Tak benchmark reconstruction](https://github.com/acheton1984/ReTestingTheTak), timed on real BBC Micro and second-processor hardware, which showed Beebium's 6502 Second Processor running fast and now anchors its timing tests; the Acorn ARM Evaluation System coprocessor plugin, written from the documents in his [AESulator](https://github.com/acheton1984/AESulator) project and contributed as #313; and careful, generous testing of Beebium releases
- **Elliot Gibson** (Cruxinc) - Running many hundreds of NS32016 and NS32081 test programs on his Acorn Cambridge Co-Processor: the timing loops that calibrated the 32016 emulation's instruction clocks, the probe programs that settled what the processor does where its manuals are silent, and the CONFORM conformance suite, whose logs from his board the emulator's now match exactly
- **Dominic Plunkett** (dp111) - The [6502 instruction timing test suite](https://github.com/dp111/6502Timing), which times almost every documented and undocumented 6502 instruction against a 1MHz VIA and now guards Beebium's core, VIA timer and 1MHz bus stretching
- **Ken Lowe** (KenLowe) - Documenting and reverse engineering the Computech Integra-B board: the rebuilt IBOS 1.20 User Guide and the board schematic that Beebium's Integra-B emulation is built from
- **Richard Webb** (UKWebb) - Allowing the use of his Master 128 diagnostic ROM, which tests every RAM region and the board's hardware from the MOS socket, to exercise Beebium's Master 128; it found the 1770's missing index pulse, and the LK18/LK19 links are modelled from his notes. He also ran controlled trials of the Intel 8271 and Acorn DFS with no disc in the drive, door open and shut and head moved, which settled how `*CAT` behaves on an empty drive (#285), and ran the Tube probe trial disc on his Master 128 under four MOS builds, which showed that an empty external Tube reads &FF while the empty internal socket reads the video system's last fetch (#322)
- **fesh0r** - Running the Tube probe trial disc on a real Master 128 with TUBE configured, including the Break test, which showed that MOS 3.20's probe is not fooled at Break the way Beebium's model predicted (#322)
- The BBC Micro community at [Stardot](https://stardot.org.uk/)

## Third-Party Libraries

- **moodycamel::ReaderWriterQueue** - Lock-free single-producer, single-consumer queue
  - Copyright (c) 2013-2021, Cameron Desrochers
  - Simplified BSD License
  - https://github.com/cameron314/readerwriterqueue
- **stb_image_write** - Single-file PNG/BMP/TGA/JPEG/HDR image writer
  - Copyright (c) 2017, Sean Barrett
  - MIT License / Public Domain
  - https://github.com/nothings/stb
