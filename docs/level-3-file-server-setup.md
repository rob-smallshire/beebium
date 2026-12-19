# Running an Acorn Level 3 File Server in Beebium

This document covers how to run an Acorn Level 3 File Server (L3FS) v1.26
within Beebium, for virtual (AUN) Econet networks and for real Econet wires.
The companion document `FileServer-RTC-and-Timekeeping.md` covers the
RTC/dongle/timekeeping aspects in detail; this document covers the bundled
file-server preset, hand-built command lines, disc provisioning, and the tests
that exercise the file server.


## Quick Start: the Bundled Preset

Beebium ships a ready-made file server as the system preset
`model-b-l3fs-aun` ("Station 254 (L3 File Server, Model B)"). It boots
unattended to a serving file server ("Starting - Ready") with no keystrokes:

```bash
beebium-model-b --preset model-b-l3fs-aun --advertise
```

The preset is station 254 on net 0 over AUN, bound to an OS-chosen UDP port
(`port=0`) and announced over `_aun._udp`, so client stations on the same LAN
find it by mDNS discovery with no `map=` entries. Run a client the same way,
for example with the automatic-station preset:

```bash
beebium-model-b --preset model-b-disc-aun-auto
```

and log on from the client with `*I AM SYST` (ANFS's default file server is
station 254). The bundled disc has users `SYST`, `ChrisC` and `HermannH`; the
root catalogue holds `Library` and `Passwords`.

The SCSI image (`l3fs-v1_26c.dat`) is carried inside the preset, and each
launch copies it into the machine's own directory, so a file server started
from the preset starts from the shipped disc every time; what clients write
to it lasts until the server shuts down, unless the machine is saved (below).
To use the image elsewhere, unpack the preset
(`export-preset model-b-l3fs-aun --unpack --output <dir>`). See [deployment.md](deployment.md#bundled-discs-and-machine-directories).
mDNS advertisement of the gRPC service (`--advertise`) is a launch flag, not
part of the preset; the AUN transport's `_aun._udp` announcement is governed
by `--aun discovery=` (default `on`). To keep a server off the LAN, override
the preset's transport parameters on the command line, which merge with the
preset's (`--aun discovery=off:map-file=none`).


### Keeping the File Server's Disc: a Saved Machine

A file server that keeps what is written to it is a saved machine: a
directory holding its own copy of the disc, its configuration, and the
file server clock's state (see [machine-directory.md](machine-directory.md)).
Make one from the preset and run it:

```bash
beebium-model-b create-machine --preset model-b-l3fs-aun --output "File Server.beebium-machine"
beebium-model-b start --machine "File Server.beebium-machine"
```

Every run continues from the last: the disc is the machine's own, and the
Acorn RTC carries on from the time it was set, as it would on its battery. A
file server started from the preset can also be saved while it runs (File >
Save... in the macOS app, or `SystemService.SaveMachine`), and carries on
from the saved directory without a restart.

**A disc from an earlier version.** Before saved machines, the file server's
disc was kept as a working copy, `l3fs-v1_26b.dat` (with its `.dsc`), in the
per-user `discs/` directory. That copy is left where it is and is no longer
used. To carry it on, make a saved machine from the preset and either:

- give the machine the old disc as its own: copy the old `l3fs-v1_26b.dat`
  and `l3fs-v1_26b.dsc` over `l3fs-v1_26c.dat` and `l3fs-v1_26c.dsc` in the
  machine directory, keeping the names that are there, and the machine then
  writes to them; or
- keep using the old file where it is: name it in place of the preset's hard
  disc, whose instance id is `disc`, when making the machine:

  ```bash
  beebium-model-b create-machine --preset model-b-l3fs-aun \
      --scsi-hdd id=disc:image=<path to the old l3fs-v1_26b.dat> \
      --output "File Server.beebium-machine"
  ```

  A disc named by its path is the user's own file: it is opened in place on
  every run, never copied, so the machine writes to the old file.

## Hardware Configuration

The L3FS requires:

- **Machine**: BBC Model B (`beebium-model-b`)
- **Second processor**: 65C02 at 3MHz (`--tube-65c02`; the L3FS runs entirely
  on the parasite)
- **SCSI controller**: Acorn SCSI (`--acorn-scsi`) with a hard disc
  (`--scsi-hdd`), the file server's data store
- **Econet**: Enabled with a station number (conventionally 254 for a file
  server)
- **RTC**: Acorn User Port RTC with 7-bit-year-in-R7 layout (for v1.26)
- **Floppy controller**: Acorn 1770 (`--fdc acorn-1770`), needed only to load
  the file server from floppy


## ROM Requirements

| Slot | ROM | Purpose |
|------|-----|---------|
| 9 | ANFS 4.18 | Contains the **Tube Host Code** for the 65C02 second processor. Without ANFS, the Tube will not initialise. Also provides NFS for Econet client access. |
| 10 | ADFS 1.30 | The L3FS stores its data on an ADFS-formatted SCSI disc. ADFS is needed to access the hard disc, and in the higher-priority slot it is the boot filing system. |
| 11 | DFS 2.26 | Only when loading the file server from the `FS3v126.ssd` floppy (DFS format). Must be the 1770-compatible version. |

The bundled preset needs only ANFS and ADFS: its SCSI image carries the file
server binary and boots it from ADFS.

**Why ANFS and not DNFS?** The combined DFS and NFS ROMs ("DNFS": DFS 1.00
to 1.22, including the bundled `acorn-dnfs_3_02.rom`, which is the DFS 1.22
release) contain 8271-only DFS code which is NOT compatible with the Acorn
1770 floppy controller. Since we need 1770 DFS
(for the SSD boot disc) AND Tube Host Code (for the 65C02), we use separate
DFS 2.26 and ANFS 4.18 ROMs. ANFS contains the same Tube Host Code as DNFS.


## Command Line

The L3FS can be reached over either Econet transport: AUN/UDP for testing on
one host or a LAN, or Piconet on a real Econet wire for use with real BBC
Microcomputers.

### Variant A: AUN/UDP

The bundled preset spelled out as a command line, against your own copy of a
file-server disc (an image named by its path on the command line is opened in
place, read/write, never copied):

```bash
beebium-model-b \
  --sideways slot=9:type=rom:image=acorn-anfs_4_18.rom \
  --sideways slot=10:type=rom:image=acorn-adfs_1_30.rom \
  --fdc acorn-1770 \
  --auto-boot \
  --acorn-scsi \
  --scsi-hdd scsi-id=0:image=path/to/l3fs.dat \
  --station 254 \
  --aun port=10254:map=0.221@127.0.0.1@10221 \
  --machine-name "L3FS" \
  --acorn-rtc layout=7bit-year-in-r7 \
  --tube-65c02 \
  --advertise
```

To load the file server from the `FS3v126.ssd` floppy instead
(`tests/assets/discs/FS3v126.ssd`), add
`--sideways slot=11:type=rom:image=acorn-dfs_2_26.rom` and
`--floppy 0:path/to/FS3v126.ssd`, and start it by hand (see "File Server
Startup Sequence" below).

The `map=` entries map Econet station addresses to UDP endpoints, as
`net.stn@host@port` (the host an IPv4 address or a name); `@` is the inner separator because the extension argument
parser tokenises on `:`. Static `map=` entries are needed only where mDNS
discovery cannot reach (another subnet, discovery turned off, or a non-Beebium
peer); the per-user map file and subnet rules are the persistent alternatives.
For loopback testing, a convention is port `10000 + station_number`. See
[networking.md](networking.md) for the map file, discovery and subnet rules.

### Variant B: Piconet on a real Econet wire

To make the L3FS reachable from a real BBC Microcomputer (or any other
Acorn-compatible station) on a physical Econet network, swap the AUN flag
for `--piconet`:

```bash
beebium-model-b \
  --sideways slot=9:type=rom:image=acorn-anfs_4_18.rom \
  --sideways slot=10:type=rom:image=acorn-adfs_1_30.rom \
  --fdc acorn-1770 \
  --auto-boot \
  --acorn-scsi \
  --scsi-hdd scsi-id=0:image=path/to/l3fs.dat \
  --station 250 \
  --piconet device_path=/dev/tty.usbmodem101 \
  --machine-name "L3FS-via-Piconet" \
  --acorn-rtc layout=7bit-year-in-r7 \
  --tube-65c02 \
  --advertise
```

Notes specific to the Piconet variant:

- **Pick a station number that's free on the wire.** The conventional FS
  station 254 may collide with another fileserver on the same wire (for
  example, a PiEconetBridge-hosted fileserver). Use `*STATIONS` from a real
  BBC to confirm the chosen number is free before launching. `--station auto`
  is not available with Piconet.
- **`device_path` may be omitted** (or set to `auto`) to discover a connected
  Piconet by its USB vendor id.
- **`--piconet` and `--aun` are mutually exclusive.** Both are Econet
  transport extensions; BBC machine variants accept at most one. The
  Beebium server enforces this at startup.
- **Real-time speed only.** Piconet bridges to real stations, so the
  transport is gated off whenever the emulation speed is not 1x.
- **Wire infrastructure must be in place:** clock generator on the wire,
  termination at both ends, and the Piconet attached via its standard Econet
  socket. See `docs/networking.md` and `docs/discussion/piconet-feasibility.md`
  for design background.
- **From the BBC, log in with:** `*I AM 0.<station> SYST` (using the L3FS
  station number from the command line). Followed by `*PASS "" <password>`
  on first contact, then the usual L3FS commands (`*CAT`, `*LCAT`, etc.).
- **Validated end-to-end** with a real BBC Microcomputer at station 221
  reaching a Beebium-emulated L3FS at station 250 via real Econet over a
  Piconet on `/dev/tty.usbmodem101`.

**Note:** `--scsi-hdd image=` takes the `.dat` image file, not the `.dsc`
geometry sidecar. The `.dsc` is found beside the `.dat` by name (and a default
geometry is generated if it is absent). Passing the `.dsc` by mistake opens it
as the disc data and results in a "Broken directory" error from ADFS.


## SCSI Disc Image Provisioning

The L3FS needs a SCSI hard disc image that has been:

1. **ADFS-formatted** (the underlying filesystem)
2. **Given a Level 3 (AFS0) partition** within the ADFS free space -- on real
   hardware by Acorn's WFSINIT program

Beebium builds such images programmatically with the
[`oaknut-disc`](https://pypi.org/project/oaknut-disc/) tool, whose `afs init`
command creates the AFS0 partition, users and root directory without running
WFSINIT in the emulator:

- **The bundled image** (`l3fs-v1_26c`, used by the `model-b-l3fs-aun`
  preset) is built by `packaging/discs/build-l3fs-image.sh` from the parts in
  `packaging/discs/l3fs-parts/`: a 10 MB ADFS disc holding the `FS3v126`
  binary, an unattended-start program (`StartFS`, chained by `!BOOT`, which
  answers the drive-count and station-count prompts through a soft key), and an
  AFS partition `L3DATA` with users `ChrisC` and `HermannH` and the `Library`
  and `Library1` trees. See [deployment.md](deployment.md#bundled-discs-and-machine-directories)
  for how it is shipped and regenerated.
- **The L3FS integration tests** (`integration_tests/l3fs/`) build their image
  on demand the same way (`conftest.py`).

The rest of this section is reference material on WFSINIT and the AFS0 format,
for building or inspecting images by other means.

### What WFSINIT Does

WFSINIT is a BBC BASIC program that partitions an ADFS-formatted disc into
two regions:

- An **ADFS section** at the beginning (typically 16KB, enough for the `$`
  root directory and system files)
- A **Level 3 (AFS0) partition** occupying the remaining free space

The partition process:

1. Reads the ADFS free space map (sectors 0-1)
2. Finds the first free space entry and assumes it is the only one (the disc
   must be compacted first)
3. Reduces the ADFS free space to leave ~16KB for ADFS
4. Writes the AFS0 Disc Information Block at the start of the L3FS partition
5. Initialises per-track sector bitmaps
6. Creates the root directory (`$`)
7. Optionally creates a passwords file with default user `SYST`
8. Updates the ADFS free space map to hide the L3FS partition

### AFS0 Disc Structure

The L3FS uses the AFS0 filesystem format (documented at
`http://mdfs.net/Docs/Comp/Disk/Format/AFS0`):

- **256-byte logical sectors** with 24-bit addressing (up to 4GB)
- **Per-track sector bitmaps**: sector 0 of each track contains a bitmap;
  set bits = free, clear bits = allocated
- **Disc Information Block** (NFS sector 1, i.e. offset 0x100 into the
  partition):
  - Bytes 0x00-0x03: `AFS0` identifier
  - Bytes 0x04-0x13: disc title (10 chars, space-padded)
  - Bytes 0x14-0x15: number of tracks
  - Bytes 0x16-0x18: total disc sectors (3 bytes)
  - Byte 0x19: partitions (usually 1)
  - Bytes 0x1A-0x1B: sectors per track
  - Byte 0x1C: sectors per bitmap
  - Bytes 0x1F-0x21: root directory SIN (Sector Identification Number)
  - Bytes 0x22-0x23: initialisation date
- **Allocation maps** use `JesMap` signature (6 bytes) followed by sector
  group entries (3-byte address + 2-byte count, 5 bytes each)
- **Directories**: up to 26 sectors (0x1A00 bytes), linked-list entries of
  26 bytes each

### Available Disc Images

#### Blank ADFS images (`scripts/adfs-disc-tools/`)

The `adfs-disc-tools` package (`scripts/adfs-disc-tools/`) bundles 22 blank,
pre-formatted ADFS hard disc images (2 MB to 512 MB) from
[Jon Ripley's BBC Micro Hard Drives page](https://jonripley.com/8bit/HardDrives/).

CLI usage (from `scripts/adfs-disc-tools/`):

```bash
uv run adfs-disc-tools list-sizes
uv run adfs-disc-tools create-image 16 /tmp/l3fs-data.dat
```

Library usage:

```python
from pathlib import Path
from adfs_disc_tools import extract_blank_adfs_image
extract_blank_adfs_image(Path("/tmp/l3fs-data.dat"), size_mb=16)
```

Available sizes: 2, 4, 8, 16, 20, 24, 32, 40, 48, 56, 64, 80, 96, 100,
128, 192, 200, 256, 300, 320, 400, 512 MB.

These blank images are ADFS-formatted but still need an AFS0 partition
(WFSINIT, or `oaknut-disc afs init`).

#### Beebium test assets (`tests/assets/scsi/`, `tests/assets/discs/`)

| File | Description |
|------|-------------|
| `scsi/scsi0.dat`, `scsi/scsi0.dsc` | BeebEm ADFS-formatted SCSI image (~10 MB) with sample files. Used by existing C++ integration tests. |
| `scsi/blank-8mb.dat`, `scsi/blank-8mb.dsc` | Blank 8 MB ADFS-formatted SCSI image, a starting point for WFSINIT. |
| `scsi/wfsinit.ssd` | WFSINIT on a DFS floppy (see also `scripts/wfsinit/`). |
| `scsi/L3FS-KL.adl` | ADFS floppy that autoboots into a running file server; used by `integration_tests/l3fs/tests/test_l3fs_floppy_econet.py`. |
| `discs/FS3v126.ssd` | The L3FS v1.26 code on a DFS floppy. |
| `discs/l3server.adl` | ADFS floppy containing the L3FS *code* (not a data disc). |

### Boot Disc

The L3FS v1.26 code is the `FS3v126` executable, on the `FS3v126.ssd` DFS
floppy (`tests/assets/discs/FS3v126.ssd`) and inside the bundled SCSI image.
From the floppy it is started with `*RUN FS3v126`; the code relocates itself to
the 65C02 parasite processor.


### Why v1.26

`FS3v126` is not an Acorn release. It is a third-party build by mmbeeb
(`https://github.com/mmbeeb/L3V126`), produced from the v1.06 source updated
to v1.24 with further changes, and it runs as a disc executable rather than a
sideways ROM. It is used here because it is the only Level 3 file server
version whose User Port real-time-clock dongle path handles 21st-century
dates, which is exactly what the `acorn-rtc` extension (SAF3019P emulation)
needs to exercise. Per the mmbeeb README, the time/date functions "now handle
21st century dates", and the single binary tests for the dongle first, falls
back to OSWORD 14 (an onboard RTC), then to manual entry.

None of the alternatives serve this purpose:

- Acorn originals v0.90 to v1.24 store a 4-bit year offset from 1981, so the
  dongle covers 1981-1996 only.
- J.G. Harston's Y2K patches sidestep the dongle: v0.92 is assembled with no
  dongle code at all, and v1.25 never writes the dongle, reading the Master's
  onboard RTC via OSWORD 14 instead.
- v1.31/v1.33 write a 7-bit year into alarm register 1, which has only 5 data
  bits on the SAF3019P, so years from 2001 wrap back into 1981-2000 on read.

v1.26 instead stores the absolute two-digit year in alarm register 7 (the
7-bit minute alarm) and moves dongle detection to register 5, giving
1981-2099 with a working dongle round trip. The `acorn-rtc` extension
implements this as the `7bit-year-in-r7` register layout, and
`tests/test_saf3019p_v126.cpp` replicates v1.26's exact CBUS byte sequences
from `Uade04.asm`. The register-7 year convention is unique to v1.26: a
dongle written by any other version is not readable by it, and vice versa.
See `docs/FileServer-RTC-and-Timekeeping.md` and `docs/acorn-user-port-rtc.md`.

A note on naming. I very much dislike the all-too-common community practice
of extending, or worse, inserting into, the original vendor's version numbers
with unofficial modifications. I much prefer that people use something like a
personal three-letter suffix, L3FSv106MMX rather than inventing L3FSv126.
Invented version numbers make the real history incredibly difficult to
follow, especially if you were not there at the time and lack the tribal
knowledge of Acorn culture.

## Where to Get WFSINIT

Several sources exist:

1. **BeebMaster's L3Utils3**: `https://www.beebmaster.co.uk/Downloads/L3Utils3.zip`
   - Contains WFSINIT v1.7 (2020), compatible with ADFS 1.33 and 1.53
   - Available as a single ADFS disc image (`L3Utils3.adf`)
   - Also contains Library, Library1, and Utils directories needed for
     client stations

2. **JGH's mdfs.net**: `http://mdfs.net/Apps/Networking/FServers/`
   - Updated WFSINIT versions tweaked for non-SCSI drives (IDE, GoMMC)
   - File server documentation and AFS0 format specification

3. **Stardot forum threads**:
   - `https://stardot.org.uk/forums/viewtopic.php?t=27782` — Setting up L3FS
     in BeebEm, step-by-step walkthrough
   - `https://stardot.org.uk/forums/viewtopic.php?t=28164` — WFSINIT with IDE
     discs, memory limits, geometry parameters

### WFSINIT Limitations

- Assumes the disc has been **compacted** (all free space contiguous)
- On a BBC Model B, memory limits initialisation to ~260MB (64 bytes per MB
  for the bitmap)
- Original version fails with large IDE/CF discs; JGH's tweaked version
  handles larger capacities
- For SCSI, disc geometry is auto-detected; for IDE, it must be entered
  manually


## File Server Startup Sequence

The bundled image runs this sequence unattended (its `!BOOT` chains
`StartFS`). Started by hand, once the SCSI disc is initialised:

1. Select DFS and load the file server: `*DISC`, then `*RUN FS3v126`
2. The code transfers to the 65C02 parasite
3. On the parasite, the FS:
   - Detects the RTC dongle (or prompts for the date if there is none)
   - Reads the SCSI disc bitmap (can take minutes for large discs)
   - Prompts for the number of drives
   - Prompts for a command (`S` to start) and the station count
   - Displays "Starting - Ready"

### First-Time Configuration (from another station)

After the file server is running, from a client station:

```
*I AM SYST
*PASS "" <password>
*CDIR <username>
*SETFREE <username> <bytes>
```


## SUPERFORM: SCSI Disc Formatting

Before WFSINIT can initialise the L3FS partition, the SCSI disc must be
ADFS-formatted. The BeebEm scsi0.dat image contains Hugo's SUPERFORM utility,
which handles low-level formatting of SCSI drives. For emulated SCSI, ADFS
formatting with `*FORM` or SUPERFORM creates the free space map that WFSINIT
then partitions.


## Tests

### L3FS Econet Tests (`integration_tests/l3fs/`)

Slow tests (run with `pytest -m slow`) that launch a file server and a client
station over AUN on one host and check that the client can log on.
`test_l3fs_econet.py` builds a SCSI image with `oaknut-disc` and starts the
server by hand; `test_l3fs_floppy_econet.py` uses the self-starting
`L3FS-KL.adl` floppy.

### Multi-client File Server Test (`clients/beebium-python-client/tests/test_aun_multiclient_fileserver.py`)

Launches the bundled `model-b-l3fs-aun` preset as station 254 and two client
stations (80 and 81) on one host, with explicit `map=` entries and no map
file, and checks that both log on and catalogue the root (the regression test
for #149).

### L3FS Clock Tests (`integration_tests/l3fs-clock/`)

These tests boot the L3FS to verify RTC polling timing. They use:

- `conftest.py`: pytest fixtures; the `FS3v126.ssd` path is configurable via
  the `L3FS_SSD` environment variable
- `test_l3fs_clock_update.py`: monitors RTC RDDONG calls via the gRPC
  WatchActivity stream

These tests exercise the RTC path but do not test Econet networking — the
file server starts but no clients connect.

### Unit Tests (`tests/test_saf3019p_v126.cpp`)

Validates SAF3019P emulation against exact byte sequences from the L3v126
`Uade04.asm` source. Tests dongle detection, RDDONG/WRDONG operations, and the
V126 7-bit year layout.

### Econet File Server Tests (`tests/test_econet_fileserver.cpp`)

Integration tests for Econet communication with an external file server (in
BeebEm, real hardware, or another Beebium instance). They skip unless the
`BEEBIUM_FILESERVER` environment variable names one, as `net.stn:ip:port`
(e.g. `0.254:127.0.0.1:32768`).

### Econet Boot Tests (`tests/test_boot_econet.cpp`)

Boot tests with Econet fitted, verifying NFS ROM loading.


## References

- `docs/FileServer-RTC-and-Timekeeping.md` — RTC dongle and timekeeping
- `docs/acorn-user-port-rtc.md` — SAF3019P hardware details
- `docs/networking.md` — Econet transports, AUN map file and discovery
- `docs/deployment.md`: bundled discs and machine directories
- AFS0 format: `http://mdfs.net/Docs/Comp/Disk/Format/AFS0`
- BeebMaster L3 setup: `https://www.beebmaster.co.uk/Econet/Level3.html`
- BeebMaster disc structure PDF: `https://www.beebmaster.co.uk/Downloads/Understanding%20the%20Acorn%20Level%203%20File%20Server%20Structure.pdf`
- Stardot L3FS in emulators: `https://stardot.org.uk/forums/viewtopic.php?t=27782`
- Stardot WFSINIT with IDE: `https://stardot.org.uk/forums/viewtopic.php?t=28164`
- L3FS v1.26 source: `https://github.com/mmbeeb/L3V126`
