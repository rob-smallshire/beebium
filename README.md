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

Different emulators serve different purposes. Some prioritise nostalgia and game compatibility. Others focus on accuracy or preservation. **Beebium's primary goal is to serve as a foundation for tools for creating new software for the BBC Micro and its coprocessors.**

The architecture reflects this goal: a headless emulation core that runs as a server, with frontends connecting via gRPC. This separation will enable integration with IDEs, test harnesses, continuous integration pipelines, and custom development tools, not just standalone GUI emulators.

Moreover, this architecture also facilitates native GUIs with first-class host platform integration, rather than the compromises required by cross-platform graphics toolkits. The macOS frontend uses Swift and Metal. The Windows frontend uses WinUI 3 and Win2D. The Linux frontend uses Qt 6 and Vulkan. Each platform's code remains clean and idiomatic, unencumbered by the complexity of accommodating other platforms.

### Key Features

- **Cycle-accurate 6502 emulation** — NMOS and CMOS variants supported
- **Eight machine variants** — Model B, B+, B+ 128K, Model B with the notional ROM/RAM, ATPL Sidewise, Watford ROM/RAM and Integra-B boards, and the Master 128
- **Floppy disc support** — SSD and DSD (DFS), ADFS (`.adf`/`.adl`/`.adm`/`.ads`) and HFE flux-level images, all with read/write
- **Cassette tapes** — UEF and CSW tape images and WAV recordings and live audio input (through a model of the machine's analogue input), loaded through the emulated Serial ULA, and recording on UEF tapes, so a program can `SAVE` to a blank tape made from a shipped C15 to C90 template ([docs/cassette.md](docs/cassette.md))
- **Pluggable peripherals** — each a loadable extension:
  - *Coprocessors* — Acorn 65C02 (3 MHz) and 65C102 (4 MHz) second processors, and the Acorn ARM Evaluation System (a 6.67 MHz ARM1 with 2 or 4 MB), contributed from [AESulator](https://github.com/acheton1984/AESulator), and the Acorn 32016 Second Processor (a 6 MHz NS32016 with NS32081 floating point and up to 1 MB, with Panos 1.40 on a hard disc in its preset)
  - *Serial* — IP232, RFC 2217 (client and server), host serial port, and loopback adapters
  - *Econet transports* — AUN over UDP, and Piconet bridging to real Econet hardware
  - *Storage* — Acorn SCSI host adapter and SCSI hard-disc targets
  - *Real-time clock* — Acorn user-port RTC module
  - *Pointing devices* -- the AMX Mouse and the Marconi RB2 Tracker Ball on the user port, raw quadrature driven in emulated time, the host pointer followed by the guest's own with no capture mode, with the other mice to follow ([docs/pointing-devices.md](docs/pointing-devices.md))
  - *Sound* -- Hybrid Music 5000 synthesiser and Music 3000 expander on the 1 MHz bus, with the board's own analogue output filter ([docs/music-5000.md](docs/music-5000.md))
  - *Analogue port* -- the uPD7002 converter with its measured conversion timing, a joystick, and the Voltmace Delta 14B/1 adapter with two Delta 14B handsets in the analogue and user ports together; a client sets their sticks and buttons through `ControllerService` ([docs/analogue-port.md](docs/analogue-port.md))
- **Non-volatile configuration** — the Master 128's CMOS and the Integra-B's IBOS settings as the firmware's own `*CONFIGURE` words: in a preset, on the command line (`--configure "BOOT, FILE 13"`, `--auto-boot`, `--screen-mode`), over gRPC, and in the macOS New Machine dialog, with the raw bytes underneath for any other operating system ([docs/master-128.md](docs/master-128.md))
- **Headless core** — deterministic, UI-free emulation server
- **Process separation** — core and frontends communicate via gRPC
- **Platform-native frontends** — native UI using Cocoa and Metal on macOS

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

On Windows 11, x64 or ARM64, download the `Beebium-<version>-windows-x64-setup.exe` or `-arm64-setup.exe` installer from the [latest release](https://github.com/rob-smallshire/beebium/releases/latest) and run it, or install both the app and the servers with Scoop:

```powershell
scoop bucket add beebium https://github.com/rob-smallshire/scoop-beebium
scoop install beebium-gui beebium-server
```

Neither the installer nor the app is code-signed, so Windows may warn before a downloaded copy first runs: choose More info, then Run anyway. Scoop's copies give no warning. The app finds the servers by itself when Scoop installed them, when they are on the `PATH`, or when they sit in a `server` folder beside it; otherwise choose their folder with *File > Settings...*. See `clients/windows/README.md` for the zips.

### Headless servers, for developers

Drive Beebium from the **Python** or **TypeScript** client, from **CI**, or from your own **gRPC** client — or point the macOS app above at a server running on another machine (it discovers them on your LAN automatically via mDNS/Bonjour). Each package puts the four servers (Model B, B+, B+ 128K, ROM/RAM) on your `PATH`, with the ROMs and extensions bundled.

- **Any platform (Python)** — `pip install beebium beebium-server` (`beebium` is the client library; `beebium-server` ships the servers)
- **Linux** — self-contained `.deb` (Debian / Ubuntu / Raspberry Pi OS) and `.rpm` (Fedora / RHEL / openSUSE) for `amd64` and `arm64`, or a `.tar.gz` for any distro
- **macOS** — `brew install rob-smallshire/beebium/beebium-server` on Apple Silicon, or a self-contained tarball (Apple Silicon or Intel)
- **Windows** — `scoop bucket add beebium https://github.com/rob-smallshire/scoop-beebium` then `scoop install beebium-server`, or a self-contained zip

Direct download links for every package are on the [releases page](https://github.com/rob-smallshire/beebium/releases/latest).

## Architecture

![Beebium architecture: clients drive headless emulator servers over gRPC](docs/images/architecture.svg)

A single headless core serves every frontend over gRPC — a well-defined protocol boundary rather than a UI wired into the emulator. Frames flow through a lock-free queue, so a client may drop frames while the emulation loop runs on without ever blocking.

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
│   ├── service/        # gRPC service implementations
│   └── server/         # Standalone server executable
├── clients/
│   ├── macos/                      # Native macOS frontend (Swift)
│   ├── beebium-python-client/      # Python client library
│   └── beebium-typescript-client/  # TypeScript client library
├── tests/              # Catch2 test suite
├── docs/               # Documentation
└── scripts/            # Development scripts
```

## Documentation

Component and subsystem documentation lives in [`docs/`](docs/). Some entry points:

- [Building from source](docs/building.md) — prerequisites, per-platform and cross-architecture builds, targets
- [Deployment and resource discovery](docs/deployment.md) — installed layout; how a server finds ROMs and presets
- [Packaging and distribution](docs/packaging.md) — the self-contained server bundles and how they are built
- [gRPC server interface](docs/grpc-server.md) — the service API
- [The Music 5000](docs/music-5000.md) -- the Hybrid Music 5000 / 3000 synthesiser extension; reference material in [docs/music5000/](docs/music5000/)
- [Adding a coprocessor](docs/coprocessor-extension-guide.md) — writing a new second-processor extension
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
