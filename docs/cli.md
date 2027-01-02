# Beebium Command Line Interface

The Beebium emulator runs as a headless gRPC server. This document covers all command-line options for the server.

## Executables

One executable, `beebium-server`, runs every machine model. Each model has a
name of its own beside it, by which it is run; `beebium-server <model> ...`
runs it too, with the model id the name carries after `beebium-`
(`beebium-server master-128 start`). `beebium-server --help` lists the models.
See [deployment.md](deployment.md#one-executable).

| Name | Machine | Description |
|------------|---------|-------------|
| `beebium-model-b` | BBC Model B | Original 32K BBC Micro with MOS 1.20 |
| `beebium-model-b-plus` | BBC Model B+ 64K | Enhanced 64K model with MOS 2.0 |
| `beebium-model-b-romram` | BBC Model B with ROM/RAM expansion | Notional 16-slot ROM/RAM expansion board over an MOS 1.20 Model B |
| `beebium-model-b-atpl-sidewise` | BBC Model B with ATPL Sidewise | The historical ATPL Sidewise board: 16 slots, slot 15 a RAM/ROM socket with write-through and a runtime write-protect switch |
| `beebium-model-b-watford-rom-ram` | BBC Model B with Watford ROM/RAM board | The historical Watford Electronics board: sideways RAM banks 0-7, a `&FF30` write-select latch, S1/S2 protection switches |
| `beebium-model-b-integra-b` | BBC Model B with Integra-B | The Computech Integra-B board with IBOS: sideways RAM banks 4-7, ROM/RAM socket pairs 8-15, shadow and private RAM, real-time clock, per-chip write-protect switches (see `docs/integra-b/README.md`) |
| `beebium-master-128` | BBC Master 128 | The BBC Master 128 with MOS 3.20 (the `master-128-mos-3-50` preset for MOS 3.50): LYNNE, HAZEL, ANDY, sideways RAM banks 4-7, the MC146818 clock and CMOS RAM (`--rtc`), the keypad, the 1770, two Tubes (`at=internal-tube`) and two cartridge slots (`--acorn-rom-cartridge`); its start-up options are in CMOS, so `--links` does not apply; `--auto-boot` and `--screen-mode` set them there, and `--configure` takes any `*CONFIGURE` option |

## Usage

```bash
<executable> [global-options] <subcommand> [subcommand-options]
```

If no subcommand is specified, `start` is assumed.

## Global Options

| Option | Description |
|--------|-------------|
| `--help`, `-h` | Show global help message |
| `--format <format>` | Output format for data commands (see below) |

### Output Formats

The `--format` option controls output formatting for data commands (`list-fdcs`, `list-presets`, `list-extensions` and the other listings):

| Format | Description | Auto-selected when |
|--------|-------------|-------------------|
| `pretty` | Human-friendly formatted output | stdout is TTY |
| `tsv` | Tab-separated values with header row | stdout is not TTY |
| `jsonl` | JSON Lines (one JSON object per line) | Never (explicit only) |

If `--format` is not specified, the format is auto-detected based on whether stdout is a TTY:
- **TTY (interactive terminal)**: Uses `pretty` format
- **Not TTY (piped/redirected)**: Uses `tsv` format

Examples:
```bash
# Auto-detect format (pretty in terminal, tsv when piped)
beebium-model-b list-fdcs
beebium-model-b list-fdcs | cat     # tsv output

# Explicit format
beebium-model-b --format pretty list-fdcs
beebium-model-b --format tsv list-presets
beebium-model-b --format jsonl list-fdcs
```

## Integer Formats

All integer arguments accept multiple formats:

| Format | Prefix | Example | Value |
|--------|--------|---------|-------|
| Decimal | (none) | `48875` | 48875 |
| Hexadecimal | `0x` or `0X` | `0xBEEB` | 48875 |
| Binary | `0b` or `0B` | `0b1010` | 10 |
| Octal | `0o` or `0O` | `0o377` | 255 |

This applies to `--port`, `--screen-mode`, `--links` (the keyboard
startup-options byte; not to be confused with `--motherboard-link`,
which takes named string values), slot numbers in `--sideways`, and
drive numbers in `--floppy`.

## Subcommand Naming

**Design principle**: All subcommand names must include at least one verb. This ensures commands clearly communicate their action.

| Good | Bad | Reason |
|------|-----|--------|
| `list-presets` | `presets` | Verb "list" indicates action |
| `describe-preset-schema` | `preset-schema` | Verb "describe" indicates action |
| `report-aun-map-filepath` | `aun-map` | Verb "report" indicates action |
| `create-preset` | `new-preset` | "new" is an adjective, not a verb |
| `delete-preset` | `preset-remove` | Verb should come first |

## Subcommands

### start

Start the emulator server. This is the default subcommand.

```bash
beebium-model-b start [options]
beebium-model-b [options]           # Equivalent (start is default)
```

#### Presets

| Option | Description |
|--------|-------------|
| `--preset <id\|path>` | Load configuration from a preset. CLI options override preset values. The file format is in [preset-schema.md](preset-schema.md) |

The argument is first tried as a path: a preset file, or a directory or zip
archive (such as a `.beebium-preset`) holding the preset as `preset.json`, whose
file references are then written in that directory or archive: a disc or ROM
the preset names inside it is taken from there (a disc copied, as always, into
the machine's own directory). If nothing exists at that path it is resolved as a preset id, the same way as `show-preset`: the system presets directory first, then the user presets directory. `list-presets` shows the ids available. If neither lookup succeeds the server exits with `NOINPUT` (66):

```
Error: Preset not found: 'x' (no such file, and no system or user preset with that id)
```

```bash
beebium-model-b --preset model-b-disc                  # built-in preset by id
beebium-model-b --preset ./my-game.json                # preset file by path
beebium-model-b --preset ./my-game                     # preset directory by path
beebium-model-b --preset ./my-game.beebium-preset      # preset archive by path
```

CLI-overrides-preset applies to the Econet transport too. A `--aun` (or
`--piconet`) on the command line overrides the preset's `econet.transport`
rather than counting as a second transport: the same transport name merges
parameters with the CLI winning per key, and a different transport name
replaces the preset's outright. Only the keys you actually type on the command
line override the preset; keys you leave out keep the preset's value, even
though the transport fills them with manifest defaults internally (#166). So
`--preset model-b-disc-aun-80 --aun map-file=none` changes only `map-file` and
leaves the preset's `port`, `net` and `discovery` intact, while
`--aun port=0:discovery=off` overrides exactly those two.

Other extensions can have several instances (two SCSI hard discs, say), so an
extension's name does not say which preset instance a flag means. A command-line
instance overrides the preset instance of the same extension whose `id` it
gives, again per typed key: with a preset hard disc `{"id": "boot", ...}`,
`--scsi-hdd id=boot:image=other.dat` swaps only its image. A command-line
instance with no `id`, or one no preset instance has, is added alongside the
preset's.

A preset's extension configs are checked exactly as a command-line flag's are:
an unknown parameter, a missing required one, a value of the wrong type or an
unknown extension name stops the launch with `CONFIG` (78), and the manifest's
defaults are filled in for the parameters the preset leaves out.

#### Saved Machines

| Option | Description |
|--------|-------------|
| `--machine <dirpath\|document>` | Run the saved machine at `<dirpath>` (made by [`create-machine`](#create-machine)), or the one whose `<name>.beebium-machine` document file is named. Not with `--preset` |

A saved machine is a directory that outlives the run. Its `preset.json` is the
configuration, read as `--preset` would read it (so the files it holds are its
own, and the guest's writes to them stay in it from one run to the next), and
its `machine.json` its identity: the machine keeps its uuid and name on every
run. Battery-backed state (an Integra-B's board RAM and clock, an extension's
such as the Acorn RTC) is restored at power-on, over the preset's sideways
loads, and kept again, with the machine's last screen (`thumbnail.png`), at a
graceful shutdown. The directory's layout and formats are in
[machine-directory.md](machine-directory.md). Command-line options override the machine's configuration for that
run only; `--machine-uuid` cannot change its identity (exit 64). A machine of
another model is refused (exit 78).

One process runs a machine at a time. A `start --machine` on a machine another
process is running exits with `TEMPFAIL` (75), naming that process:

```
Error: /Users/me/Documents/Elite Server.beebium-machine is in use by process 4321
```

The same process id is `describe-machine`'s `locked_by_pid`.

#### File References

Every option that names a file (`--mos`, `--language-rom`, `--sideways ...:image=`,
`--floppy`, `--tape`, an extension's file parameter such as `--scsi-hdd ...:image=`)
follows the one rule in [preset-schema.md](preset-schema.md#file-references).
A reference is resolved from where it is written: a preset's directory for a
preset, the working directory for the command line. Values given with
`--preset` resolve as if written in the preset. So a bare name (`--mos my.rom`,
`--floppy 0:elite.ssd`, `--scsi-hdd scsi-id=0:image=mine.dat`) is looked for
first in the working directory, ahead of the per-user `roms/`, `discs/` or
`tapes/` (and, for a ROM, the system ROM directory), and a hard disc found
there is opened in
place, writable; a relative path is resolved against the working directory; a
leading `~/` is the home directory, even where the shell does not expand it
(inside `key=value`).

The server ships no hard-disc images of its own: a preset that needs one
carries it in its archive (the Level 3 File Server preset, `model-b-l3fs-aun`,
carries its disc). To set that machine up again, duplicate the preset
(`create-preset --from model-b-l3fs-aun --name ...`), which takes the disc with
it; to get the image itself, unpack the preset
(`export-preset model-b-l3fs-aun --unpack --output <dir>`).

#### ROM Configuration

| Option | Description |
|--------|-------------|
| `--mos <filepath>` | Path to MOS ROM (default: machine-specific) |
| `--language-rom <filepath>` | Language ROM image for the machine's own default language slot (default: machine-specific). Use this instead of `--sideways` when you don't want to assume which slot holds the language ROM - e.g. the ATPL Sidewise uses slot 14, others use slot 15 |
| `--sideways slot=<0-15>:type=<rom\|ram\|empty>[:image=<path>][:write-protect]` | Configure a sideways slot (repeatable; see below) |
| `--rom-dir <dirpath>` | ROM directory (auto-detected if not specified) |

`--sideways` takes colon-separated `key=value` pairs (the same convention
as the extension args, e.g. `--aun net=0:port=32768`). Quote a value that
itself contains a colon, e.g. `image="C:\roms\a.rom"`.

- `slot=<0-15>` and `type=<rom|ram|empty>` are required.
- `image=<path>` is required for `rom`, optional for `ram` (a pre-load), and
  forbidden for `empty`.
- `write-protect` is a bare flag (RAM only) that engages the slot's
  write-protect switch at startup - its power-on position. Accepted only for
  a socket that has such a switch (`SocketCapabilities.supports_write_protect`,
  e.g. the ATPL Sidewise slot 15); rejected for RAM with no switch (e.g. the
  B+ 128K SRAM banks). The switch is also runtime-toggleable via
  `SidewaysService.SetSlotWriteProtect`.

The former positional `SLOT:TYPE[:IMAGE]` form is no longer accepted; the
server rejects it with a message pointing at the key=value grammar.

A library ROM whose sidecar carries a `palprom` block (a bank-switched
32K, 64K or 128K ROM such as Inter-Word or SpellMaster) is fitted by its
id as `type=rom` and becomes a PALPROM carrier in that slot; an image over
16K given by path is refused, since the sidecar is what says how it
switches (see [sideways-slots.md](sideways-slots.md), "PALPROM carriers").

`--sideways` arguments are validated against each machine variant's
slot topology at startup. The server refuses to start when an argument
references a slot that does not exist on the chosen machine, requests
a type the underlying physical socket does not support (e.g. `ram` on
a Model B+, where every socket is ROM-only), targets two aliased slots
with conflicting types or different ROM images, or specifies the same
slot twice. All detected problems are reported in a single error
message naming the affected socket and its alias set, so multiple
mistakes can be fixed before retrying. The full topology and
validation rules per machine are described in
[sideways-slots.md](sideways-slots.md).

#### Disc Configuration

| Option | Description |
|--------|-------------|
| `--floppy <drive>:<filepath\|url>` | Load disc image into drive 0 or 1 |
| `--fdc <type>` | Disc controller to install (Model B only) |

The `--floppy` option accepts file paths (most common) or `file://` URLs.

Disc controller types for `--fdc`:
- `acorn-1770` - Acorn WD1770 controller (Acorn DFS 2.xx)
- `acorn-8271` - Acorn Intel 8271 controller, the Model B's original (Acorn DFS 0.90-1.22)
- `none` - Leave socket empty (no disc)

#### Tape Configuration

| Option | Description |
|--------|-------------|
| `--tape <filepath>` | Insert a UEF, CSW or WAV tape into the cassette deck and press play (a stereo WAV plays its louder channel) |

Every server accepts `--tape`, on `start` and on the subcommands that take
machine options. The tape is named as a floppy is: a path relative to the
working directory, a bare name searched for there and then in the per-user
`tapes/`, or a `file://` URI. Its format is judged by content, not by its
name. Unlike a preset's tape, which is inserted with the deck stopped, a tape
given with `--tape` is inserted and played: it moves as soon as the guest
closes the motor relay. It wins over a preset's
`storage.cassette` (see [preset-schema.md](preset-schema.md#storage)). A file
that is not a tape image exits with `CONFIG` (78) and the reader's sentence; a
tape that cannot be found exits with `NOINPUT` (66).

At startup the server says what it loaded and where the deck stands:

```
Loading tape: /Users/me/Tapes/Elite.uef (playing)
```

or `(stopped)` for a preset's tape, or `(stopped at 12.5 s)` for a saved
machine's tape put back where its last Save left it. While the machine runs,
`CassetteService` inserts, ejects, plays, records on, stops and winds tapes
(see [grpc-server.md](grpc-server.md#cassetteservice) and
[cassette.md](cassette.md)); `create-tape` makes a blank tape to record on.

#### gRPC Server

| Option | Default | Description |
|--------|---------|-------------|
| `--port <port>` | 48875 (0xBEEB) | gRPC server port |

Use `--port 0` to request dynamic port allocation. The server prints the allocated port to stdout:

```
Starting gRPC server...
Listening on port 54321
```

Scripts can parse the `Listening on port <N>` line to discover the allocated port.

#### Machine Name and Description

| Option | Default | Description |
|--------|---------|-------------|
| `--machine-name <name>` | the preset's name, else the model's, with ` #n` from `--machine-ordinal` | The machine's name: plain text, never a template. Launch state: a preset cannot record it. Not for a saved machine, whose name is its document's |
| `--machine-ordinal <n>` | none | This machine's instance number from its launcher (a positive integer), added to the default name as ` #n` ("Model B (Disc) #2"). Launch state |
| `--machine-description <template>` | the preset's `machine_description`, else none | The machine's description: text in which `{key}` placeholders are filled from the machine's state |

A machine has a **name** and a **description**.

The **name** is what window titles and the mDNS announcement show, and it is
plain text: braces in it are just braces. A saved machine's name is its
document's: the name of its directory without `.beebium-machine`, read when it
is opened and after every Save and Save As, and never stored, so a machine
renamed in the Finder or Explorer shows its new name at its next open, and two
machines forked by Save As have different names. Renaming a saved machine
(`SetMachineName`, the app's rename) renames its document: the directory moves
to `<name>.beebium-machine` beside it while the machine runs, its media and
lock following (`MoveMachine` moves it to any folder). A name that cannot name a file on every host (a path
separator, `.` or `..`, a character Windows refuses, a trailing space or `.`,
a Windows device name such as `CON`) is refused, as is one whose directory
already exists. A machine not yet saved has the name `--machine-name` gives
it, else its preset's name (else the model's) and its launcher's ordinal;
`SetMachineName` renames it, plainly.

The **description**, shown beside the name (a window subtitle), is a
**template** (#153): `{key}` stands for a placeholder's current value, and the
server keeps the rendering up to date as values change -- re-rendering once a
second -- so the subtitle follows the machine. A machine with no template has
no description.

```bash
beebium-model-b --machine-description "Station {econet-station} (AUN)" \
    --station 80 --aun port=0
# described as "Station 80 (AUN)"; renumbered to 81, it becomes
# "Station 81 (AUN)" at the next Break
```

- Keys are lowercase words joined by hyphens, each beginning with the domain
  that owns it: `econet-station`, `machine-model`.
  [list-description-placeholders](#list-description-placeholders) lists them;
  extensions can add their own.
- `{{` and `}}` are literal braces.
- An unknown key renders as written, braces included, so a template written
  for a newer server or a plugin that is not loaded degrades visibly.
- A placeholder that does not apply to this machine (an Econet placeholder with
  no Econet fitted, `{fdc-controller}` with no disc controller,
  `{coprocessor-cpu}` with no Tube coprocessor) renders empty. The rendering
  is trimmed of leading and trailing whitespace.
- `:` `|` `?` `!` inside braces are reserved for future formatting and
  fallbacks; today they make the placeholder unknown.

`econet-station` is the number **in force**: the number the guest's filing
system read from the station links at its last Break, which is the number it
is using. A renumber from the sidebar or `SetStationId` shows in the
description once the guest re-reads the links at the next Break.

A preset's `machine_description`, and a saved machine's `description` in its
`machine.json`, are templates in the same way. A shell needs the braces quoted
only where it would otherwise expand them (`{a,b}` in bash and zsh); the
templates above are safe as written in double quotes.

#### Service Advertisement (mDNS)

| Option | Default | Description |
|--------|---------|-------------|
| `--advertise` | off | Advertise this server over mDNS (DNS-SD `_beebium._tcp`) so frontends auto-discover it |

Advertisement is opt-in. With `--advertise`, the server publishes an
`_beebium._tcp` record on the local network carrying its host, port, and TXT
metadata (`uuid`, `role`, `provenance`, `model` -- the type, e.g. `ModelB` --
`model_name`, the model as a user sees it, e.g. `BBC Model B`, and `version`,
the server's own, e.g. `0.29.0`; while Econet is enabled also `econet_station`,
and with AUN `econet_net` and `econet_aun_port`); a discovering frontend (the
macOS app today) lists it without the user typing `host:port`, showing
`model_name`. The advertised
instance name is the machine's name (see [Machine Name and
Description](#machine-name-and-description)), re-announced when it changes: a
rename, or a Save that gives the machine a document.

The server says on stderr what the advertisement did, one line per event,
prefixed `mdns:`:

- `mdns: advertising "BBC Model B" as _beebium._tcp on port 48875` when the
  registration completes. The name is the one the responder registered, which
  may differ from the machine's name after a clash (" (2)" with Bonjour, " #2"
  with Avahi); a line ending `, in place of "<old name>"` means the
  advertisement replaced one under another name, after a rename or a clash.
- `mdns: no longer advertising "BBC Model B" as _beebium._tcp` when it is
  withdrawn: at shutdown, or when `SetAdvertisement` turns it off.
- `mdns: cannot advertise "BBC Model B" as _beebium._tcp: <reason>` when it
  cannot be made: `avahi client library not found`, `avahi-daemon not running`
  (the server keeps waiting, and the `advertising` line follows if the daemon
  starts), `bonjour not available`, `no mDNS support in this build`, or the
  responder's error, e.g. `registration failed (dns-sd error -65548)`. The
  machine keeps running.

The AUN transport's `_aun._udp` announcement reports the same way, with its own
type in the line (see [networking.md](networking.md)). Without `--advertise`
(and no `SetAdvertisement`) the server says nothing about `_beebium._tcp`.

Platform support: macOS (Bonjour) and Windows (Win32 DNS-SD) are built in; Linux
uses Avahi, which is loaded at runtime, so a running `avahi-daemon` is required;
where Avahi is absent the flag advertises nothing and says why. See
[networking.md](networking.md) and
[plans/service-advertisement.md](plans/service-advertisement.md) for details.

#### Econet

Both AUN and Piconet are Econet *transport extensions* dispatched
through the same generic CLI mechanism that drives peripheral
extensions like `--acorn-rtc`. AUN is a built-in extension; Piconet
ships as a discoverable plugin under `src/extensions/piconet/`.

| Option | Default | Description |
|--------|---------|-------------|
| `--station <1-254>\|auto[:lo-hi]` | (omitted = no Econet) | Econet station number; presence enables Econet hardware. Without a transport extension the ADLC reports "No Clock". `auto` (or `auto:lo-hi`, default range 1-253; the keyword is case-insensitive) makes the transport choose a free number at launch -- see **Automatic station number** below. A number or range outside 1-254, or `lo` above `hi`, is a usage error (exit 64). |
| `--aun [key=value[:key=value...]]` | — | AUN UDP transport. Parameters are listed below; `describe-extension aun` prints the same list. |
| `--piconet [device_path=<path>]` | — | Piconet USB-CDC bridge to a real Econet wire. `device_path` names the serial device; omit it (or give `auto`) to find a connected Piconet by its USB vendor id and a STATUS probe. Mutually exclusive with `--aun`. |

`--aun` parameters (colon-separated, the generic extension grammar):

| Key | Default | Meaning |
|-----|---------|---------|
| `port=<n>\|none` | `32768` | UDP port to bind. `0` lets the OS choose a free port (the announcement and `AunService.GetStatus` report the real one). `none` fits the hardware with no network. A value that is not a number in 0-65535 is reported on stderr and the default 32768 is used. |
| `net=<0-255>` | `0` | The local Econet net number. A value that is not a number in 0-255 is refused before launch (exit 64). |
| `map=<net.stn@host@port>` | — | A peer for this launch (repeatable; provenance Launch). The inner separator is `@` (shell-safe in every common shell, and non-colliding with the `.` inside IPv4 / `net.stn`); `host` is an IPv4 literal or a DNS name, resolved as a map-file peer's is (a name that does not resolve leaves the peer unreachable); a bare `stn` means net 0. A malformed or out-of-range entry is refused before launch (exit 64). |
| `subnet=<net@a.b.c.0/24>` | — | A subnet rule for this launch (repeatable; the RISC OS convention: station is the last octet, port 32768). The net must be 1-255 (net 0 is this machine's own); that and the form are refused before launch (exit 64). Only an IPv4 `/24` is supported, and the last octet of the address is ignored; another address is skipped at launch with a warning on stderr. |
| `map-file=<path>\|none` | the per-user `aun-map.json` | The map file to load and edit. Precedence: this key, then `BEEBIUM_AUN_MAP_FILEPATH`, then the per-user default (`report-aun-map-filepath` prints it). `none` disables the map file. The file is shared by every Beebium instance on the computer; `describe-extension aun --json` gives its path as the parameter's `effective_default`. |
| `discovery=on\|announce\|browse\|off` | `on` | mDNS on `_aun._udp`: `announce` publishes without adopting, `browse` adopts without publishing, `off` neither -- see **Discovery mode** below. Any other value is a launch error (exit 64). |

**Transport selection:**

- **`--aun port=<n>`:** Talk to other AUN-speaking peers (other Beebium instances, BeebEm, PiEconetBridge) over UDP/IP. The peer table is filled from `map=` / `subnet=` entries, the map file, `AunService.AddPeer`, and (unless `discovery` says otherwise) other instances' `_aun._udp` announcements.
- **`--piconet device_path=<path>`:** Talk to real BBCs / Acorn fileservers / printers / etc. over a real Econet wire via the [Piconet](https://github.com/jprayner/piconet) USB device. The wire's clock generator and termination must be present; the Piconet is a participant on the wire, not a clock source.
- **`--aun port=none`:** Hardware fitted, no transport. Useful for testing the NFS ROM's "No Clock" path or for keeping a station number reserved without networking.
- **No transport flag (just `--station`):** Econet hardware fitted but no transport configured — the ADLC sees no carrier (DCD high). Identical to the `port=none` case.
- **No `--station`:** Econet hardware not fitted at all. The `&FE18` station ID register returns 0x00 (open bus); NFS ROM detects no Econet.

**Discovery mode (`--aun discovery=`).** `on` (default) announces and browses `_aun._udp`; `announce` publishes without adopting; `browse` adopts without publishing; `off` does neither (only `map=` / the map file / `AddPeer` populate the table). Collision reporting and parked adoption need browsing, so they are silent under `announce` and `off`; with `off` or `announce`, `--station auto` resolves immediately from the map file, launch `map=` peers and the per-host hint with no network wait, and with `browse` a same-instant auto race is not arbitrated. The sidebar shows the mode when it is not `on`, and `AunService.GetStatus` reports `discovery_mode` (over ExtensionRpc; the protocol fingerprint is unchanged). Full semantics in [networking.md](networking.md#discovery-mode---aun-discovery-issue-158).

**Automatic station number (`--station auto`).** `--station auto` (or `auto:<lo>-<hi>`, default 1-253), or a preset's `"econet": {"station": "auto"}`, makes the transport pick a free station number at launch -- before the machine runs and before the socket is enabled, so the guest reads its final number at its first boot and never needs a Break. The number is chosen by browsing `_aun._udp` for the numbers in use on this net (plus map-file and launch `map=` peers, not subnet guesses), taking the lowest free one, and briefly settling a same-second race so instances started together land on distinct numbers. It is bounded (a few seconds) and runs off the emulation thread; if the whole range is in use it starts at the range's first number and says so on stderr rather than failing. Only the AUN transport supports it (Piconet bridges a real wire with no announcements to consult, and rejects `auto`; so do `--aun port=none` and a bare `--station auto` with no transport -- these are reported once the server has printed its port, and it then exits with status 1); the bundled `model-b-disc-aun-auto` preset uses it. The chosen number is the socket's real station number, so every surface (status, sidebar, the `_aun._udp` announcement) shows it, and the launch log notes it as `(auto-assigned)`. Selection runs *after* the server is listening and has printed its port (so it never delays a launcher's port-wait); with `--wait=api` the first `Run()` waits for it. A **staggered** launch is reliable; a **same-instant** launch is best-effort — a residual clash surfaces as an ordinary station-number collision (renumber one). The timings are tunable via `BEEBIUM_AUN_AUTO_MIN_OBSERVE_MS` / `_QUIET_MS` / `_BUDGET_MS` (defaults 1500 / 600 / 4000). Build-time boots (`capture-screenshot`, preset generation) take the range's first number with no browse, for determinism. To space re-use out, the search starts one past the last number this host allocated (wrapping), recorded in a small per-user hint file; `BEEBIUM_AUN_AUTO_STATE_FILEPATH` overrides its path and `none` disables it (plain lowest-free). The hint never fails a launch -- any error falls back to lowest-free. See [networking.md](networking.md#choosing-a-free-station-number-at-launch---station-auto-issue-67).

**Examples:**

```bash
# Two Beebium instances on loopback, mapped to each other explicitly
beebium-model-b --station 32 --aun port=32768:map=0.254@127.0.0.1@32769

beebium-model-b --station 254 --aun port=32769:map=0.32@127.0.0.1@32768

# Hermetic: OS-chosen port, no mDNS, no map file
beebium-model-b --station 32 --aun port=0:discovery=off:map-file=none

# Pick a free station number in 40-49 at launch
beebium-model-b --station auto:40-49 --aun port=0

# Talk to real Econet via Piconet
beebium-model-b --station 250 --piconet device_path=/dev/tty.usbmodem101

# Econet board fitted but no transport configured
beebium-model-b --station 32 --aun port=none
# (or just: beebium-model-b --station 32)
```

Both transports are configured in presets via the generic
`econet.transport` object:

```json
"econet": {
  "station": 32,
  "transport": {
    "name": "aun",
    "parameters": {
      "port": "32768",
      "discovery": "on",
      "map": ["0.254@127.0.0.1@32769", "0.253@127.0.0.1@32770"]
    }
  }
}
```

`station` is an integer 1-254 or the string `"auto"` / `"auto:lo-hi"`.
The `name` field selects the transport extension (`aun` or `piconet`);
`parameters` holds the same keys as the CLI parameters. A repeatable key
(`map`, `subnet`) takes a JSON array of strings, or a single string for one
entry. CLI arguments override preset values, including the transport (see
**Presets** above). Two transports on the command line -- `--aun ...` and
`--piconet ...` -- are rejected as "BBC machines support at most one Econet
transport (got 2)."

**Migration from older flags:** the legacy `--aun-port`,
`--aun-map`, and bare `--piconet <path>` flags have been removed
(they are now unknown arguments, exit 64). Update preset files to the
`transport` shape above: a preset with `econet.aun_port` or
`econet.piconet` fails to load with a message pointing at the new form;
an `econet.aun_map` key is ignored, like any other unknown key.

See `docs/networking.md` for the architecture and `docs/discussion/piconet-feasibility.md` for the Piconet design.

#### Printer

The parallel printer port (`printer-port`) takes one sink extension. The
built-in `file-printer` spools everything the BBC sends to the port into a
file on the host, and the built-in `job-file-printer` writes each print job
to a file of its own; `describe-extension file-printer` prints the same list.
See `docs/printer-port.md` for the port model and the other sinks.

| Option | Default | Description |
|--------|---------|-------------|
| `--file-printer path=<file>[:key=value...]` | (omitted = no printer) | Spool the printer port to `<file>`, created or truncated at launch. |
| `--job-file-printer directory=<dir>[:key=value...]` | (omitted = no printer) | Write each print job to its own file in `<dir>`. |

`--file-printer` parameters (colon-separated, the generic extension grammar):

| Key | Default | Meaning |
|-----|---------|---------|
| `path=<file>` | required | File to write; an existing file is replaced. |
| `line_ending=raw\|lf\|crlf` | `raw` | `raw` keeps the bytes as sent. The MOS sends CR for a newline and, by default (`*FX6,10`), suppresses LF to the printer; `lf` turns a lone CR into LF and a CR LF pair into LF, `crlf` turns a lone CR into CR LF and leaves CR LF alone. |
| `buffer=<n>` | `256` | Receiver queue depth in bytes. When it is full the next byte waits for /ACK until the file has caught up, so a slow disc stalls the guest, never the host. |

##### job-file-printer

The built-in `job-file-printer` writes one file per print job into a
directory, a job ending when the port has been quiet for `idle` seconds of
emulated time, so a paused machine or a debugger stop never splits one.
Files are `job-<YYYYMMDDThhmmssZ>.prn`, UTC, stamped at the job's first
byte, with `-2`, `-3`... for a job begun in the same second as an existing
file. See `docs/printer-port.md` for how jobs are delimited.

```bash
beebium-model-b --job-file-printer directory=~/BBC/print-jobs
beebium-model-b --job-file-printer directory=~/BBC/print-jobs:idle=2:line_ending=lf
```

| Key | Default | Meaning |
|-----|---------|---------|
| `directory=<dir>` | required | Directory to write job files into; created if missing. A file there is refused before the machine starts. |
| `idle=<seconds>` | `5` | Whole seconds of emulated quiet that end a job; at least 1. Form feed does not end a job. |
| `line_ending=raw\|lf\|crlf` | `raw` | As `--file-printer`. |
| `buffer=<n>` | `256` | As `--file-printer`. |

##### tcp-printer

The `tcp-printer` plugin sends everything the BBC prints to a raw TCP
printer port on the network: a JetDirect printer, a printer emulator such as
Papyrium, or `nc -l 9100`. Only the bytes cross, with no framing or protocol.
The printer is online exactly while it is connected: until the connection is
made, and after it drops, the BBC's print waits for /ACK as it would for a
switched-off printer, and carries on once the printer is reachable again.
`describe-extension tcp-printer` prints the same list.

| Option | Default | Description |
|--------|---------|-------------|
| `--tcp-printer [key=value...]` | (omitted = no printer) | Print to a raw TCP printer port, `localhost:9100` unless given. |

`--tcp-printer` parameters (colon-separated, the generic extension grammar):

| Key | Default | Meaning |
|-----|---------|---------|
| `url=[scheme://]host:port` | (none) | The printer endpoint in one value, e.g. `url="socket://printer.local:9100"`; the scheme is optional and ignored. Cannot be combined with `host` or `port`. |
| `host=<host>` | `localhost` | Printer hostname or address; an alternative to `url`. |
| `port=<n>` | `9100` | Printer TCP port, the JetDirect convention; an alternative to `url`. |
| `buffer=<n>` | `256` | Receiver queue depth in bytes. When it is full the next byte waits for /ACK until the socket has caught up, so a slow printer stalls the guest, never the host. |
| `reconnect_ms=<n>` | `1000` | Milliseconds between connection attempts while not connected. `0` makes one attempt at launch and never retries. |

The `TcpPrinter.GetStatus` RPC and the sidebar panel report the endpoint,
whether it is connected, and the bytes received from the port and sent to
the socket. There is no way to set the printer online: it follows the
connection.

##### host-parallel-printer

The `host-parallel-printer` plugin sends everything the BBC prints to a
printer device on the host: a parallel port, or a USB printer such as a
USB-to-Centronics cable, both written to as a plain device file.
Only the bytes cross; nothing is read from the device or configured on it.
The printer is online exactly while its device is open: while the device is
missing or the printer refuses it, the BBC's print waits for /ACK as it
would for a switched-off printer, and carries on once the device opens.
Linux and Windows only; macOS has no printer device node.
`describe-extension host-parallel-printer` prints the same list.

| Option | Default | Description |
|--------|---------|-------------|
| `--host-parallel-printer device=<path>[:key=value...]` | (omitted = no printer) | Print to the host printer device `<path>`. |

`--host-parallel-printer` parameters (colon-separated, the generic extension grammar):

| Key | Default | Meaning |
|-----|---------|---------|
| `device=<path>` | required | The host printer device. Linux: `/dev/usb/lp0` (a USB printer or USB-to-Centronics cable) or `/dev/lp0` (a parallel port). Windows: a USB printer's interface path, `\\?\usb#...`, or `LPTn`, which is opened as `\\.\LPTn`. A USB printer on Windows is not an LPT port, and the `USB001` name the Printers dialog shows is a spooler port, not a device. `HostParallelPrinter.ListDevices` lists the devices present. |
| `buffer=<n>` | `256` | Receiver queue depth in bytes. When it is full the next byte waits for /ACK until the device has caught up, so a slow printer stalls the guest, never the host. |
| `reconnect_ms=<n>` | `1000` | Milliseconds between attempts to open the device while it is not open. `0` makes one attempt at launch and never retries. |

The `HostParallelPrinter.GetStatus` RPC and the sidebar panel report the
device, whether it is open, and the bytes received from the port and
written to the device. `HostParallelPrinter.ListDevices` lists the printer
devices present on the host with friendly names: the `/dev/usb/lp*` and
`/dev/lp*` nodes on Linux, the USB printer interface paths on Windows. It
only lists; it chooses nothing.

#### SCSI Hard Discs

The `acorn-scsi` plugin is the Acorn SCSI host adapter on the 1 MHz bus,
its registers at `&FC40`-`&FC43` (FRED offsets `0x40`-`0x43`); ADFS drives
it. It takes no parameters. It provides the `scsi` attachment point, which
the discs plug into: each `--scsi-hdd` is one `scsi-hard-disc` instance, a
hard disc kept in a pair of image files (`.dat` and `.dsc`).
`describe-extension acorn-scsi` and `describe-extension scsi-hdd` print the
parameters. See [hard-disc-comparison.md](hard-disc-comparison.md) for the
adapter's register interface and [disc-subsystem.md](disc-subsystem.md) for
how the image is written back.

```bash
beebium-model-b --acorn-scsi --scsi-hdd scsi-id=0:image=adfs.dat
beebium-model-b --acorn-scsi --scsi-hdd 0:boot.dat --scsi-hdd 0:data.dat:lun=1
```

ADFS's drives 0 to 3 are logical units 0 to 3 of the disc at SCSI ID 0: its
`*MOUNT 1` addresses logical unit 1 of target 0, and never selects target 1.
The second line gives ADFS a drive 1. A disc at SCSI ID 1 is not one of
ADFS's drives, and `*MOUNT 1` with no disc at logical unit 1 of target 0 is
an ADFS error, the disc at logical unit 0 untouched.

| Option | Default | Description |
|--------|---------|-------------|
| `--acorn-scsi` | (omitted = no adapter) | Fit the Acorn SCSI host adapter to the 1 MHz bus. |
| `--scsi-hdd scsi-id=<0-7>:image=<file>[:key=value...]` | (omitted = no disc) | Attach a SCSI hard disc to the adapter. |

`--scsi-hdd` parameters (colon-separated, the generic extension grammar):

| Key | Default | Meaning |
|-----|---------|---------|
| `image=<file>` | required | The disc's `.dat` image; its `.dsc` geometry file sits beside it. |
| `scsi-id=<0-7>` | `0` | The disc's SCSI target ID. |
| `lun=<0-7>` | `0` | The disc's logical unit at that SCSI ID, which is the drive number ADFS gives it (`*MOUNT 1` is logical unit 1). It has no position: give it by name. Two discs may share a SCSI ID at different logical units, but not both. |
| `adapter-id=<id>` | (the only adapter) | Which adapter the disc attaches to, when more than one is fitted. |

`scsi-id` and `image` are positional parameters 0 and 1, and a positional
parameter given by name must still sit at its position. So `scsi-id` comes
first even at its default: `--scsi-hdd image=adfs.dat` is refused, and
`scsi-id=0:image=adfs.dat` or the plain positional `0:adfs.dat` is accepted.

#### Music 5000

The `hybrid-music-5000` plugin is the Hybrid Music 5000 synthesiser on the
1 MHz bus: sixteen channels of wavetable sound, written by the software that
drives it (AMPLE) through the JIM
paging register at `&FCFF` and page `&FD`. The board is write-only. Its sound
reaches clients as audio field 2, after the board's own analogue output
filter, alongside the SN76489's fields; `GetAudioFormat` describes it.
A second instance with `unit=music-3000` is the Music 3000 expander, with its
own sixteen channels in field 3. The preset `model-b-plus-128k-music-5000`
is a B+ 128K with AMPLE fitted and its discs in the drives, booting into
AMPLE Studio 5000 (see [Music 5000](music-5000.md)). To fit the board to
another machine, with your own AMPLE ROM and discs, give the option on its
own. `describe-extension hybrid-music-5000` prints the same list.

```bash
beebium-model-b-plus-128k --preset model-b-plus-128k-music-5000
beebium-model-b --preset model-b-disc --hybrid-music-5000
beebium-model-b --hybrid-music-5000 --hybrid-music-5000 unit=music-3000
```

| Option | Default | Description |
|--------|---------|-------------|
| `--hybrid-music-5000 [unit=...]` | (omitted = no synthesiser) | Fit a Music 5000 (or, with `unit=music-3000`, a Music 3000 expander) to the 1 MHz bus. |

`--hybrid-music-5000` parameters (colon-separated, the generic extension grammar):

| Key | Default | Meaning |
|-----|---------|---------|
| `unit=music-5000\|music-3000` | `music-5000` | `music-5000`: JIM pages `&30`-`&3F`, audio field 2. `music-3000`: pages `&50`-`&5F`, audio field 3. One of each may be fitted. |

#### Startup Control

| Option | Description |
|--------|-------------|
| `--wait` | Delay emulation start (mode auto-detected) |
| `--wait=cli` | Wait for RETURN keypress on stdin |
| `--wait=api` | Wait for `Run()` RPC from client |
| `--exit-with-parent` | Exit, as on SIGTERM, when stdin reaches end of file |

The `--wait` option allows clients to connect and set up before emulation begins.

**`--wait` (bare)**: Auto-detects mode based on whether stdin is a TTY:
- **TTY detected**: Uses `cli` mode (waits for RETURN)
- **No TTY**: Uses `api` mode (waits for Run() RPC)

**`--wait=cli`**: Waits for the user to press RETURN on the console before starting emulation.

**`--wait=api`**: Pauses the machine immediately after the 6502 reset sequence completes (7 cycles). Call `DebuggerControl/Run` to start emulation.

**`--exit-with-parent`**: The server watches its stdin and, when stdin reaches end of file, shuts down exactly as on SIGTERM (clients are sent `SHUTTING_DOWN`, discs are flushed). A program that launches the server holds the write end of a pipe there. When that program ends, however it ends (a SIGKILL, a crash, a tool's timeout killing the process tree), the system closes its end, so the server cannot outlive it. Bytes written to stdin are ignored. Not with `--wait=cli`, which reads stdin too (exit code 78). The Python and TypeScript clients' `launch()` pass it by default. `SystemService.ReleaseFromLauncher` turns it off at run time, so a launcher can hand the server off and leave it running; see [lifecycle-management.md](lifecycle-management.md#a-server-does-not-outlive-its-launcher-unless-released).

#### Startup Options (Keyboard Links)

| Option | Description |
|--------|-------------|
| `--screen-mode <0-7>` | Startup screen mode (default: 7); 128-135 too on a machine whose options are in non-volatile memory |
| `--auto-boot` | A reset or BREAK boots the disc and SHIFT+reset or SHIFT+BREAK does not (the reverse of usual) |
| `--links <0-255>` | Raw startup options byte |

`--links` is mutually exclusive with `--screen-mode` and `--auto-boot`.

On the Master 128 and the Integra-B the start-up options are not links but
battery-backed memory, the CMOS RAM the MOS reads at a reset and
`*CONFIGURE` writes. There `--auto-boot` sets the BOOT option and
`--screen-mode` the MODE option, `--links` and a preset's `startup` are
refused with a sentence, and two more options reach the rest:

| Option | Description |
|--------|-------------|
| `--configure <options>` | Start-up options as `*CONFIGURE` takes them, separated by commas: `--configure "BOOT, FILE 13, HARD"`. Repeatable; a later one wins. `TV -1,1` sets the picture's position and then its interlace (0 on, 1 off); the Master takes `TV -1` too, with interlace on. On the Integra-B, `LANG 3,5` sets the language ROM without a coprocessor and then with one, and `LANG 3` sets both. On the Master, `FS 3.200` and `PS 0.235` set the file server and printer server ANFS uses, network and station; a station alone, `FS 42`, keeps the network already set. The words are the firmware's (`describe-preset-schema` lists them), case-insensitive |
| `--nvram-byte <address>=<value>` | One byte of the memory, by address: `--nvram-byte 16=0x12`. Repeatable; laid over `--configure` |

A number in either is read as the MOS reads it: all digits is decimal, a hex
letter A-F makes it hex, and a `&` or `0x` prefix is allowed but not needed,
so `UNPLUG 10` and `UNPLUG A` name the same bank. Options left out keep the
machine's seed. The command line lays over a preset's `nvram` per option and
per byte. Once a saved machine keeps its own configuration that is used, and
command-line configuration is ignored with a warning. The preset form and
the vocabularies are in [preset-schema.md](preset-schema.md#nvram).

#### Motherboard Links

| Option | Description |
|--------|-------------|
| `--motherboard-link KEY=VALUE` | Set a motherboard jumper position (case-insensitive). Repeat the flag for multiple links. |

This option is distinct from the keyboard `--links` byte above:
keyboard links live on the keyboard PCB and select startup behaviour;
**motherboard** links are physical jumpers on the main board that
change which slots the sideways ROM sockets respond to. The set of
available links is machine-specific; on machines with no slot-mapping
links (Model B, ROM/RAM board) the option is rejected at parse time
and is hidden from `start --help`.

Currently modelled:

| Machine | KEY | Values | Effect |
|---------|-----|--------|--------|
| Model B+ | `s13` | `west` (default), `east` | `west`: IC71 (BASIC) socket appears at slots 14/15; `east`: at slots 0/1. The other pair becomes electrically dead. |

The link state is set once at server start; there is no runtime API
to change it. Servers report their configured link state to clients
via `SidewaysService.GetSlotStatus`, so frontends can display the
current configuration without re-parsing CLI arguments.

Example:

```bash
beebium-model-b-plus --motherboard-link s13=north --sideways slot=0:type=rom:image=bbc-basic_2.rom
```

See [sideways-slots.md](sideways-slots.md) for the full slot topology
behind these options.

#### Board Real-Time Clock

| Option | Description |
|--------|-------------|
| `--integra-rtc KEY=VALUE[:KEY=VALUE...]` | Configure the Integra-B's built-in CDP6818 real-time clock (only `beebium-model-b-integra-b` accepts it). |
| `--rtc KEY=VALUE[:KEY=VALUE...]` | Configure the Master 128's MC146818 real-time clock, with the same keys as `--integra-rtc` (only `beebium-master-128` accepts it). |

| KEY | Values | Effect |
|-----|--------|--------|
| `clock` | `host` (default), `emulated` | `host`: the calendar follows the host's local time, so it keeps real time across host sleep and pauses. `emulated`: it advances only with emulated CPU cycles, so everything the clock does is a deterministic function of emulated time (reproducible sessions and tests). |
| `time` | `YYYY-MM-DDThh:mm[:ss]` or `YYYY-MM-DDThhmm[ss]` | Start the clock at this local time. |
| `offset` | e.g. `-10y`, `+5h`, `-1y6M` (units `y M d h m s`) | Start the clock this far from the host's local time. Mutually exclusive with `time`. |

The guest can still set the time itself (IBOS `*TIME=` / `*DATE=`); the
clock then runs on from what it set, under either time source.

Examples:

```bash
# Deterministic: start at 10:20:30 on 15 September 2026, advance with emulated time
beebium-model-b-integra-b --integra-rtc clock=emulated:time=2026-09-15T10:20:30
# Host time, but ten years ago
beebium-model-b-integra-b --integra-rtc offset=-10y
```

### list-fdcs

List available disc controllers that can be installed in machines with a disc controller socket.

```bash
beebium-model-b list-fdcs
```

Output varies by format (see [Output Formats](#output-formats)):

**`--format pretty`** (default for TTY):
```
Available disc controllers:
  acorn-1770 - Acorn 1770 (WD1770)
      Standard Acorn disc controller upgrade for BBC Model B
  acorn-8271 - Acorn 8271 (8271)
      Original Intel 8271 disc interface for BBC Model B (DFS 0.90-1.22)
  none - No disc controller (leave socket empty)
```

**`--format tsv`** (default for non-TTY):
```
id	display_name	fdc_chip	description
acorn-1770	Acorn 1770	WD1770	Standard Acorn disc controller upgrade for BBC Model B
acorn-8271	Acorn 8271	8271	Original Intel 8271 disc interface for BBC Model B (DFS 0.90-1.22)
none	No controller	-	Leave socket empty (no disc)
```

**`--format jsonl`**:
```
{"id":"acorn-1770","display_name":"Acorn 1770","fdc_chip":"WD1770","description":"Standard Acorn disc controller upgrade for BBC Model B"}
{"id":"acorn-8271","display_name":"Acorn 8271","fdc_chip":"8271","description":"Original Intel 8271 disc interface for BBC Model B (DFS 0.90-1.22)"}
{"id":"none","display_name":"No controller","fdc_chip":"-","description":"Leave socket empty (no disc)"}
```

### list-disc-formats

List the disc image formats the server loads: the floppy formats, then the hard-disc formats. Each has a `name`, a `kind` (`floppy` or `hard-disc`), a `description`, the file `extensions` it is named by, and whether it can be written. A front-end's file pickers take their accepted types from here: a floppy drive's from the `floppy` formats, a hard disc's from the `hard-disc` ones.

```bash
beebium-model-b list-disc-formats
```

**`--format tsv`** (default for non-TTY):
```
name	kind	description	extensions	write_support
SSD/DSD (DFS)	floppy	Acorn Disc Filing System sector image	.ssd,.dsd	yes
ADFS (ADF/ADL/ADM/ADS)	floppy	Advanced Disc Filing System sector image	.adf,.adl,.adm,.ads	yes
HFE (HxC Floppy Emulator)	floppy	HxC Floppy Emulator flux-level disc image	.hfe	yes
Acorn SCSI	hard-disc	Acorn SCSI hard disc image: the sectors in a .dat file, with the drive's geometry in a .dsc file beside it	.dat	yes
```

**`--format jsonl`**:
```
{"name":"SSD/DSD (DFS)","kind":"floppy","description":"Acorn Disc Filing System sector image","extensions":[".ssd",".dsd"],"write_support":true}
{"name":"Acorn SCSI","kind":"hard-disc","description":"Acorn SCSI hard disc image: the sectors in a .dat file, with the drive's geometry in a .dsc file beside it","extensions":[".dat"],"write_support":true}
```

A hard disc is a pair of files; `extensions` names the one a user picks (`.dat`), and the `.dsc` beside it goes with it.

### list-blank-discs

List the blank disc templates the server ships, in file name order: one empty disc image per format, which `create-disc` copies into place. Each has a `label` (its file name without the extension, which `create-disc` takes), its `filename`, its `kind` (`floppy`) and its `size_bytes`. The templates are found as the presets are (see [deployment.md](deployment.md#blank-disc-templates)); adding a format is adding a file there. DiscService's `ListBlankDiscs` gives a client the same list.

```bash
beebium-model-b list-blank-discs
```

**`--format tsv`** (default for non-TTY):
```
label	filename	kind	size_bytes
Acorn ADFS L 640K	Acorn ADFS L 640K.adl	floppy	655360
Acorn ADFS M 320K	Acorn ADFS M 320K.adm	floppy	327680
Acorn ADFS S 160K	Acorn ADFS S 160K.ads	floppy	163840
Acorn DFS 40T DS 200K	Acorn DFS 40T DS 200K.dsd	floppy	204800
Acorn DFS 40T SS 100K	Acorn DFS 40T SS 100K.ssd	floppy	102400
Acorn DFS 80T DS 400K	Acorn DFS 80T DS 400K.dsd	floppy	409600
Acorn DFS 80T SS 200K	Acorn DFS 80T SS 200K.ssd	floppy	204800
```

**`--format jsonl`**:
```
{"label":"Acorn ADFS L 640K","filename":"Acorn ADFS L 640K.adl","kind":"floppy","size_bytes":655360}
```

### create-disc

Create a blank disc image: copy the template with the given label to the destination, byte for byte, and print the new disc's absolute path. The copy is an ordinary writable file. Insert it as any other disc (`--floppy 0:<filepath>`, or DiscService's `InsertDisc`).

```bash
beebium-model-b create-disc "Acorn DFS 80T SS 200K" ~/Discs/Work.ssd
beebium-model-b create-disc "Acorn ADFS M 320K" ~/Discs/Work.adm --overwrite
```

The new disc always has the template's extension, which is what the server's format detection goes by when the disc is inserted: a destination without an extension gets the template's (`~/Discs/Work` becomes `~/Discs/Work.ssd`, and that is the path printed), and one with another extension is refused (`destination must end in .ssd: <path>`), since that copy would not load. The comparison ignores case. An existing destination is refused unless `--overwrite` is given; a directory is always refused. Exit codes: `EX_NOINPUT` (66) for an unknown label, `EX_CANTCREAT` (73) for an existing destination, `EX_IOERR` (74) when the copy cannot be written, `EX_USAGE` (64) for a wrong extension and for missing or extra arguments. DiscService's `CreateDisc(label, destination_path, overwrite)` does the same, with the same error messages, on the server's host.

### list-blank-hard-discs

List the blank hard disc templates the server ships, in label order: one empty ADFS hard disc per size, which `create-hard-disc` makes a new disc from. Each has a `label`, which `create-hard-disc` takes, and the `size_bytes` of the `.dat` it makes. The templates are found as the blank discs are (see [deployment.md](deployment.md#blank-hard-disc-templates)). DiscService's `ListBlankHardDiscs` gives a client the same list.

```bash
beebium-model-b list-blank-hard-discs
```

**`--format tsv`** (default for non-TTY):
```
label	size_bytes
Acorn ADFS 10 MB	10002432
Acorn ADFS 20 MB	20004864
Acorn ADFS 30 MB	30007296
```

**`--format jsonl`**:
```
{"label":"Acorn ADFS 10 MB","size_bytes":10002432}
```

### create-hard-disc

Create a blank hard disc: the template with the given label inflated to a `.dat` at the destination, with its geometry in a `.dsc` beside it, and print the new `.dat`'s absolute path. Both are ordinary writable files. Attach the disc as any other (`--scsi-hdd 0:<filepath>`).

```bash
beebium-model-b create-hard-disc "Acorn ADFS 10 MB" ~/Discs/Work.dat
beebium-model-b create-hard-disc "Acorn ADFS 30 MB" ~/Discs/Work --overwrite
```

A destination without an extension gets `.dat` (`~/Discs/Work` becomes `~/Discs/Work.dat`, beside `~/Discs/Work.dsc`, and the `.dat` is the path printed), and one with another extension is refused (`destination must end in .dat: <path>`); the comparison ignores case. An existing `.dat` or `.dsc` there is refused unless `--overwrite` is given; a directory is always refused. Exit codes are those of `create-disc`: `EX_NOINPUT` (66) for an unknown label, `EX_CANTCREAT` (73) for an existing destination, `EX_IOERR` (74) when the disc cannot be written, `EX_USAGE` (64) for a wrong extension and for missing or extra arguments. DiscService's `CreateHardDisc(label, destination_path, overwrite)` does the same, with the same error messages, on the server's host.

### list-blank-tapes

List the blank tape templates the server ships, in file name order: one empty UEF tape per length, which `create-tape` copies into place. Each has a `label` (its file name without the extension, which `create-tape` takes), its `filename`, its `kind` (`tape`), its `size_bytes` and its `duration_seconds`. The templates are found as the blank discs are (see [deployment.md](deployment.md#blank-tape-templates)); adding a length is adding a file there. CassetteService's `ListBlankTapes` gives a client the same list.

```bash
beebium-model-b list-blank-tapes
```

**`--format tsv`** (default for non-TTY):
```
label	filename	kind	size_bytes	duration_seconds
C15	C15.uef	tape	36	900
C30	C30.uef	tape	36	1800
C60	C60.uef	tape	36	3600
C90	C90.uef	tape	36	5400
```

**`--format jsonl`**:
```
{"label":"C15","filename":"C15.uef","kind":"tape","size_bytes":36,"duration_seconds":900.0}
```

The length is given to the millisecond: the residue below that is the Serial ULA clock's quantisation, not the tape's.

### create-tape

Create a blank tape image: copy the template with the given label to the destination, byte for byte, and print the new tape's absolute path. The copy is an ordinary writable UEF. Insert it as any other tape (`--tape <filepath>`, or CassetteService's `InsertTape`) and record on it (CassetteService's `Record`).

```bash
beebium-model-b create-tape "C30" ~/Tapes/Work.uef
beebium-model-b create-tape "C90" ~/Tapes/Work.uef --overwrite
```

The new tape always has the template's extension, `.uef`: a destination without an extension gets it (`~/Tapes/Work` becomes `~/Tapes/Work.uef`, and that is the path printed), and one with another extension is refused (`destination must end in .uef: <path>`). The comparison ignores case. An existing destination is refused unless `--overwrite` is given; a directory is always refused. Exit codes are those of `create-disc`: `EX_NOINPUT` (66) for an unknown label, `EX_CANTCREAT` (73) for an existing destination, `EX_IOERR` (74) when the copy cannot be written, `EX_USAGE` (64) for a wrong extension and for missing or extra arguments. CassetteService's `CreateTape(label, destination_path, overwrite)` does the same, with the same error messages, on the server's host.

### list-extensions

List every peripheral or transport extension that the server can recognise via a `--<cli-name>` flag, in the same priority order that `start` would resolve. See [Extension Search Paths](peripheral-extension-framework.md#extension-search-paths) in the extension framework doc for the full ordering rules.

```bash
beebium-model-b list-extensions
beebium-model-b list-extensions --extension-dir ~/my-beebium-plugins
beebium-model-b list-extensions --attaches-to serial-port
```

`--extension-dir` is repeatable; later paths override earlier ones (and the auto-detected `<exe-dir>/extensions`) for matching `cli` names.

`--attaches-to <point>` shows only extensions that attach to the given attachment point (e.g. `serial-port`); see [list-attachment-points](#list-attachment-points) for the available points. An extension may attach to several points, so it appears under each.

**`--format pretty`** (default for TTY):
```
Available extensions:
  --tube-65c02 (acorn-65c02-coprocessor) [built-in]
      An Acorn 6502 Second Processor: a 3 MHz 65C02 with 64K of its own memory, connected through the Tube.
  --tube-aes (acorn-aes-coprocessor) [/install/path/extensions]
      An Acorn ARM Evaluation System: a 6.67 MHz ARM1 processor with up to 4 MB of its own memory, connected through the Tube.
  --acorn-rtc [/install/path/extensions]
      The Acorn real-time clock module, which plugs into the user port and keeps the date and time.
  --amx-mouse [/install/path/extensions]
      The AMX Mouse, a three-button mouse which plugs into the user port. Its software needs the AMX ROM.
  ...
```

**`--format tsv`** (default for non-TTY):
```
cli_name	name	kind	source	attaches_to	description
tube-65c02	acorn-65c02-coprocessor	peripheral	built-in	tube	An Acorn 6502 Second Processor: a 3 MHz 65C02 with 64K of its own memory, connected through the Tube.
tube-aes	acorn-aes-coprocessor	peripheral	/install/path/extensions	tube	An Acorn ARM Evaluation System: a 6.67 MHz ARM1 processor with up to 4 MB of its own memory, connected through the Tube.
acorn-rtc	acorn-rtc	peripheral	/install/path/extensions	user-port	The Acorn real-time clock module, which plugs into the user port and keeps the date and time.
amx-mouse	amx-mouse	peripheral	/install/path/extensions	user-port	The AMX Mouse, a three-button mouse which plugs into the user port. Its software needs the AMX ROM.
```

**`--format jsonl`** — one JSON object per extension, with the same fields as the TSV form (`attaches_to` is a JSON array).

A `--extension-dir` argument that points to a non-existent directory is a hard error (exit code `EX_CONFIG` = 78). The auto-detected default is silent if absent.

### describe-extension

Show the parameter schema for a single extension. The argument matches against either the CLI flag stem (e.g. `tube-65c02`) or the canonical extension name (e.g. `acorn-65c02-coprocessor`).

```bash
beebium-model-b describe-extension acorn-rtc
beebium-model-b describe-extension --format jsonl scsi-hdd
```

**`--format pretty`** prints a parameter list with type, default, and description per parameter; `tsv` and `jsonl` emit one row per parameter.

Like `list-extensions`, `--extension-dir` is repeatable and can be used to look up extensions in user-supplied directories.

### list-serial-ports

List the host's serial ports, with the USB identity the OS reports for each
(best-effort). These are the values a configuration UI offers for an extension
parameter declared `choices_from` `"serial-ports"` (host-serial's `path`,
Piconet's `device_path`). Honours `--format pretty|tsv|jsonl`; `jsonl` gives
`path`, `usb_vendor_id`, `usb_product_id` (numbers or `null`), `manufacturer`,
`product` and `serial_number`.

```bash
beebium-model-b --format jsonl list-serial-ports
```

### list-attachment-points

List the attachment points an extension can plug into (the ids used by `attaches_to`), each with a display name and its occupancy. Pair it with `list-extensions --attaches-to <point>` to drive a configuration UI: enumerate the points, then for each point offer the extensions that attach to it.

```bash
beebium-model-b list-attachment-points
```

**`--format pretty`**:
```
Attachment points:
  serial-port (Serial Port) [0..1]
      The RS423 serial port, for modems, printers and other computers.
  1mhz-bus (1 MHz Bus) [0..N]
      The 1 MHz bus, the expansion connector for add-ons such as a SCSI host adapter.
  ...
```

Occupancy is an integer range `[min..max]`: how many extensions must and may attach. A connector is `0..1` (optional, at most one -- so the UI offers "which **one**, if any"); a bus is `0..N` (`N` = no upper bound, shown as `null` in jsonl). The range accommodates hardware that is not simply single-or-many -- e.g. a future twin-Tube machine would be `0..2`. `tsv` and `jsonl` carry `id`, `display_name`, `min_occupancy`, `max_occupancy` (blank/`null` when unbounded), and `description`. Like the other discovery commands, this needs no running emulator.

### list-description-placeholders

List the placeholders a machine description template can use: each one's key
(written `{key}` in a template), label, group and description, and its value
where it is known before launch. For people writing presets and launch
commands; a running server's `ListDescriptionPlaceholders` RPC lists every
placeholder, extensions' included, with live values.

```bash
beebium-model-b --format pretty list-description-placeholders
```

```
Machine:
  {machine-model}  Machine model = BBC Model B
      The machine's model, as the server reports it ("BBC Model B"). Never changes.
  {machine-preset}  Preset
      The name of the preset the machine was launched from; ...
Econet:
  {econet-station}  Econet station
      The station number in force: ...
  {econet-net}  Econet net
  {econet-transport}  Econet transport
Storage:
  {fdc-controller}  Floppy disc controller
      The fitted floppy disc controller's chip ("WD1770"); ...
Coprocessor:
  {coprocessor-cpu}  Coprocessor CPU
      The Tube coprocessor's CPU, as its plugin names it ("65C02", "65C102"); ...
  {coprocessor-clock}  Coprocessor clock
      The Tube coprocessor's clock ("3 MHz"), from the figure its plugin reports; ...
```

`tsv` carries `key`, `label`, `group`, `value` and `description`; `jsonl` the
same plus `insertion` (`{key}`), with `value` `null` where it is only known at
launch. Like the other discovery commands, this needs no running emulator.

### describe-conditions

List every name a debugger breakpoint or watchpoint condition can use on this
model, with what it means and where it applies: `built_in` (the CPU's
registers and flags, `cycles`, `hits`), `machine` (this model's latches, such
as `bank` and `romsel`, the beam -- `crtc_row`, `field` and the like -- and on
a B+ `acccon` and `vdusel`) and `watchpoint`
(the access a watchpoint judges: `addr`, `value`, `write`, and `shadow_access`
on a model with shadow RAM). The same list `GetCpuDescriptor` gives for a
running machine. Honours `--format`.

```bash
beebium-model-b-plus --format tsv describe-conditions
```

### describe-preset-schema

Output what a preset for this model may contain, as JSON: one section per
preset key (`speed`, `startup`, `mos_image_uri`, `storage`, `sideways_bank`,
`econet`, `extensions`) with its ranges, defaults and choices. Used by GUIs to
build a configuration UI before any machine is launched.

```bash
beebium-model-b describe-preset-schema
```

The sections are described in [preset-schema.md](preset-schema.md#describe-preset-schema).

### resolve-preset

Load a preset exactly as `start --preset` would, without building a machine,
and print the machine it describes as a preset document with every key
present: defaults filled in, relative paths resolved, the model's default ROMs
as explicit slots and every extension parameter given. Each configured
extension's plugin is loaded to check its own configuration (an RTC start time
its register layout cannot hold, for example); its findings join the
diagnostics.

```bash
beebium-model-b resolve-preset model-b-l3fs-aun          # the document on stdout
beebium-model-b resolve-preset ./my.beebium-preset --json
```

With `--json`, stdout is `{"preset": <document or null>, "diagnostics": [...]}`,
each diagnostic `{"severity", "path" (a JSON pointer), "message"}`. Exits 0 with
no errors, 78 when the preset does not describe a valid machine for this model,
66 when it cannot be found or read. See
[preset-schema.md](preset-schema.md#resolve-preset).

### Preset Management Subcommands

These subcommands manage preset files. GUIs invoke these rather than implementing preset logic directly, ensuring consistent behavior across all clients.

#### list-presets

List available presets for this model (and those naming no model), or with
`--all-models` every model's, from any one executable.

```bash
beebium-model-b [--format pretty|tsv|jsonl] list-presets [--all-models] [--json]
```

The output follows the global `--format` option: pretty on a terminal, TSV when piped. `--json` is an alias of `--format jsonl`.
A preset with no `name` is listed by its model's display name (the model it
names or, naming none, this executable's).

**`pretty`** (the id column is as wide as the longest id plus a two-space gap):
```
Built-in presets:
  model-b                 BBC Model B  [base]
  model-b-with-acorn-dfs  BBC Model B with Acorn DFS

User presets:
  my-elite-setup          My Elite Setup
```

**`tsv`**:
```
id	name	source	base
model-b	BBC Model B	system	true
model-b-with-acorn-dfs	BBC Model B with Acorn DFS	system	false
my-elite-setup	My Elite Setup	user	false
```

**`jsonl`** (one object per preset). Each row has `id`, `name` and `source`,
then whichever of `model`, `machine_description`, `description` and `release_date` the
preset gives (a field it does not give is omitted, never `null`), then
`filepath`, `thumbnail` (whether `show-preset --thumbnail` has one to write),
`base` (whether it is the plainest machine of its model, for a picker to list
first; see [Base presets](preset-schema.md#base-presets)),
`facets`, the values a catalogue filters by (see
[Facets](preset-schema.md#facets) and `describe-facets` below), and `keywords`,
the other words a search finds the preset by, in that order:
```json
{"id":"model-b","name":"BBC Model B","source":"system","model":"model-b","description":"A standard Model B","release_date":"1981","filepath":"/usr/share/beebium/presets/model-b.beebium-preset","thumbnail":true,"base":true,"facets":{"model":"Model B","coprocessor":"None","disc_controller":"None","network":"None","storage":["Cassette"],"peripherals":[]},"keywords":["BBC","Micro","Acorn"]}
{"id":"my-elite-setup","name":"My Elite Setup","source":"user","model":"model-b","filepath":"/home/me/.config/beebium/presets/my-elite-setup.beebium-preset","thumbnail":false,"base":false,"facets":{"model":"Model B","coprocessor":"None","disc_controller":"1770","network":"None","storage":["Floppy","Cassette"],"peripherals":[]},"keywords":["BBC","Micro","Acorn","WD1770","Western Digital"]}
```

#### describe-facets

List the facets a preset catalogue filters by, in display order.

```bash
beebium-model-b [--format pretty|tsv|jsonl] describe-facets [--json]
```

Each facet has a `key` (the key of its value in a `list-presets` row's
`facets`), a `label` and a `kind`: `exclusive` (every preset has one value) or
`set` (any number, none included). The output follows the global `--format`
option, as `list-presets` does; `--json` is an alias of `--format jsonl`:
```json
{"key":"model","label":"Model","kind":"exclusive"}
{"key":"coprocessor","label":"Coprocessor","kind":"exclusive"}
{"key":"disc_controller","label":"Disc controller","kind":"exclusive"}
{"key":"network","label":"Network","kind":"exclusive"}
{"key":"storage","label":"Storage","kind":"set"}
{"key":"peripherals","label":"Peripherals","kind":"set"}
```
How each value is derived is in [Facets](preset-schema.md#facets).

#### show-preset

Output the contents of a preset file.

```bash
beebium-model-b show-preset <id-or-path>
beebium-model-b show-preset <id-or-path> --thumbnail --output <filepath>
```

Outputs the preset JSON to stdout. Useful for inspection or piping to editors.
The preset is named as `--preset` names one: a file or directory path or, failing that, the
id of a system or user preset. Any executable shows any model's preset.

With `--thumbnail`, writes the preset's thumbnail (a PNG) to `--output`
instead. A preset without a thumbnail is an error (`NOINPUT`, 66), with one
line on stderr, and nothing is written.

#### create-preset

Create a new preset.

```bash
beebium-model-b create-preset --name "My Elite Setup" [--from <source-id>] [--output <path>]
```

| Option | Description |
|--------|-------------|
| `--name <name>` | Display name for the preset (required) |
| `--from <id\|path>` | Source preset to copy configuration from (optional). The files a directory or archive preset holds beside its document (not its thumbnail) come with it, still named as the source names them |
| `--base` | Mark it a [base preset](preset-schema.md#base-presets), for a picker to list first. Never taken from the `--from` preset |
| `--output <path>` | Write preset to specified path instead of user presets directory; never the `--from` preset itself (`USAGE`) |
| `--unpack` | With `--output`: write a new directory laid out as the archive is, for editing, instead of the archive |
| `--station <1-254>\|auto[:lo-hi]` | Fit Econet, recorded as `econet.station` (`auto` is recorded verbatim and resolved at each launch) |
| `--aun ...` / `--piconet ...` | Recorded as the preset's `econet.transport`, same grammar as `start`. Requires `--station`; at most one transport |

The preset is written as a `.beebium-preset` zip archive holding `preset.json`
(see [preset-schema.md](preset-schema.md)). The preset ID is derived by slugifying the name. Outputs the created preset ID (or path if `--output` used) on success:
```
my-elite-setup
```

`create-preset` also accepts every machine option `start` does that a preset can record: `--description`, `--release-date`, `--machine-description` (a description template, recorded as written; see [Machine Name and Description](#machine-name-and-description)), `--speed`, `--screen-mode`, `--auto-boot`, `--links`, `--mos`, `--language-rom` (recorded as the model's language slot), `--fdc`, `--floppy` (a relative path is taken from the working directory, as for `start`, and recorded absolutely), `--tape` (recorded as `storage.cassette.image_uri`), `--sideways` and other `--<extension>` flags; `create-preset --help` lists them. With `--from`, each flag overrides the source preset as it would on a `start` command line: a `--sideways` or `--floppy` replaces only the slot or drive it names. The file format is described in [preset-schema.md](preset-schema.md). The options are parsed exactly as `start` parses them (`--from` playing `--preset`), and only what was given is recorded: a parameter left to its default, or an instance id the server would generate, is left out, so the preset keeps following the defaults. For example `--station auto:40-49 --aun port=0:discovery=off` records `"station": "auto:40-49"` and `{"discovery": "off", "port": "0"}`. A relative path with a directory component (a `--floppy`, `--sideways` image, `--mos` or an extension file parameter) is taken from the working directory and recorded absolutely; a bare name (a ROM, a bundled ROM or a hard disc to be searched for) is kept. Options that configure the launch rather than the machine (`--port`, `--wait`, `--advertise`, ...) and those with no preset form (`--write-protect`, `--hide`, `--motherboard-link`, a board RTC) are refused.

If `--from` is omitted, creates a minimal "bare" preset for the model containing just the model ID, name, and release date.

**Build system usage**: CMake generates each system preset unpacked, boots it to
capture its thumbnail into it, and exports it as the archive:
```bash
beebium-model-b create-preset --name "BBC Model B" --output preset-sources/model-b --unpack
beebium-model-b capture-screenshot --preset preset-sources/model-b --output preset-sources/model-b/thumbnail.png
beebium-model-b export-preset preset-sources/model-b --output presets/model-b.beebium-preset
```

#### delete-preset

Delete a user preset.

```bash
beebium-model-b delete-preset <id>
```

Only user presets can be deleted. Attempting to delete a system preset returns an error.

#### import-preset

Import a preset into the user presets directory.

```bash
beebium-model-b import-preset <path>
```

Stores the preset in the user presets directory as a `.beebium-preset` zip
archive: an archive with every member it holds, a directory archived with every
file it holds (hidden files such as `.DS_Store` left out), or a lone preset file
wrapped; its document is stored exactly as written. The id comes from the name
it is imported by, without a preset suffix. Any
executable imports any model's preset: the preset's `model` must name a known
model, and nothing more is checked here; `resolve-preset` and `start`, in that
model's executable, check the whole preset. Handles ID conflicts by appending
numbers (e.g., `elite-setup-2`); an id is never one a system preset has.

Outputs the imported preset ID on success.

#### export-preset

Export a preset to a specified path.

```bash
beebium-model-b export-preset <id-or-path> --output <path> [--unpack]
```

Writes the preset as a `.beebium-preset` zip archive holding `preset.json` and
every file the preset holds beside it, or with `--unpack` as a new directory
laid out as the archive is, for editing. The preset is named as `--preset` names
one: a file, directory or archive path or, failing that, the id of a system or
user preset. An `--output` naming the preset being read is refused (`USAGE`).

### Saved Machine Subcommands

#### create-machine

```bash
beebium-model-b create-machine --output <dirpath> [--preset <id|path>] [machine options]
```

Makes a saved machine at `<dirpath>`, which must not exist (`CANTCREAT`, 73,
when it does), without running it, and prints its path. The directory holds
the preset unpacked, with any machine options recorded over it as
`create-preset` records them (launch options are refused), as `preset.json`
beside every file the preset holds, its thumbnail included; a `machine.json`
giving it a new uuid, its description (`--machine-description`, else the
preset's `machine_description`, else none), its model, the preset it came from
and when it was made (its name is its directory's); and the `<name>.beebium-machine` document file and folder metadata.
Every extension instance's id is recorded in `preset.json`, so the instance
finds the state it keeps (`extensions/<id>/`) on every run.
A file an option names by location (an absolute path) stays the user's own and
is opened in place on every run.

```bash
beebium-model-b create-machine --preset model-b-l3fs-aun --output "File Server.beebium-machine"
beebium-model-b start --machine "File Server.beebium-machine"
```

#### describe-machine

```bash
beebium-model-b describe-machine <dirpath|document> [--format pretty|tsv|jsonl]
```

Describes a saved machine of any model: `machine_dirpath`, `name` (its
document's name: the directory's name without `.beebium-machine`),
`description` (a template; absent when it has none), `uuid`, `model` (the
model id), `model_name` (the model's display name, such as "BBC Master 128",
which the clients show on a saved machine's card; absent for a model this
server does not know), `preset` (absent when unknown), `created`,
`last_used` (absent until it has run), `thumbnail_filepath` (absent until it
has one) and `locked_by_pid` (absent when no process is running it). Times are
ISO 8601 UTC. `--format` may also be given before the subcommand. Exits
`NOINPUT` (66) for a path that is not a saved machine and `DATAERR` (65) when
its `machine.json` cannot be read.

```
$ beebium-model-b describe-machine "File Server.beebium-machine" --format jsonl
{"machine_dirpath":"/Users/me/File Server.beebium-machine","name":"File Server","description":"L3 File Server, station {econet-station}","uuid":"f146a756-...","model":"model-b","model_name":"BBC Model B","preset":"model-b-l3fs-aun","created":"2026-10-17T15:28:56Z","thumbnail_filepath":"/Users/me/File Server.beebium-machine/thumbnail.png"}
```

#### reset-battery

```bash
beebium-model-b reset-battery <dirpath|document>
```

Forgets the battery-backed state of a saved machine that is not running, as
taking out the battery does: at its next run each battery-backed unit -- the
core's (an Integra-B's board RAM and clock) and each extension's (an
`acorn-rtc` clock) -- starts from the contents of a newly set-up board. Exits `TEMPFAIL` (75), naming the
process, when the machine is running.

### AUN Map Subcommands

These subcommands edit the per-user `aun-map.json` (the standing AUN peer map; see [networking.md](networking.md#the-aun-map-file-aun-mapjson)). They are model-independent and need no ROMs or running server. They write the file atomically through the same library the running server uses, preserving entry order and unknown keys, so a running instance picks a write up on its next poll of the file (every ~2.5 s, on its own timer whatever the discovery mode -- #165). Every one honours the `BEEBIUM_AUN_MAP_FILEPATH` environment variable and a `--map-file <path>` (or `--map-file=<path>`) option, which wins over the environment; without either, the shared per-user path is used: `~/Library/Application Support/Beebium/aun-map.json` on macOS, `%APPDATA%\Beebium\aun-map.json` on Windows, `$XDG_CONFIG_HOME/beebium/aun-map.json` (else `~/.config/beebium/aun-map.json`) elsewhere. Unlike `--aun map-file=`, the word `none` is not special here. GUIs that talk to a running (possibly remote) server use the `AunService` map RPCs instead; these subcommands are for scripts and hand setup.

Exit codes: `64` for a bad argument (a malformed `net.stn`, net, port or subnet, or the wrong number of arguments), `65` when the existing file is malformed (the error names the position), `74` when the file cannot be written, `78` from `create-aun-map` when the file already exists.

#### report-aun-map-filepath

```bash
beebium-model-b report-aun-map-filepath [--map-file <path>]
```

Outputs the resolved `aun-map.json` path (after `--map-file` and `BEEBIUM_AUN_MAP_FILEPATH`).

#### create-aun-map

```bash
beebium-model-b create-aun-map [--map-file <path>]
```

Writes a template `aun-map.json` with one example peer (`0.254` at `192.168.1.10:32768`) and one example subnet (net `128` = `192.168.1.0/24`), whose labels explain the PiEconetBridge and RISC OS cases. Refuses to overwrite an existing file (exits `78`, configuration error).

#### show-aun-map

```bash
beebium-model-b [--format pretty|tsv|jsonl] show-aun-map [--map-file <path>]
```

Shows the parsed peers and subnets with their labels and host-resolution state, in the global output format. `pretty` lists the file path, then peers and subnets, and any unknown top-level keys (which a write always preserves). `tsv` has the columns `kind net stn host_or_subnet port label resolved` (`resolved` is the IPv4 address, or `unresolved`). `jsonl` emits one object per entry: `{"kind":"peer","net","station","host","port","label","resolved","resolved_ip"}` or `{"kind":"subnet","net","subnet","label"}`. A missing file shows as empty.

#### add-aun-peer

```bash
beebium-model-b add-aun-peer <net.stn> <host> <port> [--label <text>] [--map-file <path>]
```

Adds or replaces the `peers` entry for `net.stn` (net 0-255, station 1-254; both parts are required, e.g. `0.254`). `host` is an IPv4 literal or a DNS name; `port` is 1-65535. Creates the file if it does not exist. Entry order and unknown keys in the file are preserved.

#### remove-aun-peer

```bash
beebium-model-b remove-aun-peer <net.stn> [--map-file <path>]
```

Removes the `peers` entry for `net.stn`. Exits `0` whether or not an entry was present, reporting which.

#### add-aun-subnet

```bash
beebium-model-b add-aun-subnet <net> <a.b.c.0/24> [--label <text>] [--map-file <path>]
```

Adds or replaces the `subnets` entry for `net` (0-255; the RISC OS convention: station is the last octet, port 32768). Only `/24` is supported; the address is stored as written and its last octet is ignored.

#### remove-aun-subnet

```bash
beebium-model-b remove-aun-subnet <net> [--map-file <path>]
```

Removes the `subnets` entry for `net`. Exits `0` whether or not an entry was present, reporting which.

### capture-screenshot

Run the emulator headlessly for a short time and write the framebuffer to a PNG
(used to generate preset thumbnails). Accepts all `start` options (`--preset`,
`--fdc`, `--sideways`, `--tube-65c02`, ...), so it runs any coprocessor the
configuration installs, exactly as `start` would. The one exception is the
network: a station with `--aun` or `--piconet` is captured on a network of its
own, and no socket or serial port is opened.

```bash
beebium-model-b capture-screenshot --output <filepath> [options]
```

| Option | Description |
|--------|-------------|
| `--output <filepath>` | Output PNG filepath (required) |
| `--duration <seconds>` | Emulation time before capture (default: the preset's `thumbnail_capture_delay_seconds`, else 2.0) |
| `--border <pixels>` | Black border around the image (default: 20) |
| `--crop <mode>` | `none` (default) or `auto` |

The PNG applies the same progressive-mode height doubling as the clients, so
every mode captures at the same picture size.

`--crop auto` crops to the screen's content -- a boot banner typically sits
top-left in a mostly black frame -- and enlarges it to the same image size and
border a `--crop none` thumbnail would have, so a thumbnail set stays uniform in
aspect and pixel size while the banner is legible. The crop keeps the frame's
aspect ratio and is resampled to the output with a filtered (Lanczos-3) per-axis
scale -- not pixel-replicated -- so the enlargement is smooth rather than blocky.
`--crop none` (and omitting `--crop`) leaves the output exactly as before,
scaled nearest-neighbour. An unknown mode is a usage error.

### help

Show help for a subcommand.

```bash
beebium-model-b help                # Global help
beebium-model-b help start          # Start subcommand help
beebium-model-b help list-fdcs      # List-fdcs subcommand help
```

## Exit Codes

Exit codes follow sysexits.h conventions:

| Code | Name | Description |
|------|------|-------------|
| 0 | OK | Success |
| 64 | USAGE | Command line usage error |
| 65 | DATAERR | Data format error |
| 66 | NOINPUT | Cannot open input file |
| 70 | SOFTWARE | Internal software error |
| 74 | IOERR | I/O error |
| 78 | CONFIG | Configuration error |

## Examples

```bash
# Basic usage with defaults
beebium-model-b
beebium-model-b start

# Load a game disc and auto-boot
beebium-model-b start --floppy 0:elite.ssd --auto-boot

# Insert a tape and press play
beebium-model-b start --tape elite.uef

# Make a blank tape to SAVE to
beebium-model-b create-tape "C30" ~/Tapes/Work.uef

# Replace BASIC with Forth
beebium-model-b start --sideways slot=15:type=rom:image=forth.rom

# Multiple ROMs
beebium-model-b start --sideways slot=14:type=rom:image=dfs.rom --sideways slot=13:type=rom:image=viewsheet.rom

# Configure slot as RAM
beebium-model-b start --sideways slot=4:type=ram

# Sideways RAM, write-protected from boot (ATPL Sidewise slot 15)
beebium-model-b-atpl-sidewise start --sideways slot=15:type=ram:write-protect

# Remove default DFS on Model B+ (leave slot 11 empty)
beebium-model-b-plus start --sideways slot=11:type=empty

# Dynamic port for testing
beebium-model-b start --port 0

# Use default port in hex (0xBEEB = 48875)
beebium-model-b start --port 0xbeeb

# Wait for API control (automated testing)
beebium-model-b start --wait=api --port 0

# Start in Mode 0 instead of Mode 7
beebium-model-b start --screen-mode 0

# Screen mode in binary (0b101 = 5)
beebium-model-b start --screen-mode 0b101

# Keyboard links in hex (0xff = 255)
beebium-model-b start --links 0xff

# List available disc controllers
beebium-model-b list-fdcs

# What a preset for this model may contain
beebium-model-b describe-preset-schema

# What a preset resolves to, every key filled in
beebium-model-b resolve-preset model-b-disc

# Output formats (auto-detected by default)
beebium-model-b --format pretty list-fdcs    # Human-friendly
beebium-model-b --format tsv list-presets    # Tab-separated
beebium-model-b --format jsonl list-fdcs     # JSON Lines
beebium-model-b list-fdcs | cat               # Auto-selects tsv (piped)

# Install disc controller (Model B only)
beebium-model-b start --fdc acorn-1770

# Help variants
beebium-model-b --help              # Global help
beebium-model-b help                # Global help
beebium-model-b help start          # Start subcommand help
beebium-model-b start --help        # Start subcommand help
```

## Environment Variables

| Variable | Description |
|----------|-------------|
| `BEEBIUM_NO_PACING` | Disable real-time pacing (run at maximum speed) |
| `BEEBIUM_AUN_MAP_FILEPATH` | The AUN map file, used when `--aun map-file=` / `--map-file` is not given (empty = unset) |
| `BEEBIUM_AUN_AUTO_STATE_FILEPATH` | The per-host `--station auto` hint file (default `aun-auto-next` in the per-user directory that holds the default map file); `none` disables the hint |
| `BEEBIUM_AUN_AUTO_MIN_OBSERVE_MS`, `BEEBIUM_AUN_AUTO_QUIET_MS`, `BEEBIUM_AUN_AUTO_BUDGET_MS` | `--station auto` browse timings (defaults 1500 / 600 / 4000) |
| `BEEBIUM_AUN_TRACE` | Set (to anything) to log AUN packets and discovery collisions to stderr |
| `BEEBIUM_PICONET_TRACE` | Set (to anything) to log the Piconet serial protocol to stderr. Lines beginning `piconet-trace` carry a UTC time in microseconds: `tx` when a transmission is queued, written to the port and answered, joined by `seq` and `handle`; `rx` for each frame from the adapter, with its source and port; `handshake` for a watchdog timeout, a reset, or a packet held or dropped, with the stage; `adlc` for a received frame the guest discarded unread |
| `BEEBIUM_POINTER_TRACE_FILEPATH` | Appends a trace of every pointer event the server receives and of every frame of the pointer follower (target, guest position, error, state, counts asked and owed, converged) to this file, one record a line, for replaying a hand against the follower; it begins with comment lines naming the server version, the model, what each sideways socket holds, the disc controller, the pointing devices and their configuration, and the machine as a preset, so that it can be replayed on the same machine (#211) |

## Server Lifecycle

1. **Startup**: Server loads ROMs, initializes machine, binds gRPC port
2. **Ready**: Prints "BBC Model B ready. Press Ctrl+C to stop."
3. **Wait** (if `--wait`): Blocks until condition met
4. **Running**: Main emulation loop at ~2MHz (paced) or maximum speed
5. **Shutdown**: On SIGINT/SIGTERM, `RequestShutdown`, or (with `--exit-with-parent`) the end of stdin, notifies clients via `WatchServerStatus`, then exits

Clients can subscribe to `SystemService/WatchServerStatus` to receive:
- `SERVER_STATUS_READY` immediately on subscription
- `SERVER_STATUS_SHUTTING_DOWN` when shutdown begins (with grace period)

## See Also

- [grpc-server.md](grpc-server.md) - gRPC service documentation
- [deployment.md](deployment.md) - ROM discovery and installation
- [keyboard.md](keyboard.md) - Keyboard matrix documentation
