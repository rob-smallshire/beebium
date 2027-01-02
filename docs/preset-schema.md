# Preset Schema

A **preset** is a JSON document that describes one machine configuration:
the model, the ROMs, the disc, tape and network hardware, the extensions plugged
into it, and how it starts. `start --preset <id|path>` launches the machine a
preset describes. A front-end's New Machine dialog edits a preset as a draft,
launches it by writing it to a file and passing `--preset`, and saves it with
`create-preset`.

**Forms.** A stored preset -- system or user -- is one zip archive,
`<id>.beebium-preset`, holding the document as `preset.json`, its thumbnail
as `thumbnail.png`, and any file the document references from inside it (a
disc image, a ROM). Anywhere a preset is given by path (`--preset`,
`resolve-preset`, `show-preset`, `import-preset`, `export-preset`,
`create-preset --from`) it may also be a **directory** laid out as the archive
is, or a **lone document**. The form is told by what is there, not by its
name: a file that starts as a zip archive does is an archive, whatever it is
called; a directory holds its document as `preset.json`; any other file is the
document itself, whatever it is called (`preset.json`, `my-game.json`). A
directory or an archive is the container its references are written in; a
lone document's container is the directory holding it. `import-preset` stores
any of them as an archive, and `export-preset --unpack` writes the directory
for editing.

This document is the reference for the file format as the server implements
it (`src/server/include/beebium/server/PresetLoader.hpp`, and `apply_preset` and
the merge steps in `PresetResolution.hpp`). Where the system and user presets live,
and how an id is found, is in [deployment.md](deployment.md#preset-discovery). The
commands that list, show, create, import, export and delete presets are in
[cli.md](cli.md#preset-management-subcommands).

## Contents

- [An example](#an-example)
- [Top-level keys](#top-level-keys)
- [File references](#file-references)
- [Machine settings](#machine-settings): `speed`, `startup`, `mos_image_uri`
- [Storage](#storage)
- [Sideways ROM/RAM bank](#sideways-romram-bank)
- [Econet](#econet)
- [Extensions](#extensions), [attachment](#attachment)
- [Library](#library)
- [Which models accept what](#which-models-accept-what)
- [Command line over preset](#command-line-over-preset)
- [Diagnostics](#diagnostics)
- [resolve-preset](#resolve-preset)
- [describe-preset-schema](#describe-preset-schema)
- [Facets](#facets)
- [Base presets](#base-presets)
- [Not in a preset](#not-in-a-preset)

## An example

The shipped Level 3 File Server preset, as `create-preset` writes it:

```json
{
  "model": "model-b",
  "name": "Station 254 (L3 File Server, Model B)",
  "release_date": "1985",
  "description": "Level 3 File Server: ADFS + ANFS, SCSI disc, 65C02 copro",
  "machine_description": "L3 File Server, station {econet-station}",
  "startup": { "auto_boot": true },
  "storage": { "fdc_socket": { "id": "acorn-1770" } },
  "sideways_bank": {
    "slots": [
      { "slot": 9, "type": "rom", "image_uri": "acorn-anfs_4_18.rom" },
      { "slot": 10, "type": "rom", "image_uri": "acorn-adfs_1_30.rom" }
    ]
  },
  "econet": {
    "station": 254,
    "transport": { "name": "aun", "parameters": { "discovery": "on", "net": "0", "port": "0" } }
  },
  "extensions": [
    { "name": "acorn-rtc", "config": { "layout": "7bit-year-in-r7" } },
    { "name": "acorn-scsi" },
    { "name": "scsi-hard-disc", "config": { "image": "l3fs-v1_26c.dat", "scsi-id": 0 } },
    { "name": "acorn-65c02-coprocessor" }
  ]
}
```

Every key is optional except that a preset launched by a model's executable
must name that model if it names one. A key a preset leaves out takes the
model's default, which `resolve-preset` shows.

## Top-level keys

| Key | Type | Meaning |
|-----|------|---------|
| `model` | string | The machine type, e.g. `model-b`, `model-b-plus`. Must match the executable's model, or the launch fails with `CONFIG` (78) |
| `name` | string | The preset's display name. Default: the display name of its model (the model it names or, naming none, the one it runs as) |
| `release_date` | string | `YYYY`, `YYYY-MM` or `YYYY-MM-DD`, for sorting in a picker |
| `description` | string | One line for a preset picker |
| `base` | bool | Marks a base preset: the plainest machine of a model or board, with nothing fitted beyond what the board itself brings, for a picker to list first. It has no effect on the machine. Default: `false`. Exactly one built-in preset of each model has it (see [Base presets](#base-presets)) |
| `machine_description` | string | The machine's description, shown beside its name: a template with `{key}` placeholders (see `list-description-placeholders` and [cli.md](cli.md#machine-name-and-description)). Default: none. The machine's name is not in the preset: it is the preset's `name` and the launcher's ordinal, or a saved machine's document name |
| `speed` | number or `"unlimited"` | [Emulation speed](#speed) |
| `startup` | object | [Startup keyboard links](#startup) |
| `nvram` | object | [Non-volatile configuration](#nvram): the `*CONFIGURE` options and bytes of a machine whose start-up options are in battery-backed memory |
| `mos_image_uri` | string | [The MOS ROM](#mos_image_uri) |
| `storage` | object | [Disc controller, floppy drives and cassette](#storage) |
| `sideways_bank` | object | [Sideways ROM and RAM slots](#sideways-romram-bank) |
| `econet` | object | [Econet station and transport](#econet) |
| `extensions` | array | [Peripheral and coprocessor extensions](#extensions) |
| `library` | object | [The preset's own library](#library): which of the built-in library's kinds it hides |
| `thumbnail_capture_delay_seconds` | number | How long `capture-screenshot` runs the machine before capturing the preset's thumbnail |
| `auto_boot` | bool | The older place for `startup.auto_boot`: still read, with a warning, never written |

The keys are listed once, in `kPresetKeys` (`PresetLoader.hpp`), in the order
above: the loader reads them in that order, `create-preset` and
`resolve-preset` write them in it, and `describe-preset-schema` gives its
sections in it. Any other top-level key is ignored with a warning. A `null` value means the
same as leaving the key out, so a `resolve-preset` document, which writes
`null` for "nothing here", loads as it reads.

## File references

A preset refers to files in five places: floppy images, the cassette's tape
image, sideways ROM and RAM images, the MOS, and extension parameters whose manifest type is `filepath`
(a hard-disc image, a coprocessor ROM, AUN's `map-file`) or `dirpath`
(job-file-printer's `directory`). Every one of them,
and every file named on the command line, is resolved by one rule. A
reference is resolved from where it is written, its **container**: a preset's
archive or directory (or the directory holding a lone preset document) for a
preset, the working directory for the command line. An archive is anchored on
its own path as if it were a directory, so `discs/game.ssd` written in
`/p/elite.beebium-preset` is the member `discs/game.ssd`, and `../x.ssd` is the
file `/p/x.ssd` beside it. Values
given with `--preset` resolve as if written in the preset.

1. **A bare name** (no directory component, such as `game.ssd` or
   `acorn-dfs_2_26.rom`) is looked for on a search path:
   1. the container;
   2. the per-user directory for that kind of resource: `discs/` for floppy
      and hard-disc images, `tapes/` for tape images, `roms/` for ROMs, under
      the per-user Beebium
      directory ([deployment.md](deployment.md#environment-variables));
   3. for a ROM, the system directory for it: the ROM directory
      ([deployment.md](deployment.md#rom-discovery-algorithm)), or, for a
      coprocessor's ROM, the `roms/` of the plugin that ships it. Discs and
      tapes have none: a preset that needs one carries it
      ([deployment.md](deployment.md#bundled-discs-and-machine-directories)).
2. **A relative path with a directory component** (`discs/game.ssd`,
   `../roms/forth.rom`) is resolved against the container.
3. **An absolute path** is used as it is; a path beginning `/` counts as
   absolute on Windows too. A floppy or tape image may also be a
   `file:///...` URI;
   a ROM or RAM image may not, and is a name or a path only.
4. **A leading `~/`** (or `~\`) is the home directory (`HOME`, else
   `USERPROFILE`), on every platform, before rules 2 and 3.

A name found nowhere is an error naming every directory searched, in order.
When a per-user ROM takes the place of a system or plugin ROM of the same
name, the server says so on one line, naming both files.

What is done with a disc image found depends on who owns it. Media a
template names by search or by position within itself is the machine's own
copy; media the user names by location is the user's own file. A disc found
by search (in the container or the per-user `discs/`), or named by a path
inside the preset, is copied into the machine's own directory, so the guest's
writes change the machine and never the preset or the user's `discs/`. A disc
named by an absolute or `~/` path outside the preset, or on the command line,
is opened in place, writable
([deployment.md](deployment.md#bundled-discs-and-machine-directories)). A tape
is treated as a floppy is: one found by search (in the container or the
per-user `tapes/`), or named by a path inside the preset, is copied into the
machine's own directory, and one named by a path elsewhere is opened in place.
ROMs are only read.

A `filepath` parameter its manifest declares neither `media` nor `bundled`
names a **location** the extension owns and may create (AUN's `map-file`), not a
resource: rules 2-4 apply, but it is never searched for, so a file that does
not exist yet is not an error, and a bare value is the extension's own (such
as `map-file: "none"`).

A `dirpath` parameter names a directory the extension owns and may create,
such as job-file-printer's `directory`. It is anchored as a location
`filepath` is, never searched for and never extracted from a preset
archive. A value that names an existing file is refused before the machine
starts, with the parameter named.

The reference is kept as written. A bare name stays bare in `resolve-preset`'s
output, so a preset and the files beside it can move together; a relative
path is written absolute; a floppy or tape path is written as a `file://` URI,
percent-encoded. `create-preset` records what the command line meant: a bare
name found in the working directory as that file's path, a bare name found
per-user or in a system directory bare, since its meaning is the search.

## Machine settings

### speed

A positive multiple of real time (`1.0` is real time, `2` twice as fast), or
the string `"unlimited"` to run flat out. Default `1.0`. The same values as
`--speed`. Zero, a negative number or any other string is an error.

### startup

The keyboard links the MOS reads at power-up, in one of two forms:

```json
"startup": { "screen_mode": 3, "auto_boot": true }
"startup": { "links": 135 }
```

| Key | Type | Meaning |
|-----|------|---------|
| `screen_mode` | integer 0-7 | The screen mode at power-up. Default 7 |
| `auto_boot` | bool | Reverse the boot action: a reset or BREAK boots the disc's `!BOOT` and SHIFT+reset or SHIFT+BREAK does not. Default `false` |
| `links` | integer 0-255 | The whole links byte. Cannot be combined with `screen_mode` or `auto_boot` |

These are the preset forms of `--screen-mode`, `--auto-boot` and `--links`. A
top-level `auto_boot` is read as `startup.auto_boot` with a warning; giving both
a top-level `auto_boot` and a `startup` that sets the links is an error.

`links` is the byte the machine reads: the eight start-up option links on the
keyboard circuit board (SW2 in the Advanced User Guide's Appendix J), Link 1
being bit 7 and Link 8 bit 0, a set bit an open link and a clear bit a made
one. Bits 0-2 are the screen mode; bit 3 clear reverses the boot
action of reset and BREAK (`auto_boot`); bits 4 and 5 (links 4 and 3) set the disc drive timings, which
depend on the disc controller and filing system ROM; bit 6 is unused by the
MOS; bit 7 clear makes DNFS start in NFS rather than DFS. `screen_mode` and
`auto_boot` write their bits into 255, so `{"screen_mode": 3, "auto_boot":
true}` is the byte 243 (`&F3`); a byte converts back to them only when bits
4-7 are all set. `resolve-preset` writes whichever form the preset uses and
never converts one to the other.

### nvram

The non-volatile configuration of a machine whose start-up options are in
battery-backed memory rather than keyboard links: the Master 128's CMOS RAM
(50 bytes) and the Integra-B's (128 bytes: the clock's 50 and 78 in the
board's private RAM). The memory itself has no meaning to Beebium; the
firmware's `*CONFIGURE` vocabulary gives its options names, and either form
may be used:

```json
"nvram": {
  "configure": { "boot": true, "drive": "hard", "file": 13, "mode": 7, "tv_position": 1, "tv_interlace": false },
  "bytes": { "46": 255 }
}
```

| Key | Type | Meaning |
|-----|------|---------|
| `configure` | object | Options by key in the model's vocabulary (`describe-preset-schema` lists them): a flag as `true`/`false`, a choice by its name, a number, or an array for an option of several numbers (the Master's `fs` and `ps`, `[network, station]`; the Integra-B's `lang`) and for `unplug`, the list of unplugged banks |
| `bytes` | object | Whole bytes by address, the address a string because JSON keys are, the value 0-255. Laid over `configure` |

Options and bytes left out keep the seed's values: the Welcome Guide's
configuration on the Master (`docs/master-128.md`), IBOS's after a Full
System Reset on the Integra-B. The configuration is applied at every start
of a transient machine, at the first start of a saved one, and by
`capture-screenshot`, so a preset's thumbnail shows the booted machine; once
a saved machine has kept its own `nvram/`, that wins
(`docs/machine-directory.md`). A byte that disagrees with a word it overlaps
is a warning. An unknown key, a value the option does not take, or an address
beyond the store stops the launch with a sentence naming what is accepted;
`station` is refused here, since `econet.station` owns it. On a model without
such memory the key is refused: "This model keeps no non-volatile
configuration."

The Master 128's vocabulary, `acorn-mos-3` (MOS 3.20 and 3.50), by key:
`fs` and `ps` (ANFS's file server and printer server, each `[network, station]`,
or a station alone, which keeps the network the seed gives; `resolve-preset`
writes the array),
`file`, `lang`, `unplug`, `mode` (0-7, or 128-135 for a shadow mode),
`tv_position` (-4 to 3, the lines the picture is moved up) and
`tv_interlace` (the two numbers of `*CONFIGURE TV`, whose 1 for the second is
`false` here), `fdrive`, `caps` (`lock`, `none`, `shift`), `dir`, `drive` (`hard`,
`floppy`), `delay`, `repeat`, `ignore` (a code, or `none`), `tube`, `baud`,
`print`, `loud`, `tube_location` (`internal`, `external`), `scroll`, `boot`,
`data`. The Integra-B's, `integra-b-ibos` (IBOS 1.20 and 1.26): `file`,
`dnfs` (`dfs`, `nfs`: FILE's D or N), `lang` (one bank, or two: without a
coprocessor and with one), `unplug`, `mode`, `tv_position`, `tv_interlace`, `fdrive`, `caps`,
`delay`, `repeat`, `ignore`, `tube`, `baud`, `printer`, `boot`, `data`,
`osmode`, `shx`, `alarm`. Each key's `*CONFIGURE` words, range, default and
the byte and bits it occupies are in `describe-preset-schema`; the design is
`docs/discussion/nonvolatile-configuration.md`.

These are the preset forms of `--configure`, `--nvram-byte`, and on these
models `--auto-boot` (`boot`) and `--screen-mode` (`mode`). `resolve-preset`
writes every option as a word with the defaults filled in, and under `bytes`
only the bytes that were given or that no word expresses.

### mos_image_uri

The MOS ROM, a name or path as for `--mos`. Default: the model's MOS
(`acorn-mos_1_20.rom` on a Model B). Model B+ variants take their own.

On the Master 128 the MOS chooses banks 9 to 15 too, because the MOS and those
banks are one 128K chip. A MOS named by a set's bare name (`acorn-mos_3_20.rom`
or `acorn-mos_3_50.rom`) brings that set's seven ROMs into every bank 9-15 the
preset does not name. A MOS given by a path, or by a name no set has (a
diagnostic ROM's MOS half, say), keeps the MOS 3.20 set's banks, as a real
board does when a foreign MOS half is fitted. The sets are in
`describe-preset-schema`'s `mos_rom_banks`; see [The MOS's banks](#the-moss-banks-master-128).

`describe-rom <rom>` names a MOS image, so a configurator can show "Acorn MOS
3.20" beside the file name. An image with no sideways header that the OS ROM
manifest knows (`OsRomManifest.hpp`, keyed by SHA-1: MOS 1.20, 2.0, 3.20 and
3.50) comes back with `recognised` true, `title` the manifest's name,
`version` and `copyright` empty, `kinds` `["os"]`, and every sideways-header
flag false, since an OS ROM has no header. The header is read first, so a
sideways ROM is never taken for an OS ROM; an image that is neither is
`recognised` false, as before.

## Storage

```json
"storage": {
  "fdc_socket": { "id": "acorn-1770" },
  "floppy_drives": [
    { "drive": 0, "image_uri": "discs/elite.ssd" },
    { "drive": 1, "image_uri": null }
  ],
  "cassette": { "image_uri": "tapes/elite.uef" }
}
```

| Key | Type | Meaning |
|-----|------|---------|
| `fdc_socket.id` | string | The disc controller in the socket: an id from `list-fdcs` (today `acorn-1770` or `acorn-8271`), or `none` for an empty socket. A DFS ROM in the sideways bank that needs the other controller (DFS 0.9x and 1.xx need `acorn-8271`, DFS 2.xx `acorn-1770`) is reported as a warning at that ROM's entry. Only models with a disc controller socket; a model with a built-in controller (the B+ family) ignores it with a warning. Default: empty socket |
| `floppy_drives[]` | array | `{ "drive": 0 or 1, "image_uri": path, URI or null }`. `null` leaves the drive empty. Default: both empty. The drives are the two a disc controller brings (#292): on a socketed model whose `fdc_socket` is `none` or absent there are none, and an image is ignored with the warning "ignored: this machine has no disc controller, so it has no drives" at `/storage/floppy_drives/<n>/image_uri` |
| `cassette.image_uri` | string or null | The tape in the cassette deck: a path relative to the preset, a `file://` URI, or a bare name, resolved as a floppy image is ([File references](#file-references)). `null` leaves the deck empty. Default: `null` |

Accepted image types are the floppy formats `list-disc-formats` lists, and for
the cassette UEF, CSW and WAV, judged by content. A preset's tape is inserted at
launch with the deck stopped at its start, unlike a tape given with `--tape`,
which plays. Which tape is configuration; how far it has wound is state, kept
in a saved machine's `machine.json`
([machine-directory.md](machine-directory.md)). The equivalent command-line
option is `--tape <filepath>`. See [cassette.md](cassette.md).

## Sideways ROM/RAM bank

The BBC Micro has 16 sideways slots (0-15) sharing the address range
&8000-&BFFF, one paged in at a time by a write to &FE30. A model wires some
or all of them to physical sockets, possibly with one socket answering at
several slots; the Model B's four sockets, for instance, each repeat across
four slot numbers. Each model's sockets, the slots each answers at, and what
each can hold are in the `sideways_bank` section of
[`describe-preset-schema`](#describe-preset-schema); the topologies themselves
are described in [sideways-slots.md](sideways-slots.md).

```json
"sideways_bank": {
  "slots": [
    { "slot": 14, "type": "rom", "image_uri": "acorn-dfs_2_26.rom" },
    { "slot": 13, "type": "empty" },
    { "slot": 4, "type": "ram", "image_uri": "my-rom-under-test.rom", "write_protected": true }
  ]
}
```

| Key | Type | Meaning |
|-----|------|---------|
| `slot` | integer 0-15 | Required. A slot the model has; addressing a socket at any of its slots addresses the socket |
| `type` | `rom`, `ram` or `empty` | Required |
| `image_uri` | string | Required for `rom`; for `ram`, an image pre-loaded into the RAM; not allowed for `empty`. A name or path, see [File references](#file-references) |
| `write_protected` | bool | `ram` only: engage the slot's write-protect switch at power-up, where its socket has one. The switch can also be toggled at runtime (`SidewaysService.SetSlotProtection`) |

Slots a preset does not name keep the model's defaults: the language ROM
(BBC BASIC) in the model's language slot, and on some models a DFS or an
expansion board's own ROM (the Integra-B's IBOS). A preset slot on the same
socket as a default replaces it. Slot priority follows the slot number (the
highest slot with a language entry wins at reset); a preset does not set it.

The equivalent command-line option is `--sideways slot=N:type=...:image=...[:write-protect]`.

### ROMs named by their library id

A `rom` entry's image may be a ROM library id
([library-manifest.md](library-manifest.md)): a bare name with no
extension, such as `bbc-basic_2`, that a ROM sidecar in the ROM directory
describes. A single ROM's id names its file (`bbc-basic_2.rom`). A ROM
set's id fits the whole set: part 1 in the bank the entry names and each
later part in the nearest free bank, the one below for preference and the
one above otherwise, so
`{"slot": 13, "type": "rom", "image_uri": "acornsoft-logo_1_0e"}` puts
`acornsoft-logo_1_0e.1.rom` in bank 13 and `acornsoft-logo_1_0e.2.rom` in
bank 12 when 12 is free, in 11 when 12 is taken and 11 is free, and in 14
when nothing below is free. Adjacency is Beebium's preference, not a need
of the ROMs, so a machine whose halves sit apart or the other way round,
fitted by file name, is not refused. Free is judged by socket: on a Model B
each of the four sockets answers on four banks, so a set at bank 13 also
takes 1, 5 and 9, and a later part never lands on its own set's socket;
sockets that cannot be empty (the Master's MOS banks 9 to 15, the B+'s MOS
and BASIC) never count; a cartridge the preset places counts as a socket,
since the set is fitted after the preset's extensions are merged. A set
that runs out of banks is refused: "Logo 1.0e, fitted from sideways bank
11, has no free sideways bank left for its part 2." `--sideways
slot=13:type=rom:image=acornsoft-logo_1_0e` does the same. `resolve-preset`
writes each part's bank with its file name. Any other name is looked for as
a file, as above.

`mos_image_uri` (and `--mos`) takes a MOS's library id the same way:
`acorn-mos_3_50` names `acorn-mos_3_50.rom`, and on the Master its banks 9 to
15 follow as they do for the file name. An id whose sidecar is not a MOS's
(its `requires.socket` is not `mos`) is an error. `resolve-preset` writes the
file name, and `describe-rom` takes an id too, titling a MOS by its sidecar.

### Banks a cartridge provides (Master 128)

On the Master, banks 0 and 1 are the rear cartridge slot's and banks 2 and 3
the front's. Such a bank has no socket until a cartridge is fitted: the
schema's socket for it carries `provided_by_point` (`cartridge-rear`,
`cartridge-front`) and only the `empty` capability, and the cartridge's
manifest says what it brings (`provides_sideways`: `banks`, and
`bank_capabilities`, for the Acorn ROM Cartridge `rom` and `empty`). With an
extension placed at the point, the bank's entry is an ordinary one: a `rom`
entry is the ROM in that socket of the cartridge, the slot's even bank in its
first socket and the odd bank in its second; a bank with no entry is an empty
socket. `resolve-preset` writes these entries as given, with no marker.
Without a cartridge at the point, an entry other than `empty` for its banks is
refused, with a sentence naming the bank and the slot to fit a cartridge at.

### The MOS's banks (Master 128)

On the Master, banks 9 to 15 are the MegaROM, the 1 Mbit chip in IC24 whose
other half is the MOS; they are not sockets, so
a bank the preset does not name follows the MOS (see
[mos_image_uri](#mos_image_uri)). `resolve-preset` writes such a bank with
one more key, `"source": "mos"`:

```json
{ "slot": 9, "type": "rom", "image_uri": "acorn-dfs_2_24.rom", "source": "mos" }
```

| Key | Type | Meaning |
|-----|------|---------|
| `source` | `"mos"` | Optional. The bank is the MOS ROM's: when the preset loads it is filled from the MOS in force, and its `image_uri` (what the machine had when the document was written) is not used. Only `"mos"` is defined, and only on banks 9-15 of the Master; anywhere else it is an error |

So a client that writes a resolved document back whole, having changed only
`mos_image_uri`, gets the new MOS's banks. An entry without the marker is the
preset's own and is honoured under any MOS, except that naming a bank 9-15
with a ROM from another MOS's set is an error: that machine does not boot,
and the message names the bank, its image and the set it belongs to, and
says to drop the entry or change the MOS. `--sideways` on banks 9-15 is
unchanged: it names the bank.

## Econet

```json
"econet": {
  "station": 80,
  "transport": { "name": "aun", "parameters": { "port": 0, "discovery": "off" } }
}
```

| Key | Type | Meaning |
|-----|------|---------|
| `station` | integer 1-254, or `"auto"` / `"auto:lo-hi"` | Required when `econet` is present. A number fits Econet with that station number. `auto` picks a free number in the range (default 1-253) at each launch, as `--station auto` does ([cli.md](cli.md#econet)) |
| `transport` | object or null | The network the Econet socket is connected to: `{ "name": <transport extension>, "parameters": {...} }`. Absent or null: Econet fitted with no network |

The transports are extensions of kind `econet-transport` (`aun`, `piconet`):
`describe-preset-schema` lists them and `describe-extension <name>` gives their
parameters. `parameters` follows the same rules as an extension's
[`config`](#extensions). The keys `econet.piconet` and `econet.aun_port`,
from an older format, are rejected with a message giving the new form.

## Extensions

```json
"extensions": [
  { "name": "acorn-scsi" },
  { "name": "scsi-hard-disc", "config": { "id": "boot", "image": "l3fs-v1_26c.dat", "scsi-id": 0 } },
  { "name": "host-serial", "config": { "mode": "device", "path": "/dev/ttyUSB0", "baud": 9600 } }
]
```

Each entry is one extension instance: `name` is the extension's canonical
name (`list-extensions`), and `config` its parameters. The parameters, their
types and defaults are the extension's manifest's, given by
`describe-extension <name>` (`--json` for every property: label, bounds,
choices, a path's `access` (`"read"`, or `"write"` for a path the extension
creates or replaces) and the attachment properties below; the manifest format is in
[peripheral-extension-framework.md](peripheral-extension-framework.md#extension-manifest)). Values may be JSON strings, integers, booleans,
or for a repeatable (`is_list`) parameter an array. An item of a list
parameter that declares `fields` (the AUN transport's `map` and `subnet`) may
be an object of those fields, `{"station": 254, "host": "10.0.0.5", "port":
32768}`, or its string form, `"254@10.0.0.5@32768"`, given by the parameter's
`item_format`; the extension receives the string form either way. `id`,
`label` and `at` are framework keys every extension accepts. `at` places an
instance of an extension that attaches to one of several points (its
manifest's `attaches_to_one_of`; see [Attachment](#attachment)). `id` names the instance; one not
given an `id` takes its extension's name, or `name-1`, `name-2`, ... when
that is taken (never an `id` given explicitly), so the same preset always
names its instances the same way, and `resolve-preset` writes the ids out.

A preset's extension config is checked exactly as the equivalent command-line
flag is (`normalise_extension_config`): an unknown extension, an unknown
parameter, a missing required parameter, a value of the wrong type, outside
the parameter's `min`/`max` or not among its `choices`, or two parameters the
manifest says exclude each other (`excludes`, or two members of one of its
`groups` of alternatives, e.g. the RTC's `time` and `offset`) stops the launch with `CONFIG` (78), and the manifest's defaults are filled in for the
parameters left out. An empty value (`""`, or `[]` for a list) is the same as
leaving the parameter out, so the default applies. A single value for a list
parameter is a one-element list. Each item of a list parameter with `fields`
is checked field by field, an object for unknown fields too; a field must not
contain the separator that ends it in the item's string form. A bad field of an
object item is located at the field
(`/extensions/<index>/config/<key>/<item>/<field>`); a malformed or bad string
item is located at the item (`/extensions/<index>/config/<key>/<item>`), since
a string has no field to point into. An Econet transport's are under
`/econet/transport/parameters/` instead. `resolve-preset` writes each item in
the form the preset gave it. A `filepath` or `dirpath` parameter is resolved as in
[File references](#file-references).

### Attachment

An extension attaches to the points named in its manifest's `attaches_to`: a
connector of the machine (`1mhz-bus`, `user-port`, `printer-port`,
`analogue-port`, `tube`, `serial-port`, and on the Master 128 `internal-tube`), or
a point another extension provides (a SCSI host adapter provides `scsi`).
An extension whose manifest has `attaches_to_one_of` attaches, besides, to
exactly one of those points: the one its instance's `at` names, or the first
when it names none. A coprocessor's alternatives are `tube` and
`internal-tube`, so on a Master 128

```json
"extensions": [ { "name": "acorn-65c102-coprocessor", "config": { "at": "internal-tube" } } ]
```

fits the 65C102 on the internal Tube (the command line's
`--tube-65c102 at=internal-tube`), and without `at` it goes on the external
Tube, as on every other model. `at` naming a point that is not among the
alternatives stops the launch with `CONFIG` (78), at `/extensions/<index>/config/at`;
naming one the machine does not have (`internal-tube` on a Model B) stops it as
any missing point does. Beebium serves one coprocessor at a time, so a Master
128 refuses a coprocessor on each Tube.
Before anything is loaded, the launch works out where each instance would
attach (`check_attachments`, the same rules the extension registry applies
when it builds the machine) and stops with `CONFIG` (78) if:

- a point it attaches to is neither on the machine nor provided by another
  instance (the message names the extensions that would provide it);
- a point would hold more than its maximum occupancy: one on the serial port,
  user port and Tube, seven on each SCSI bus, no limit on the 1 MHz bus
  (`list-attachment-points`; `describe-preset-schema` gives the same bounds);
- a parameter the manifest declares `provider_of` a point names no instance
  providing it. The value is the provider's framework `id`, so a preset that
  chooses between two adapters gives each one an `id`. With no value, the
  extension attaches to the last instance providing the point;
- a parameter the manifest declares `unique` has the same value as another
  instance of the extension on the same attachment (with `unique_with`, the
  same values of it and of the keys listed there, taken together).

These properties are general manifest parameter properties, shown by
`describe-extension`. SCSI discs use them: `scsi-hard-disc`'s `adapter-id` is
`provider_of` `scsi` and its `scsi-id` is `unique` with its `lun`, so two discs
may share a SCSI ID and logical unit only on different adapters.

A manifest says what a `filepath` parameter names
([peripheral-extension-framework.md](peripheral-extension-framework.md)).
`media` (`scsi-hard-disc`'s `image`, `"hard-disc"`): a medium, searched for by
bare name and copied into each machine's directory, never opened itself
([deployment.md](deployment.md#bundled-discs-and-machine-directories)).
`bundled` (a coprocessor's `rom`, `"rom"`): one of the ROMs that extension
itself ships in its `roms/` directory. The manifest decides which bare names
may be given, and a name it does not ship is an error (write `./name` for a
file of your own); the search of [File references](#file-references) decides
where the file comes from, so a ROM of that name beside the preset or in the
per-user `roms/` is used in place of the plugin's. `describe-preset-schema`
lists the bundled ROMs, each with the `display_name` its manifest `roms` entry
gives. No disc images ship with Beebium apart from those a preset carries.

A parameter may declare `choices_from` `"serial-ports"` (`host-serial`'s
`path`, Piconet's `device_path`): a UI may offer the host's serial ports,
which `list-serial-ports` lists, and the value stays free text.

A parameter may declare `default_from` `"aun-map-file"` (AUN's `map-file`):
the value used when none is given is the map file shared by every Beebium
instance on the computer the server runs on (`BEEBIUM_AUN_MAP_FILEPATH` when
set, else the per-user `aun-map.json`). Its `default` stays empty, so a
preset that does not name a map file records nothing; the catalogue's
`effective_default` gives the path, for a UI to show as the value in force.
For a parameter without `default_from`, `effective_default` is its `default`.

A SCSI hard disc, then, is two entries: the adapter and the disc.

```json
"extensions": [
  { "name": "acorn-scsi" },
  { "name": "scsi-hard-disc", "config": { "image": "l3fs-v1_26c.dat", "scsi-id": 0 } }
]
```

ADFS's drives 0 to 3 are the logical units of the disc at SCSI ID 0 (its
`*MOUNT 1` reaches logical unit 1 of target 0, never target 1), so a second
drive is a second disc at the same SCSI ID with `lun` 1:

```json
"extensions": [
  { "name": "acorn-scsi" },
  { "name": "scsi-hard-disc", "config": { "image": "boot.dat", "scsi-id": 0 } },
  { "name": "scsi-hard-disc", "config": { "image": "data.dat", "scsi-id": 0, "lun": 1 } }
]
```

Two instances of one extension are told apart by their parameters. A Music
5000 with its Music 3000 expander is the `hybrid-music-5000` extension twice,
the second with `unit` `music-3000`:

```json
"extensions": [
  { "name": "hybrid-music-5000" },
  { "name": "hybrid-music-5000", "config": { "unit": "music-3000" } }
]
```

## Library

A directory or archive preset may carry a library of its own: a `library/`
directory beside `preset.json`, holding items in exactly the built-in
library's form (`<id>.<ext>` beside its sidecar `<id>.json`, any kind; see
[library-manifest.md](library-manifest.md)). A machine made from the preset
gets a copy of it in its directory, lists its items first, and borrows from
it as it borrows from the built-in library. The preset's
`storage.floppy_drives[].image_uri`, `storage.cassette.image_uri`,
`mos_image_uri` and `sideways_bank` entries may name one of its items by its
bare id; a preset that names a built-in library id is still refused. An item
with a built-in item's id takes that item's place, with a note at load.

```json
"library": { "hide_builtin": ["floppy-disc", "tape"] }
```

| Key | Type | Meaning |
|-----|------|---------|
| `hide_builtin` | array of strings | The built-in library's kinds (`floppy-disc`, `tape`, `rom`) a machine made from the preset does not list: it offers only the preset's own items of those kinds. Written once each, in that order. Default: `[]`, nothing hidden |

`create-preset --library <dirpath>` carries the items in `<dirpath>` (each
checked as the server reads one) as the preset's `library/`, in place of any
the `--from` preset has; `--hide-builtin-library <kinds>`, a comma-separated
list, sets `hide_builtin` (on `start` too). A preset made `--from` a saved
machine carries the machine's library, without its working copies.

## Which models accept what

All models accept the machine settings, the sideways bank, Econet, the
floppy drives and the cassette. What differs:

| | Model B and board variants | Model B+ family | Master 128 |
|-|---------------------------|-----------------|------------|
| `startup` (keyboard links) | Yes, except the Integra-B, whose IBOS ignores the links | Yes | No: its start-up options are in CMOS; a preset's `startup` stops the launch |
| `nvram` (non-volatile configuration) | The Integra-B only: 128 bytes, `integra-b-ibos` | No | Yes: 50 bytes, `acorn-mos-3` |
| `storage.fdc_socket` | Yes: socketed controller | Ignored: built-in WD1770 | Ignored: built-in WD1770 |
| Default DFS ROM | No | Yes | DFS 2.24 and ADFS 1.50 among the MOS ROM's banks 9-15 |
| Sideways slots and types | Per board (see `describe-preset-schema`) | Per model | Banks 4-7 RAM (LK18/LK19 East: ROM), 8 a ROM socket, 9-15 the MOS ROM's; 0-3 a cartridge's only |
| Attachment points | `1mhz-bus`, `user-port`, `printer-port`, `analogue-port`, `tube`, `serial-port` | The same | The same, and `internal-tube`, `cartridge-rear`, `cartridge-front`, `modem-connector` |

The built-in `acorn-rom-cartridge` extension is a Master 128 cartridge of two
16K ROM sockets, placed at `cartridge-rear` or `cartridge-front`. It has no
image parameters: it provides the slot's two banks (see
[Banks a cartridge provides](#banks-a-cartridge-provides-master-128)), and the ROMs in its
sockets are those banks' `sideways_bank` entries:

```json
"sideways_bank": { "slots": [ { "slot": 2, "type": "rom", "image_uri": "bbc-basic_2.rom" } ] },
"extensions": [ { "name": "acorn-rom-cartridge", "config": { "at": "cartridge-front" } } ]
```

`describe-preset-schema` is the authoritative per-model answer, since it is
generated from the model's own definition.

## Command line over preset

A command-line option given with `--preset` overrides the preset. The rule in
every case is that the command line wins for what it names, and the preset
keeps the rest:

| Setting | Rule |
|---------|------|
| `--machine-description`, `--speed`, `--mos`, `--fdc`, `--station`, `--hide-builtin-library` | Replaces the preset's value |
| `--floppy d:...` | Replaces the preset's image for that drive |
| `--tape` | Replaces the preset's `storage.cassette` tape |
| `--sideways slot=N...` | Replaces the preset's entry for that slot |
| `--screen-mode`, `--auto-boot`, `--links` | Per key within one form; an option of the other form replaces the preset's startup entirely (`--links` drops the preset's `screen_mode` and `auto_boot`, and the reverse) |
| `--configure`, `--nvram-byte`, and `--auto-boot` and `--screen-mode` on a model with non-volatile configuration | Per option and per byte: the command line's words lay over the preset's words and bytes, then its bytes over those |
| `--aun`, `--piconet` (a transport) | The machine has one Econet socket, so a command-line transport stands in for the preset's: of the same name it merges over the preset's per typed key, of a different name it replaces it |
| any other `--<extension>` | Overrides the preset instance of the same extension whose `id` it gives, per typed key; otherwise it is added alongside the preset's |

"Per typed key" means only the parameters actually written on the command line
override; parameters the command line fills from manifest defaults do not
(#166). The details and examples are in [cli.md](cli.md#presets).

## Diagnostics

A preset that cannot be read, or whose JSON is invalid, stops a launch with
`NOINPUT` (66). One whose content is invalid stops it with `CONFIG` (78) and a
message naming each problem: every one the preset holds, not just the first, so
a speed that is not a number, a screen mode out of range and an Econet station
out of range are three errors reported together. Among them are every
[attachment](#attachment) problem and every error an extension's own
configuration check finds. Problems
that do not stop a launch are warnings: an unknown top-level key, the older
top-level `auto_boot`, an extension check's warnings (for what the launch may
still accept), and (from
`resolve-preset`) a ROM, floppy, tape or hard-disc image that cannot be found.

An extension's plugin may check its own configuration once the preset's
instances are normalised and their attachments are sound, for what its
manifest cannot say. The Acorn real-time clock refuses a start its `layout`
cannot hold: a `time` ("The clock cannot start in 2001: the Acorn original
(4-bit year in R1) register layout holds 1981-1996."), at `/config/time`; an
`offset` that would start it outside those years, at `/config/offset`; or, with
neither, the host's clock, at the entry. An offset or host time is judged by the
host clock when the check runs, so a preset that resolves cleanly today may not
in a later year. To ask, `start` and `resolve-preset` load the plugin library
of each configured extension (built-ins have no check), so a plugin that cannot
be loaded is an error at its entry here too, where before only the launch found
it.

`resolve-preset` locates each problem by a JSON pointer: an extension's
attachment problems at its entry (`/extensions/2`), or at the parameter at
fault (`/extensions/2/config/scsi-id`, `/extensions/1/config/adapter-id`); a
problem with the Econet transport under `/econet/transport`, at a parameter
under `/econet/transport/parameters/`. When two
instances clash, the later one is reported.

## resolve-preset

```bash
beebium-model-b resolve-preset <id|filepath> [--json]
```

Loads a preset through the same steps as `start --preset`, without building a
machine (it loads the configured extensions' plugin libraries, to ask their
configuration checks, but creates no extension), and prints the machine it describes as a preset document in which
every key is present but `base`, which says nothing of the machine:

- `description`, `release_date`, `machine_description`, `thumbnail_capture_delay_seconds`: the value or `null`
- `speed`: the value, `1.0` by default, `"unlimited"` for unlimited
- `startup`: `{ "links": n }`, or `{ "screen_mode": m, "auto_boot": b }` with the defaults filled in
- `nvram`: `null` on a model without it, else `configure` with every option of the vocabulary, the seed's values filled in, and `bytes` with only the bytes that were given or that no word expresses
- `mos_image_uri`: the model's MOS by default
- `storage.fdc_socket`: `{ "id": ... }` (`"none"` for an empty socket), or `null` on a model with a built-in controller; `storage.floppy_drives`: both drives a controller brings, `image_uri` a `file://` URI or `null` (written even for an empty socket, where an image would be ignored); `storage.cassette`: `{ "image_uri": ... }`, a `file://` URI or `null`
- `sideways_bank.slots`: in slot order, including the model's default ROMs as explicit slots; a `ram` slot always has `image_uri` (or `null`) and `write_protected`; on the Master a bank 9-15 filled from the MOS's set has `"source": "mos"`
- `econet`: `null`, or `{ "station": ..., "transport": null | {...} }`
- each extension and the transport: every manifest parameter, typed (integers as numbers, booleans as `true`/`false`, the rest strings, lists as arrays, `""` or `[]` where there is no value), and each extension with its `attaches_to`

Without `--json` the document goes to stdout and diagnostics to stderr. With
`--json` stdout is one object:

```json
{
  "preset": { ... } ,
  "diagnostics": [
    { "severity": "warning", "path": "/colour", "location": "colour", "message": "unknown key 'colour' is ignored" },
    { "severity": "error", "path": "/extensions/1", "location": "Host Serial", "message": "preset extension 'host-serial': parameter 'baud' must be an integer, got 'fast'" }
  ]
}
```

`path` is a JSON pointer to the key at fault: `/econet/station`,
`/startup/links`, `/speed`, `/sideways_bank/slots/1/slot` (a slot's own
shape), `/sideways_bank/slots/1` (a slot the model's sockets refuse, or the
later of two that conflict), `/sideways_bank` (the bank as a whole),
`/storage/fdc_socket/id`, `/storage/cassette/image_uri` (a tape that cannot be
found, a warning, as a missing floppy is), `/model`, an extension's entry or
parameter. It is
`""` only when the file itself cannot be found or read.

`location` says where that is as a user calls it, in the schema's words, so a
front-end shows it as given: the extension or Econet transport the path is in,
by its manifest `display_name` (`Host Serial`); a floppy drive by its schema
`label` (`Floppy drive 1`) and the cassette as `Cassette`; a sideways slot by its slot number, not its index
in the array (`Sideways slot 4`); otherwise the top-level key's section `label`
(`Econet`, `Keyboard links`), or the key itself when the preset has no such
key (`colour`). It is `""` when `path` is. The exit status is 0
with no errors, 78 when the preset does not describe a valid machine for this
model, and 66 when it cannot be found or read as a JSON object. When the
preset cannot be loaded at all (66, or a 78 from its shape, such as a station
out of range) `preset` is `null`; each error's path still says where. A preset
whose shape is wrong in several places has one diagnostic for each, wherever
they are in the file; the checks that need a loaded preset (its model, the
extensions' configurations, the sideways topology) report once the shape is
sound.

The document is itself a preset: saving it (with `create-preset --from`, or by
writing it to a file) and resolving it again gives the same document. A test
holds every shipped preset to that.

## describe-preset-schema

```bash
beebium-model-b describe-preset-schema
```

Prints JSON describing what a preset for this model may contain, for building
a configuration UI before a machine is launched:

```json
{
  "schema_version": 2,
  "model": { "id": "model-b", "name": "BBC Model B", "description": "..." },
  "sections": [ { "type": "speed", ... }, ... ]
}
```

There is one section per preset key, its `type` being the key and its `label` what a user calls it (`Speed`, `Keyboard links`, `MOS ROM`, `Storage`, `Sideways ROM / RAM`, `Econet`, `Extensions`), the same words a `resolve-preset` diagnostic's `location` uses:

| `type` | Contents |
|--------|----------|
| `speed` | `default`, and the `unlimited` keyword |
| `startup` | `screen_mode` and `links` with `min`, `max` and `default`, `auto_boot` with `default`, and `links.excludes`. `links` also lays out the byte: `link_made_when` (`clear`), `screen_mode_bits` (least significant first), `auto_boot_bit` with `auto_boot_true_when` (`clear`), and `bits`, one per bit from 7 down, each with `bit`, `link` (`Link 1` to `Link 8`), `label` and a one-sentence `description` |
| `mos_image_uri` | `default`: the model's MOS |
| `nvram` | On a model with non-volatile configuration: `label` ("Configuration"), `size`, `vocabulary` (`acorn-mos-3`, `integra-b-ibos`), `options` (each with `key`, `label`, `kind`: `flag`, `choice`, `number`, `numbers` or `banks`; `configure`, its `*CONFIGURE` words; `default` from the seed; `occupies`, the bytes and bits; `ranges` or `numbers` and `choices` as the kind needs, a `choice` option's each with a `label` a user reads; `values` on a `number` option whose every value has a name, as `{"value": 1, "label": "75 baud"}`, all of them in order, for a client to offer as a pop-up while the preset still holds the number; `refers_to` on a `number` or `numbers` option whose numbers are of something the machine has, today always `"sideways_slot"` (`file` and `lang`), for a client to offer the slots by what is in them rather than know which keys are slots; `one_for_all` for an option one number fills; `separator` on a `numbers` option whose numbers `*CONFIGURE` takes with something other than a comma between them (`"."` for `fs` and `ps`, `FS 3.200`), which is for showing them, the value being an array all the same; `preset_key` where another key owns it, as `econet.station` owns `station`; and a one-sentence `description`), `undefined_bytes` (ranges with a label: "Edit", "Sideways ROMs 0 to 15, one byte each", "User") and a `description` |
| `storage` | `builtin` hardware; `fdc_socket.options` (socketed models: `none` and each controller); `floppy_drives`, the two drives a disc controller brings (on a socketed model, only once one is fitted), each with `drive`, `label` (`Floppy drive 0`), its geometry and image types; `cassette`, on every model: `{"has_cassette": true, "label": "Cassette", "image_types": ["uef", "csw", "wav"]}`. Every model has the interface; on one without it, a preset's tape would be ignored with the warning "ignored: this model has no cassette interface" at `/storage/cassette/image_uri` |
| `sideways_bank` | `sockets` (label, `slots`, `capabilities`, `runtime_configurable`, and for a socket an extension brings `provided_by_point`, the attachment point it is placed at, such as the Master's `cartridge-rear`, whose own `capabilities` are only `empty`), `has_aliasing`, and `default_roms` (`slot`, `image`, `role`: `language`, `filing` or `board`); on the Master also `mos_rom_banks`: `slots` (9-15), `source` (`"mos"`, the marker), `default_mos`, `sets` (each `mos`, the MOS half's bare name, and its seven `banks`, `slot` and `image`) and a `description`, so a client can label those rows as the MOS's |
| `econet` | `station`: `min`, `max`, `auto`, `auto_default_range`; `transports`: the transport extensions' names |
| `library` | `hide_builtin`: `kinds`, the kinds it may name (`floppy-disc`, `tape`, `rom`), and `default` (`[]`), with a `description` |
| `extensions` | `attachment_points`: each point on this model (its own connectors, then points an extension provides) with `display_name`, `description`, `min_occupancy`, `max_occupancy` (`null` for no fixed bound; for a provided point, per provider), `provided_by` (`null` or the providing extensions) and `extensions` (the names of those that attach to it). `catalogue`: every extension that can attach to one of those points, and on a model with Econet every transport, each exactly as `describe-extension <name> --json` gives it (`name`, `display_name`, `short_name`, `keywords`, `description`, `cli_name`, `kind`, `source`, `attaches_to`, `provides`, `parameters`, `roms`). `bundled_images`: by kind, the bundled images a `bundled` parameter may name, each with `image`, `display_name`, `size_bytes` and `extension` (the extension it belongs to, or `null` for any), e.g. `{"hard-disc": [{"image": "l3fs-v1_26c.dat", "display_name": "Acorn Level 3 File Server 1.26", "size_bytes": 10002432, "extension": null}], "rom": [{"image": "acorn-tube-6502_1_10.rom", "display_name": "Acorn 6502 Tube ROM 1.10", "size_bytes": 4096, "extension": "acorn-65c02-coprocessor"}, ...]}`. `bundled_image_kinds`: each kind with its `display_name`, what a user calls one, a noun to fit a sentence or, with an "s", a heading: `[{"kind": "hard-disc", "display_name": "hard disc"}, {"kind": "rom", "display_name": "ROM"}]`; every kind a parameter's `bundled` names is among them |

So one call gives a front-end everything it shows about extensions: what each
one is called and does, in a sentence a user understands, and what it takes.
A bundled parameter's `default` is a bare name, so the image it names, and its
`display_name`, are in `bundled_images` (a coprocessor's `rom` defaults to the
ROM it ships). The controller and image-format catalogues come from
`list-fdcs` and `list-disc-formats`.

## Facets

A preset catalogue filters presets by facets, and the server owns them, so a
client filters without reading preset content. Every `list-presets --json` row
(with `--all-models` too) carries `facets`, an object keyed by facet key: a
string for an exclusive facet, an array of strings for a set facet.

```json
{"model": "Model B", "coprocessor": "65C02", "disc_controller": "1770", "network": "AUN",
 "storage": ["Floppy", "Hard disc", "Cassette"], "peripherals": ["Real-time clock", "SCSI adapter"]}
```

`describe-facets` gives the facets in display order, each with its `key`,
`label` and `kind`, one JSON line each under `--json` or `--format jsonl`
(and a table or TSV under the other formats). Clients take the values from the
rows.

| `key` | `label` | `kind` | Value |
|-------|---------|--------|-------|
| `model` | Model | exclusive | The model's family: `Model B` (the Model B and every board fitted to it), `Model B+` (64K and 128K), `Master 128` |
| `coprocessor` | Coprocessor | exclusive | The fitted extension that attaches to a Tube (`tube` or `internal-tube`), by its manifest's `short_name` (`65C02`, `65C102`), else `None` |
| `disc_controller` | Disc controller | exclusive | The model's built-in controller, else the one in the preset's FDC socket, by its short name (`1770`, `8271`), else `None` |
| `network` | Network | exclusive | The Econet transport, by its manifest's name (`AUN`, `Piconet`), else `None` |
| `storage` | Storage | set | `Floppy` when there is a disc controller; the medium each fitted extension whose manifest has a `storage` gives (`Hard disc`, from `scsi-hard-disc`); `Cassette` when the model has a cassette interface (every model today) |
| `peripherals` | Peripherals | set | Every other fitted extension by its manifest's `short_name` (`Music 5000`, `Serial (IP232)`, `Real-time clock`, `SCSI adapter`), in preset order: not a coprocessor, an Econet transport or a storage medium, which the other facets own |

The facets are derived from the preset as loaded (the loader `resolve-preset`
uses), the model's entry in the server's model list and the extensions'
manifests, never from the preset's text. A preset naming no model takes the
listing executable's. The model's family, its built-in controller and its
cassette interface are on that entry, so one executable derives every model's
facets; `describe-preset-schema`'s `storage.builtin` reads the same entry, and
the build checks it against each model's hardware. A manifest's `short_name`
is the extension's name in the facets; one without a `short_name` is named by
its `display_name`. An extension this install does not have is listed among
the peripherals by its name.

Each row also carries `keywords`, after `facets`: the words a search finds the
preset by that its facet values do not spell ("6502" for a 65C02 or 65C102
coprocessor, "BBC" and "Micro" for every model). They are declared beside each
facet's source (the model's entry in the model list, the disc controller
registry, and an extension manifest's `keywords`) and gathered in facet order,
each source's in the order it declares them, each word once. The L3 file server
gives `["BBC", "Micro", "Acorn", "6502", "Second Processor", "WD1770",
"Western Digital", "Econet", "Ethernet", "Winchester"]`.

## Base presets

Every `list-presets --json` row (with `--all-models` too) carries `base`, `true`
or `false`: the preset's own `base` key. The TSV form has it as its last column
and the pretty form marks such a preset `[base]`. A client groups and sorts its
preset list by it, and works none of it out from a preset's content or name
([client-specification.md](client-specification.md), section 5.1).

The built-in base presets are `model-b`, `model-b-plus`, `model-b-plus-128k`,
`master-128`, `model-b-romram-disc`, `model-b-atpl-sidewise-disc`,
`model-b-watford-rom-ram-128k` and `model-b-integra-b-disc`, one for each model.
`create-preset --base` marks a preset. The mark stays with that preset:
`export-preset` and `import-preset` keep it, but nothing made from the preset
has it. `create-preset --from` does not copy it, a saved machine's document
never has it, and `resolve-preset` leaves it out, so neither has a preset a
client writes from a resolved document.

## Not in a preset

Server plumbing is launch state, not machine description, and is only on the
command line: `--port`, `--wait`, `--advertise`, `--allow-shutdown`,
`--machine-uuid`, `--machine-ordinal`, `--provenance-*`, `--rom-dir` and
`--extension-dir`.

Some machine options have no preset form yet: `--write-protect <group>` and
`--hide <group>` (the board-wide protection switches), `--motherboard-link`
(the B+ S13 link) and the Integra-B's `--integra-rtc`. `--language-rom` has no
key of its own; `create-preset --language-rom` records it as the model's
language slot in `sideways_bank`.
