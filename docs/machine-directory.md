# Machine Directories

Every machine Beebium runs has a directory of its own. A machine started
from a preset runs in a **transient** directory under the per-user
`machines/`, removed when it shuts down. A **saved** machine's directory
outlives the server and goes wherever the user puts it; every run continues
from the last. This document is the reference for what a machine directory
holds and in what formats. The design and its rulings are in
[discussion/presets-and-machine-directories.md](discussion/presets-and-machine-directories.md)
(section 4); the commands are in [cli.md](cli.md#saved-machine-subcommands)
and the RPCs in [grpc-server.md](grpc-server.md#savemachine) (`SaveMachine`,
`MoveMachine`, `ResetBattery`).

## Layout

```
Elite Server.beebium-machine/
  machine.json                  identity: uuid, name, model, times, source preset;
                                the tape's position
  preset.json                   the machine's configuration
  thumbnail.png                 its last screen
  nvram/<unit>.bin              the machine's battery-backed units
  nvram/stale/                  contents that could not be restored, kept
  extensions/<id>/nvram/<unit>.bin
                                an extension instance's battery-backed units
  library/<id>.<ext>, <id>.json the preset's own library, copied once when the
                                machine is made (library-manifest.md)
  library/working-copies/<filename>
                                this machine's working copies of the items it
                                has borrowed from that library
  lock                          held by the server running the machine
  Elite Server.beebium-machine  the document file
  desktop.ini, .directory       folder metadata (Windows, KDE)
  ...                           every file the preset held, at the same paths
```

The core defines the files above and nothing else. Everything else is the
machine's own media and files, laid out as the preset it was made from laid
them out; the core prescribes no `discs/` or `roms/`. A transient directory
holds only the copies of the media its preset named, its library if the
preset carried one, and its lock. A preset made `--from` a saved machine
carries the machine's `library/` without `working-copies/`.

A directory is a machine directory because it holds `machine.json`; neither
the `.beebium-machine` suffix nor the document file plays any part, so a
renamed directory still opens. The `.beebium-machine` suffix is the
convention for the directory and its document file alike; a directory named
without it still gets a document file with it.

## machine.json

```json
{
  "format": "beebium-machine",
  "version": 1,
  "uuid": "6f1c2a9e-...",
  "description": "L3 File Server, station {econet-station}",
  "model": "model-b",
  "created": "2026-10-17T15:28:56Z",
  "last_used": "2026-10-18T09:02:11Z",
  "source_preset": "model-b-l3fs-aun",
  "cassette": { "position_seconds": 12.5 }
}
```

- `uuid` is the machine's identity, the `MachineIdentity` uuid the server
  reports on every run. A Save As gives the copy a new one.
- `description` is the machine's description, a template (see
  [cli.md](cli.md#machine-name-and-description)), shown beside its name;
  empty for none. A new description for a running saved machine
  (`SetMachineDescription`) is written here at once. It wins over a
  `machine_description` in `preset.json`.

The machine's **name** is not stored: a saved machine's name is its document
name, the directory's name without `.beebium-machine`, read when the machine
is opened and after every Save, Save As, move and rename. Renaming the
directory renames the machine (at its next open); renaming a running saved
machine (`SetMachineName`) moves the directory to `<name>.beebium-machine`
beside it (see [Moving a running machine](#moving-a-running-machine)).
`describe-machine` reports the name as `name`.
- `model` is the model id; `start --machine` refuses a machine of another
  model.
- `created` and `last_used` are ISO 8601 UTC; `last_used` is empty until the
  first run, and written at every start.
- `source_preset` is the id of the preset the machine was made from, for
  information only; absent when it was made without one.
- `cassette.position_seconds` is how far the configured tape has wound: the
  tape `preset.json`'s `storage.cassette` names, inserted at launch. Which
  tape is configuration and lives in `preset.json`; its position is state and
  lives here. Absent means the start of the tape. See
  [Saving a running machine](#saving-a-running-machine).

Every rewrite of `machine.json` carries the whole machine record (`MachineRecord`, `MachineDocument.hpp`), the cassette
position included.

A `version` later than the server knows is refused. Clients never read this
file: `describe-machine` reports it.

## preset.json

The machine's configuration, in the preset format
([preset-schema.md](preset-schema.md)), loaded by `start --machine` exactly
as `--preset` loads a preset directory: references to files the directory
holds resolve within it, so the machine opens its own copies in place. It
records what was given when the machine was made -- the preset's settings and
any machine options given to `create-machine`, or to the launch of a machine
saved while running -- and every extension instance's id, pinned so the
instance finds its `extensions/<id>/` on every run. Options given to a
`start --machine` apply to that run only. The file is the user's to edit.

## Battery-backed state

What a real machine keeps while switched off -- an Integra-B's board RAM and
clock, an Acorn RTC's registers -- is kept in battery-backed units, one file
each:

- the machine's own in `nvram/<unit>.bin` (`integra-b-board-ram.bin`,
  `integra-b-rtc.bin`);
- an extension instance's in `extensions/<instance id>/nvram/<unit>.bin`
  (`extensions/clock/nvram/saf3019p.bin`).

A unit file is a header and the contents, integers little-endian:

| Bytes | Field |
|-------|-------|
| 8 | `BEEBNVRM` |
| 4 | the unit's layout version |
| 4, n | the length of the hardware descriptor, then the descriptor (text) |
| 8, n | the length of the contents, then the contents |

The files are written atomically at a graceful shutdown and on every Save, and
restored at power-on: the machine's after its ROMs are loaded, an extension's
after the extension is initialised. The preset's sideways loads into banks 4-7
are the template; restored nvram is applied after them. A file saved in
another layout version, or for other hardware (the descriptor differs), cut
short, or refused by its unit, is not restored: the unit starts from its seed,
one warning line says why, and the file is moved to `stale/` beside it,
renamed with the time, never over another. Nothing is discarded silently.

A unit with no file starts from its seed: the state of a board that has been
set up (an Integra-B as if IBOS's Full System Reset had been run and the
clock set, and `*CONFIGURE TUBE` too if it is launched with a Tube
coprocessor attached), or, for an extension, what its configuration gives. That is every
start of a transient machine and the first start of a saved one. On a
machine with a non-volatile configuration store (the Master 128's CMOS, the
Integra-B's), the preset's `nvram` key and the command line's `--configure`,
`--nvram-byte`, `--auto-boot` and `--screen-mode` are laid over the seed at
those same starts, and ignored with a warning once the machine has kept its
own (`docs/preset-schema.md`, nvram).
`reset-battery`, or `SystemService.ResetBattery` on a running machine, removes
`nvram/` and every `extensions/*/nvram/`, so the next start is from the seed
with the preset's and the command line's configuration over it, what "as new"
means for a machine made from that preset;
a running machine runs on unchanged and keeps nothing more that run. The
rest of `extensions/<id>/` is never touched, so a preset may ship files there
for an instance.

## thumbnail.png

The machine's screen, written on every Save and at a graceful shutdown of a
saved machine, as preset thumbnails are captured: cropped to its content
like `capture-screenshot --crop auto`, enlarged to the display size, inside a
20-pixel black border. The same frame always gives the same file. A machine
made from a preset has the preset's thumbnail until it has one of its own.

## lock

Held exclusively by the server running the machine (`flock` on POSIX,
`LockFileEx` on Windows), and released by the system if the process dies. The
holder's process id is written at the start of the file, so another process
can name it: a second `start --machine`, or `reset-battery`, on a running
machine exits with `TEMPFAIL` (75), "`<dir>` is in use by process `<pid>`", and
`describe-machine` reports the same id as `locked_by_pid`. The file is left
behind when the machine stops and is never read for anything else.

## The document file and folder metadata

The document file, `<name>.beebium-machine` inside the directory, is what a
user double-clicks on Windows and Linux (on macOS the directory itself is the
document). It only names the format and the machine:

```json
{
  "format": "beebium-machine",
  "version": 1,
  "uuid": "6f1c2a9e-..."
}
```

`start --machine` and `describe-machine` accept the document file in place of
the directory.

`desktop.ini` (UTF-16LE with a byte-order mark, `[.ShellClassInfo]` with
`LocalizedResourceName`) and `.directory` (`[Desktop Entry]` with `Icon` and
`Name`) give the folder the machine's document name (the directory's name
without the suffix) and icon in Explorer and KDE. On Windows `desktop.ini` is made hidden and system and the
directory read-only, which Explorer requires before it honours `desktop.ini`
(it does not make the contents read-only); the server clears that attribute
again before it renames or removes a machine directory. The server writes the
three files when a machine is made, on every Save and on a rename, and never
reads them: a machine directory with them deleted still opens.

## Saving a running machine

`SystemService.SaveMachine` (File > Save... in the macOS app) saves without
stopping the machine. With emulation paused, the server flushes the drives
and makes the destination whole beside it, as `<dest>.partial-<n>`: the
machine's own files, its `preset.json` (for a machine not yet saved, the
configuration recorded at launch, with the files its preset carries that it
has no copy of yet), `machine.json`, its battery-backed state and its screen.
It renames that into place, re-points every floppy and storage device open in
the old directory at its copy, moves the lock, and lets the old directory go:
a transient one is removed, a saved one is left, unlocked. The machine never
restarts.

A Save records the tape's position in `machine.json` as
`cassette.position_seconds` only when the deck holds the configured tape, the
one the preset or command line named and the launch inserted; otherwise it
omits the field, which clears one an earlier Save wrote. A tape inserted
through `CassetteService` while the machine runs is not recorded, exactly as a
floppy inserted while it runs is not. The position is written only by a Save,
never at shutdown. `start --machine` inserts the preset's tape and puts it back
at that position, with the deck stopped.

| Machine | Destination | Result |
|---------|-------------|--------|
| not yet saved | a new directory | saved there, keeping its uuid |
| saved | none | its state, screen and name written in place |
| saved | a new directory | Save As: a copy with a new uuid, which the machine runs on from |

A destination must not exist, unless the request asks to replace a saved
machine there that no process runs and that is not this one; the old machine
is then put aside, replaced once the new one is whole, and removed, or put
back if anything fails. A save that fails leaves the machine where it was.

After a Save As, an Econet transport keeps the uuid it was given when the
machine started (the AUN transport's identity on the network) until the next
start. The directory the machine leaves holds its media as they were written
up to the moment of the Save, because media are written as the guest writes
them, while its battery-backed state and screen are as at its last Save.

## Moving a running machine

`SystemService.MoveMachine` (the Name and Where of the macOS title bar) moves
a saved machine's directory to a new path, `<name>.beebium-machine` in a
folder that exists, without stopping it; `SetMachineName` is the move to a
sibling. With emulation paused, the server flushes the drives, then:

- on the same volume, renames the directory: files open in it stay open (the
  lock, a hard disc image), and every medium is re-pointed so that its path,
  and the next open of a floppy image, are the new ones;
- across volumes, and always on Windows, which will not rename a directory
  holding open files, makes the destination as Save As does but keeping the
  uuid and `created`, moves the machine onto it, and removes the old
  directory.

Either way the machine keeps its uuid, its lock, document file and folder
metadata are in the new directory, and its name is the new document name.
A move that fails leaves the machine running where it was. A closed machine
is moved with the file manager or `mv`, which needs nothing more: a machine
directory is found by its `machine.json`.

While a machine not yet saved runs, the server reports on every status event
whether it has written to the copies of its preset's media
(`template_media_written`), which are lost unless it is saved; a front-end
can ask whether to save before closing.
