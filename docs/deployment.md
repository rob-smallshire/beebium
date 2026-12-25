# Beebium Deployment and Resource Discovery

This document describes how the Beebium server executable is deployed, how they locate ROMs, presets, extensions, bundled discs and blank disc and tape templates at runtime, and where they keep per-user state.

> For embedding the servers and their native dependencies inside the macOS `.app` bundle (and the path to a distributable, notarized build), see [macOS App Packaging](macos-app-packaging.md).

## One Executable

Every machine model runs in one executable, `beebium-server`: a multi-call
binary holding all eight machines. Each model also has a name of its own beside
it, `beebium-<model>`, by which it is run as before:

| Model | Name | First argument to `beebium-server` |
|-------|------|------------------------------------|
| BBC Model B | `beebium-model-b` | `model-b` |
| BBC Model B+ 64K | `beebium-model-b-plus` | `model-b-plus` |
| BBC Model B+ 128K | `beebium-model-b-plus-128k` | `model-b-plus-128k` |
| Model B with ROM/RAM board | `beebium-model-b-romram` | `model-b-romram` |
| Model B with ATPL Sidewise | `beebium-model-b-atpl-sidewise` | `model-b-atpl-sidewise` |
| Model B with Watford ROM/RAM | `beebium-model-b-watford-rom-ram` | `model-b-watford-rom-ram` |
| Model B with Integra-B | `beebium-model-b-integra-b` | `model-b-integra-b` |
| BBC Master 128 | `beebium-master-128` | `master-128` |

The executable decides which model to run from the name it was invoked by, the
last component of `argv[0]` (less `.exe`, in any case, on Windows):

- Invoked as `beebium-<model>` it runs that model with its command line
  unchanged, so `beebium-master-128 start --preset master-128` behaves exactly as
  it did when each model was an executable of its own.
- Invoked by any other name, `beebium-server` among them, its first argument
  names the model: `beebium-server master-128 start --preset master-128`. The
  model then sees the command line it would see invoked by its own name:
  `argv[0]` with its last component renamed `beebium-master-128`, and the
  arguments after the model.
- `beebium-server --help` lists the models, and `beebium-server --version`
  prints the version and which build it is, as `beebium-server 0.29.0
  (d0f1d9bf, 2026-12-05)` (see
  [versioning-and-compatibility.md](versioning-and-compatibility.md#build-identity));
  both exit 0. No model, or one there is not, is a usage
  error (exit code 64) that lists the models.

On Linux and macOS each name is a relative symbolic link in the same directory
(`beebium-model-b -> beebium-server`), in the build tree and in an installed
one, so a tree copied with its links, as the macOS app's embed phase copies
`bin/`, keeps them working. On Windows each name is an executable of its own
that runs `beebium-server.exe` with its command line unchanged. A Python wheel
cannot carry links, so it ships `beebium-server` alone and runs a model by the
first argument.

Whatever name it was invoked by, the executable finds its extensions, ROMs and
presets beside its own on-disk location, from the operating system
(`/proc/self/exe`, `_NSGetExecutablePath`, `GetModuleFileName`), so a link
anywhere, `/usr/bin` among them, finds the tree it points into.
`SystemInfo.executable_path` reports the name it was invoked by instead, so a
client can say which model's binary it talks to: `argv[0]` made absolute when
it holds a directory, else the first match for it on `PATH`, else the
executable's own path, which is also what `beebium-server <model>` reports.

## ROM Files

Beebium requires ROM files to operate. The ROM images live in the repository's
`roms/` directory; the build copies the ones the shipped machines and presets
need into `build/roms/`, and `cmake --install` installs every `.rom` from
`roms/` into `share/beebium/roms/`. Tube coprocessor firmware is not in the ROM
directory: it ships inside each coprocessor plugin's `roms/` directory.

### ROM Naming Convention

ROMs use the format `<supplier>-<product>_<version>.rom`:

| Filename | Description | Size |
|----------|-------------|------|
| `acorn-mos_1_20.rom` | MOS 1.20 for BBC Model B | 16 KB |
| `acorn-mos_2_0.rom` | MOS 2.0 for BBC Model B+ | 16 KB |
| `bbc-basic_2.rom` | BBC BASIC II | 16 KB |
| `acorn-dfs_2_26.rom` | DFS 2.26 (1770) | 16 KB |
| `acorn-dfs_0_90.rom` | Acorn DFS 0.90 (8271) | 8 KB |
| `acorn-dfs_0_98.rom` | Acorn DFS 0.98 (8271) | 8 KB |
| `acorn-dnfs_3_02.rom` | Acorn DFS 1.22 + NFS 3.62 (8271) | 16 KB |
| `acorn-mos_3_20.rom` | MOS 3.20 for BBC Master 128 (the MOS half of the 128K ROM) | 16 KB |
| `acorn-dfs_2_24.rom` | DFS 2.24, Master MOS 3.20 bank 9 | 16 KB |
| `acornsoft-viewsheet_b1_0.rom` | ViewSheet B1.0, Master MOS 3.20 bank 10 | 16 KB |
| `acorn-edit_1_00.rom` | Edit 1.00, Master MOS 3.20 bank 11 | 16 KB |
| `bbc-basic_4.rom` | BBC BASIC IV, Master MOS 3.20 bank 12 | 16 KB |
| `acorn-adfs_1_50.rom` | ADFS 1.50, Master MOS 3.20 bank 13 | 16 KB |
| `acornsoft-view_b3_0.rom` | View B3.0, Master MOS 3.20 bank 14 | 16 KB |
| `acorn-terminal_1_20_mos_3_20.rom` | Terminal 1.20 with MOS 3.20's overflow code, bank 15 | 16 KB |
| `acorn-mos_3_50.rom` | MOS 3.50 for BBC Master 128 (the MOS half of the 128K ROM) | 16 KB |
| `acorn-dfs_2_45.rom` | DFS 2.45, Master MOS 3.50 bank 9 | 16 KB |
| `acornsoft-viewsheet_b1_01.rom` | ViewSheet B1.01, Master MOS 3.50 bank 10 | 16 KB |
| `acorn-edit_1_50r.rom` | Edit 1.50r, Master MOS 3.50 bank 11 | 16 KB |
| `bbc-basic_4r32.rom` | BBC BASIC IV r32, Master MOS 3.50 bank 12 | 16 KB |
| `acorn-adfs_2_03.rom` | ADFS 2.03, Master MOS 3.50 bank 13 | 16 KB |
| `acornsoft-view_b3_3.rom` | View B3.3, Master MOS 3.50 bank 14 | 16 KB |
| `acorn-terminal_1_20_mos_3_50.rom` | Terminal 1.20 with MOS 3.50's overflow code, bank 15 | 16 KB |
| `hybrid-ample_1_00.rom` | Hybrid AMPLE Nucleus 1.00, from the Music 5000 System Disk | 16 KB |
| `hybrid-anhf.rom` | Hybrid AMPLE Nucleus Help File, from the same disc, padded to 16 KB | 16 KB |

The combined DFS and NFS ROMs ("DNFS") are named after Acorn's DNFS
packages. `acorn-dnfs_3_02.rom` holds DFS 1.22, and is the one shipped. (DNFS
2.00 and 3.00, with DFS 1.00 and 1.20, are test assets in `tests/assets/roms/`,
not shipped.)
The 0.9x and 1.xx DFS releases need an Intel 8271 disc controller
(`--fdc acorn-8271`); DFS 2.26 needs the WD1770 (`--fdc acorn-1770`).

The Master 128's 128K MOS ROM is kept as its eight 16K banks: the MOS itself and
the seven sideways ROMs the MOS image holds in banks 9 to 15. The two Terminal
ROMs share a version number but are not interchangeable, because bank 15 also
holds code and messages belonging to the MOS it shipped with; their names carry
the MOS release. Versions are the ROMs' own header strings (ViewSheet and View
are Acornsoft, hence the `B` prefix).

### Default ROMs per Machine

| Machine | Executable | MOS ROM | Default sideways ROMs |
|---------|------------|---------|-----------------------|
| BBC Model B | `beebium-model-b` | `acorn-mos_1_20.rom` | slot 15: `bbc-basic_2.rom` |
| Model B with ROM/RAM board | `beebium-model-b-romram` | `acorn-mos_1_20.rom` | slot 15: `bbc-basic_2.rom` |
| Model B with ATPL Sidewise | `beebium-model-b-atpl-sidewise` | `acorn-mos_1_20.rom` | slot 14: `bbc-basic_2.rom` |
| Model B with Watford ROM/RAM | `beebium-model-b-watford-rom-ram` | `acorn-mos_1_20.rom` | slot 15: `bbc-basic_2.rom` |
| Model B with Integra-B | `beebium-model-b-integra-b` | `acorn-mos_1_20.rom` | slot 3: `bbc-basic_2.rom`; slot 15: `computech-ibos_1_26.rom` |
| BBC Model B+ 64K | `beebium-model-b-plus` | `acorn-mos_2_0.rom` | slot 15: `bbc-basic_2.rom`; slot 11: `acorn-dfs_2_26.rom` |
| BBC Model B+ 128K | `beebium-model-b-plus-128k` | `acorn-mos_2_0.rom` | slot 15: `bbc-basic_2.rom`; slot 11: `acorn-dfs_2_26.rom` |
| BBC Master 128 | `beebium-master-128` | `acorn-mos_3_20.rom` | the MOS 3.20 ROM's banks: slot 9: `acorn-dfs_2_24.rom`; 10: `acornsoft-viewsheet_b1_0.rom`; 11: `acorn-edit_1_00.rom`; 12: `bbc-basic_4.rom`; 13: `acorn-adfs_1_50.rom`; 14: `acornsoft-view_b3_0.rom`; 15: `acorn-terminal_1_20_mos_3_20.rom` |

The language slot holds the default language (BASIC from the factory). Use
`--language-rom <filepath>` to put another language ROM in that slot, or
`--sideways slot=<n>:type=rom:image=<filepath>` to fill any slot. Each
executable's `start --help` lists its defaults.

## Directory Layouts

### Extensions Directory

Plugin extensions, including the Acorn 65C02 second processor
(`acorn-65c02-coprocessor`), the Acorn ARM Evaluation System
(`acorn-aes-coprocessor`) and the Piconet Econet transport, are loaded from
`<exe-dir>/extensions/`, one directory per plugin holding its library, its
`manifest.json` and any firmware in `roms/`. (Some extensions, such as the AUN
transport, are built into the server.) `--extension-dir <path>` adds further
search directories, and `list-extensions` shows what resolves.
A server run from a build tree in which the plugins have not been built
(the `beebium-servers` target builds `beebium-server` and every plugin), or from an installed tree
missing `extensions/acorn-65c02-coprocessor/`, has no 6502 second processor:
`--tube-65c02` is not recognised and the machine boots without one; the
same holds for each coprocessor plugin and its flag. The release artifacts, packages and the macOS app bundle all
ship the `extensions/` tree.

### Build Directory (Development)

After building, ROMs are copied to `build/roms/` and the generated presets sit
beside the executables:

```
build/
├── src/server/
│   ├── beebium-server
│   ├── beebium-model-b -> beebium-server, beebium-model-b-plus -> beebium-server, ...
│   ├── extensions/<name>/{<plugin library>, manifest.json}
│   ├── presets/   (*.beebium-preset)
│   ├── blank-discs/   (copied from discs/blank/)
│   └── blank-tapes/   (copied from tapes/blank/)
├── roms/
│   ├── acorn-mos_1_20.rom
│   ├── acorn-mos_2_0.rom
│   └── bbc-basic_2.rom, ...
```

The executable finds ROMs in the nearest `roms/` directory at or above its own
directory (`build/src/server/` -> `build/roms/`).

### Installed Layout (FHS-Compliant)

When installed via `cmake --install`, the tree is relocatable and self-describing:

```
<prefix>/
├── bin/
│   ├── beebium-server
│   ├── beebium-model-b -> beebium-server, beebium-model-b-plus -> beebium-server, ...
│   └── extensions/<name>/{<plugin>.so, manifest.json, roms/}
├── lib/
│   ├── libbeebium_extension_api.so
│   └── libbeebium_extension_ui_proto.so
└── share/beebium/
    ├── roms/      (acorn-mos_1_20.rom, ...)
    ├── presets/   (*.beebium-preset)
    ├── blank-discs/   (Acorn DFS 80T SS 200K.ssd, ...)
    └── blank-tapes/   (C30.uef, ...)
```

The server executable carries an `$ORIGIN`-relative `RPATH` (`@loader_path` on macOS),
so it resolves the extension ABI libraries in `lib/` from the installed tree.
It finds its `extensions/`, ROMs, and presets relative to its own
on-disk location (resolved from the OS, not `argv[0]`, so a `/usr/bin` symlink
into the tree works too), so the whole tree relocates intact.

The default `<prefix>` is `/usr/local`. Override with:
```bash
cmake --install build --prefix /opt/beebium
```

The distributable packages ship this same tree, differing only in *where* they
place it: the `.deb` and `.rpm` install it under `/opt/beebium` with `/usr/bin` symlinks
onto the binaries, while the `.tar.gz` (and the Windows `.zip`) is a relocatable
single directory the user extracts anywhere and puts on `PATH`. Because discovery
is entirely relative to the binary's own location, all of these work unchanged.
For the self-contained, statically linked bundles (and how they are built,
validated, and shipped), see [Packaging and Distribution](packaging.md).

The executable locates ROMs via `../share/beebium/roms/`, presets via
`../share/beebium/presets/`, blank disc templates via
`../share/beebium/blank-discs/` and blank tape templates via
`../share/beebium/blank-tapes/`, relative to its directory.

## ROM Discovery Algorithm

At startup, Beebium searches for the ROM directory in this order:

1. **Explicit path**: `--rom-dir <dirpath>` command-line argument
2. **Environment variable**: `BEEBIUM_ROM_DIR`
3. **Build layout**: a `roms/` directory at or above `<executable_dir>` (searched upward a few levels, so a multi-config generator's per-config subdirectory still finds it)
4. **Installed layout**: `<executable_dir>/../share/beebium/roms/`
5. **Compile-time fallback**: `BEEBIUM_DEFAULT_ROM_DIR` (if defined)

The first existing directory wins. It is the system directory for ROMs: none
existing is not an error until a ROM is found nowhere else.

### Individual ROM Resolution

A ROM given by `--mos`, `--language-rom`, `--sideways ...:image=` or a preset
is found by the file reference rule in
[preset-schema.md](preset-schema.md#file-references): a bare name is looked
for beside the preset (or in the working directory, for the command line),
then in the per-user `roms/`, then in the ROM directory; a path is resolved
from the preset's directory (or the working directory), or from home with a
leading `~/`.

## Installation

### From Build Directory

```bash
# Build
mkdir build && cd build
cmake ..            # Release unless -DCMAKE_BUILD_TYPE says otherwise
make -j4

# Install to /usr/local (may require sudo)
sudo cmake --install .

# Or install to custom prefix
cmake --install . --prefix ~/.local
```

### Install Rules

The CMake install rules handle:
- `beebium-server` to `bin/`, and each model's name beside it: a relative symbolic link on Linux and macOS
- Plugin extensions (library, `manifest.json`, firmware) to `bin/extensions/<name>/`
- The extension ABI libraries to `lib/`
- ROM files (`.rom`) to `share/beebium/roms/`
- System presets, each an archive holding its thumbnail and any disc it carries, to `share/beebium/presets/`
- Blank disc templates (`discs/blank/`) to `share/beebium/blank-discs/`
- Blank tape templates (`tapes/blank/`) to `share/beebium/blank-tapes/`

## Preset Discovery

The preset file format is described in [preset-schema.md](preset-schema.md).

System presets (shipped with the software) are searched in this order:

1. `$BEEBIUM_SERVERS_DIRPATH/presets/`
2. `<executable_dir>/presets/` (build layout)
3. `<executable_dir>/../share/beebium/presets/` (installed layout)

Every stored preset is a `<id>.beebium-preset` zip archive holding its
`preset.json`, its `thumbnail.png` and any file it carries (a disc, say). User presets (created with
`create-preset` / `import-preset`) live in
`presets/` in the per-user directory (below). `list-presets --format jsonl` gives each preset's `filepath`.
A preset id is looked up among the system presets first, then the user
presets.

## Blank Disc Templates

A user who wants a new, empty floppy gets a copy of a shipped template: one
empty disc image per format, named so that the file name without its
extension is the label the user chooses it by (`Acorn DFS 80T SS 200K.ssd`,
`Acorn ADFS M 320K.adm`, ...). Beebium does not make disc formats itself, so
adding a format is adding a file. `list-blank-discs` lists them in file name
order and `create-disc` copies one into place (DiscService's `ListBlankDiscs`
and `CreateDisc` for clients); see [cli.md](cli.md#list-blank-discs).

The templates are committed under `discs/blank/`, made by
`scripts/make-blank-discs.sh` with a pinned `oaknut-disc`, and
`make-blank-discs.sh --check` verifies that it still makes the same discs, by
the standard under [Bundled Discs](#bundled-discs-and-machine-directories).
They are found
in this order, as the system presets are:

1. `$BEEBIUM_SERVERS_DIRPATH/blank-discs/`
2. `<executable_dir>/blank-discs/` (build layout)
3. `<executable_dir>/../share/beebium/blank-discs/` (installed layout)

## Blank Hard Disc Templates

A new, empty hard disc comes from a shipped template too: one empty ADFS hard
disc per size (`Acorn ADFS 10 MB`, `Acorn ADFS 20 MB`, `Acorn ADFS 30 MB`),
each a pair of files sharing the label as base name: `<label>.dat.gz`, the
image compressed with gzip (an empty disc is nearly all zeros, so each is 10
to 30 KB), and `<label>.dsc`, its 22-byte geometry. `list-blank-hard-discs`
lists them in label order and `create-hard-disc` inflates one to a `.dat` and
copies its `.dsc` beside it (DiscService's `ListBlankHardDiscs` and
`CreateHardDisc` for clients); see [cli.md](cli.md#list-blank-hard-discs).
The server learns no disc format: it inflates and copies.

The templates are committed under `discs/blank-hard-discs/`, made by
`scripts/make-blank-hard-discs.sh` with the `oaknut-disc` the floppy
templates pin and `gzip -n -9`. `make-blank-hard-discs.sh --check` inflates
the committed and the rebuilt images and requires each to be the same disc
(`packaging/discs/compare-discs.sh`), the `.dsc` files byte-identical: another
gzip may compress the same disc to other bytes. CI's preflight runs it and
`make-blank-discs.sh --check`. They are found in this order, as the blank
discs are:

1. `$BEEBIUM_SERVERS_DIRPATH/blank-hard-discs/`
2. `<executable_dir>/blank-hard-discs/` (build layout)
3. `<executable_dir>/../share/beebium/blank-hard-discs/` (installed layout)

## Blank Tape Templates

A user who wants a new, empty tape to record on gets a copy of a shipped
template, as for a floppy: one empty UEF per length, named so that the file
name without its extension is the label the user chooses it by
(`C15.uef`, `C30.uef`, `C60.uef`, `C90.uef`). Each is a UEF
0.10 holding an origin chunk (&0000, `Beebium`) and one gap chunk (&0116) of
the tape's length: 900, 1800, 3600 or 5400 seconds of silence, which
recording replaces. Adding a length is adding a file. `list-blank-tapes` lists
them in file name order and `create-tape` copies one into place
(CassetteService's `ListBlankTapes` and `CreateTape` for clients); see
[cli.md](cli.md#list-blank-tapes).

The templates are committed under `tapes/blank/`, made by
`scripts/make_blank_tapes.py` (plain `python3`, standard library only) so the
set is byte-reproducible (`make_blank_tapes.py --check` verifies it, and the
ctest `blank_tapes_match_their_script` runs that check). They are found in
this order, as the blank discs are:

1. `$BEEBIUM_SERVERS_DIRPATH/blank-tapes/`
2. `<executable_dir>/blank-tapes/` (build layout)
3. `<executable_dir>/../share/beebium/blank-tapes/` (installed layout)

## Bundled Discs and Machine Directories

Some presets need disc images -- the Level 3 File Server preset needs its
SCSI disc, and the B+ 128K Music 5000 preset its AMPLE system disc and the
Amplinex issues (the AMPLE ROMs taken from the system disc are in `roms/`).
Such a preset **carries** its discs: the image is inside the preset's archive,
beside `preset.json`, or in its `library/` ([preset-schema.md](preset-schema.md#library)),
and the server ships no disc images anywhere else. The images are committed
plain, `discs/library/<id>.<ext>` beside the sidecar for a built-in item and
`discs/preset-libraries/<preset id>/<id>.<ext>` for a preset's own, and copied
into the preset as the build puts it together. A user who wants
the Level 3 machine again duplicates its preset (`create-preset --from
model-b-l3fs-aun --name ...`, which takes the disc with it); one who wants the
image itself unpacks the preset (`export-preset model-b-l3fs-aun --unpack
--output <dir>`).

**Every running machine has a directory of its own**, under `machines/` in
the per-user directory, which it holds locked while it runs and which is
removed when it shuts down cleanly (a directory left by a machine that did
not is removed by the next launch, with one line saying so). Media a template
names by search or by position within itself is the machine's own copy;
media the user names by location is the user's own file. So:

- a disc found by search -- a bare name in the preset (beside its document) or
  in the per-user `discs/` -- is copied into the machine's directory and the
  copy is opened;
- a disc named by a path inside the preset (`discs/game.ssd`) is copied in
  too, at the same relative path;
- a disc named by an absolute or `~/` path outside the preset, given on the
  command line, or inserted while the machine runs is opened in place,
  read/write.

A tape for the cassette deck is treated as a floppy is
(`DiscPaths::resolve_tape_image`): a bare tape name is searched for in the
preset's container and then in the per-user `tapes/`, and a tape found by
search or named by a path inside the preset is copied into the machine's
directory; one named by a path elsewhere is opened in place.

A bare name is looked for as any file reference is
([preset-schema.md](preset-schema.md#file-references)). To use a downloaded
image in a preset, drop its `.dat` and `.dsc` into the per-user `discs/` (or
beside the preset) and name it. The guest's writes to a copied disc last as
long as the machine: a machine started from a preset starts from the preset's
images at every launch, and keeps what it writes only once it is saved. ROMs
are only read, never copied.

**A saved machine** is a machine directory that outlives the server, kept
wherever the user puts it (the Documents folder by default in the macOS
app): made with `create-machine`, run with `start --machine`, or saved while
it runs (`SystemService.SaveMachine`, File > Save... in the macOS app). It
holds its own copies of its media, its configuration and identity, its last
screen and its battery-backed state, so every run continues from the last.
The server never chooses where one goes. Its layout and file formats are in
[machine-directory.md](machine-directory.md).

**The per-user directory** is one tree per platform for the whole of
Beebium, which the server owns and in which the clients have a subtree of
their own, so that the server and the clients, which may run on different
hosts or share one, never write into each other's files (#374):

- macOS: `~/Library/Application Support/Beebium/`
- Windows: `%APPDATA%\Beebium\`
- Linux: `$XDG_CONFIG_HOME/beebium/` (or `~/.config/beebium/`)

The server's entries lie at the root: the user presets in `presets/`,
user-supplied disc, tape and ROM images in `discs/`, `tapes/` and `roms/`,
the directories of machines not yet saved in `machines/`, the per-user
working copies of library media in `library/`, the shared AUN map file
`aun-map.json`, the AUN automatic-station hint `aun-auto-next` (with its
lock file `aun-auto-next.lock`), and the pointer-variable cache
`pointer-variables.json`. The server reserves one further name, `clients/`,
which it never creates or reads:

- `clients/gui/` is the platform's GUI client's: on Linux its settings file
  `settings.conf` and its user keyboard mappings in `keyboard-mappings/`, on
  macOS its `KeyboardMappings/` (its settings are in the platform's
  preferences store, UserDefaults). The Linux client's cache follows the same
  shape under `$XDG_CACHE_HOME/beebium/clients/gui/`.
- `clients/python/` is the Python client's: the session console's recordings
  in `console/` ([console.md](console.md)).
- `clients/typescript/` is reserved for the TypeScript client, which keeps no
  per-user state today, and is not created until it does.

A client writes only inside its own subtree. It reaches the server's files
through the server's RPCs and CLI, never by path, as the local-server gating
requires. A client's settings go in the platform's preferences store where
there is one, otherwise in a file inside the client's own subtree.

`BEEBIUM_USER_DIRPATH` replaces the root for the server and the clients
alike, and the AUN files can be moved separately (see Environment
Variables). `report-aun-map-filepath` prints the map file path in effect.
For the map file and the hint file, see `docs/networking.md`.

**Coalescing an older layout.** Before `clients/` the Linux client wrote
`~/.config/Beebium/` and `~/.cache/Beebium/`, the macOS app wrote
`KeyboardMappings/` at the root, and the Python client wrote `~/.beebium/`.
At start-up each client moves its own known entries from where it used to
keep them into its subtree: the Linux client its settings file (as
`settings.conf`), mappings and cache, the macOS app its `KeyboardMappings/`,
the Python client its `console/`. A move never overwrites: a file already at
the new place wins and the old one is left where it was, with one log line.
Anything a client does not recognise is left alone, an emptied old directory
is removed, and another process having moved an entry first is not an error.
Nothing is moved when `BEEBIUM_USER_DIRPATH` is set, since folding a user's
real tree into an override path, usually a test's temporary directory, would
lose it. The server's own entries never move: a server still running from
before an upgrade writes its disc images back by path, and a rename under it
would lose those writes silently.

**Versioning**: bundled discs are version-named (e.g. `l3fs-v1_26c.dat`). A
revised image ships under a NEW name, so nobody can accidentally ship a
same-named image with different contents.

**Regenerating a bundled disc**: the committed image is the build input, but
it is regenerable from parts, not a hand-made blob. For the Level 3 File
Server image, `packaging/discs/build-l3fs-image.sh` rebuilds `l3fs-v1_26c.dat`
and its `.dsc` from `packaging/discs/l3fs-parts/` (just the file-server binary
and our unattended-start BASIC program -- the Library trees and users are
generated by `oaknut-disc`). For the Music 5000 discs,
`packaging/discs/build-music5000-discs.sh` rebuilds
`hybrid-music-5000-system-4.ssd` and the seventeen Amplinex images from the
original images in `packaging/discs/music5000-parts/`, whose `PROVENANCE.md`
records where they came from and every change the script makes. oaknut is
pinned to an exact version. In the file server image the AFS partition, and
the files and directories in it, are given fixed dates, so no date depends on
when it was built.

**The standard for a rebuilt disc** is that it is the same disc to the person
who uses it, not that the image is byte-identical. Each script's `--check`
builds once and compares the result with the committed images, using
`packaging/discs/compare-discs.sh`. That uses `oaknut-disc compare`, which
looks at the titles (of both sides, where there are two), the boot option,
every directory and file by name, the files' contents, load and exec addresses,
access, dates and AFS user accounts. It does not look at the size of the disc,
so the script also requires the images to be of the same length, with the same
geometry and partitions. Directory master sequence numbers, the free space map,
and where and in what order the files were written do not count: those record
how the image was made, not what is on it, so a new release of oaknut may
change them, and that must not stop us from taking the release. An image that
is byte-identical as well is reported as such. ROM images and the hard disc's
`.dsc` must be identical, and each committed Amplinex image must have its
sidecar's SHA-1. Plain images, not archives, so a committed image opens in
`oaknut-disc` as it is.

The 32016 preset's hard disc, `panos-1_40-winchester-30mb.dat`, is the exception:
it was made once, by `packaging/discs/build-panos-image.py`, which installs Panos
from its floppies in an emulated machine as a user would. Running that again
gives the same files with slightly different timestamps, so it has no `--check`;
`packaging/discs/panos/PROVENANCE.md` records the image and what was checked.

A preset references the disc it carries by its bare filename, which the
machine copies.

Note: mDNS **advertisement** (`--advertise`) is a runtime/environment concern,
not machine configuration, so it is a `start` flag and never part of a preset
-- a CI boot of a server preset must not advertise, while the GUI launcher (and
CLI users) pass `--advertise` when they actually want the machine on the
network. So even a file-server preset carries no "advertise" setting; the
launcher enables it.

## Environment Variables

| Variable | Description |
|----------|-------------|
| `BEEBIUM_ROM_DIR` | Path to ROM directory (overrides auto-detection) |
| `BEEBIUM_SERVERS_DIRPATH` | Directory whose `presets/` holds the system presets, whose `blank-discs/` holds the blank disc templates and whose `blank-tapes/` holds the blank tape templates (overrides auto-detection) |
| `BEEBIUM_USER_DIRPATH` | The per-user directory (overrides the platform default) for the server and the clients alike; its `presets/`, `discs/`, `tapes/`, `aun-map.json` and `aun-auto-next` follow it, as does `clients/`. For tests and CI, to keep a run away from the real user's files; the clients coalesce no older layout while it is set |
| `BEEBIUM_AUN_MAP_FILEPATH` | AUN map file path (overrides the per-user `aun-map.json`; `--aun map-file=` overrides this, and `map-file=none` disables the map file) |
| `BEEBIUM_AUN_AUTO_STATE_FILEPATH` | AUN automatic-station hint file (overrides the per-user `aun-auto-next`; `none` disables the hint) |

Example:
```bash
export BEEBIUM_ROM_DIR=/path/to/my/roms
beebium-model-b
```

## Troubleshooting

### "Cannot find ROM directory"

The executable couldn't locate a ROM directory. Solutions:

1. Set the environment variable:
   ```bash
   export BEEBIUM_ROM_DIR=/path/to/roms
   ```

2. Use the command-line option:
   ```bash
   beebium-model-b --rom-dir /path/to/roms
   ```

3. Ensure ROMs are in the expected location relative to the executable.

### "ROM file not found"

A specific ROM file is missing. The message names every directory searched.
Check:

1. The file exists in one of them: beside the preset (or in the working
   directory), the per-user `roms/`, or the ROM directory
2. The filename matches exactly (case-sensitive on Unix)
3. For a ROM elsewhere, give its path

### Verifying ROM Discovery

Use verbose mode to see which paths are checked:

```bash
# The server prints the ROM paths it loads
beebium-model-b
# Output:
# Initializing BBC Model B...
# Loading MOS ROM: "/path/to/roms/acorn-mos_1_20.rom"
# Loading ROM into slot 15: "/path/to/roms/bbc-basic_2.rom"
```

## Platform Notes

### macOS

- Install to `/usr/local` or `~/.local`
- Use Homebrew prefix if building with Homebrew dependencies:
  ```bash
  cmake .. -DCMAKE_PREFIX_PATH=/opt/homebrew
  ```

### Linux

- System-wide: `/usr/local` (FHS standard)
- User-local: `~/.local` (XDG Base Directory spec)
- The executable uses `/proc/self/exe` to find its own path

### Windows

- Portable: the `.zip` keeps the installed layout (`bin/`, `share/beebium/`) in one relocatable directory
- The executable uses `GetModuleFileName` to find its own path
