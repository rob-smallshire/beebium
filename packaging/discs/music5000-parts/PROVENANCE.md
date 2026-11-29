# Music 5000 discs: provenance

The disc images here are the originals, committed byte for byte as
downloaded: the Music 5000 System Disk, and the Amplinex cover discs that
the `model-b-plus-128k-music-5000` preset carries in its library.
`../build-music5000-discs.sh` builds the bundled masters from them: the
tarball `discs/library/hybrid-music-5000-system-4.tar.xz`, holding the system
disc alone, which ships inside the preset and in the built-in disc library;
the seventeen Amplinex images committed plain beside their sidecars under
`discs/preset-libraries/model-b-plus-128k-music-5000/`, which ship in the
preset's own library; and the two ROM images taken from the system disc
(`roms/hybrid-ample_1_00.rom` and `roms/hybrid-anhf.rom`), which ship in the
server's ROM directory with every other ROM.

They are redistributed here by the decision of Beebium's owner, Robert
Smallshire (2026-10-26).

## The source

Both come from Colin Fraser's Hybrid Music System page,
http://www.colinfraser.com/m5000/m5000.htm, fetched 2026-10-26. That page
says of its disc images:

> Please note these disk images are provided for educational use only.
> If you are the original copyright owner of any of the files on these disks,
> and you do not wish them to be distributed, let me know and I'll take the
> files down.

The software on them is (c) 1986 Hybrid Technology Ltd (AMPLE, Studio 5000)
and the Amplinex contributors (Amplinex, published by Amplinex from 1987).

## M5000-4.ssd: the Music 5000 System Disk

| | |
|-|-|
| Download | http://www.colinfraser.com/m5000/disks/M5000-4.zip |
| Zip SHA-256 | `5fd745eaf0bdf273957eca22477797f4a5a8ded0fc342fdd4ab1ff0a2c21bf5e` |
| Image | `M5000-4.ssd`, the zip's only member (dated 2007-01-07), 106496 bytes |
| Image SHA-256 | `d60ccb5a211d73c12c60617a3ac0aabf178f4d193e417a191c96af435959979d` |
| Format | Acorn DFS, single-sided 80 track, stored truncated after its last used sector; no title; 28 files; boot option 0 |

Colin Fraser's description: "Music 5000 System Disk. Includes M2000 and
M4000 modules, and patched ROM image. If you SHIFT+BREAK this disk on a
Master, it checks for the AMPLE ROM in sideways slot 4, and if not found,
loads both the AMPLE ROM image, and AMPLE Nucleus Help File ROM. A further
SHIFT+BREAK then loads the AMPLE Studio system. If you use real ROMs, you may
want to replace the !BOOT file with 'runner' which is the normal AMPLE !BOOT
script. If you don't have a Music 4000 or 2000, you can edit 'runner' so
modules M2 and M4 don't INSTALL, saving memory."

Its catalogue:

| Directory | Files |
|-----------|-------|
| `$` | `!BOOT` (the sideways RAM loader), `runner` (AMPLE Studio's start-up script), `ANHF` (the AMPLE Nucleus Help File ROM image), pieces `pavane`, `concert`, `ppach`, `rmix1`, `rmix2`, `kins1`, `kins2`, and `jukebox` |
| `R` | `AMPLE` (the AMPLE Nucleus ROM image) |
| `M` | Studio 5000 modules: `STAFF`, `REC`, `PAD`, `MIX`, `MENU`, `M5`, `M4`, `M2`, `KFX`, `INT`, `INS1`, `FX1A`, `EW`, `ATOS` |
| `C` | `PREPARE`, `CLOSE` |

### What the build changes

`hybrid-music-5000-system-4.ssd` is `M5000-4.ssd` with two changes, made with
oaknut-disc 13.6.1 (pinned in the script) so they are reproducible from the
original:

1. `$.!BOOT` is replaced by a copy of `$.runner` without its `"M4" INSTALL`
   line. This follows Colin Fraser's own advice above. With the ROMs fitted
   the loader is not needed. The M4 module serves the Music 4000 keyboard: it
   polls the user port and hangs without the keyboard, which is what Chris
   Jordan described on Stardot. Beebium fits no Music 4000 (a future
   user-port extension for it could change that). The M2 (Music 2000)
   module loads harmlessly and is kept. The new `!BOOT` has `runner`'s load
   and exec addresses (`&00000000`, `&0003FFFF`) and is 196 bytes.

   ```
   oaknut-disc cat  <image>:$.runner > runner
   (runner without the line "M4" INSTALL<CR>) > boot
   oaknut-disc rm   <image>:$.!BOOT
   oaknut-disc put  <image>:$.!BOOT boot --load 0x00000000 --exec 0x0003FFFF --meta-format none
   ```

2. The boot option is set to 3 (`*EXEC`), so Shift-Break, or a power-on
   with auto-boot, runs it. The original is 0, so Shift-Break does nothing.

   ```
   oaknut-disc opt <image> EXEC
   ```

Every other file is byte-identical to the original. The image differs from the
original only in catalogue sectors 0 and 1 and the new `!BOOT`'s data sector,
and in two effects of oaknut writing the image:

- the empty disc title is stored as spaces rather than NULs;
- the image is written at its full 80-track size (204800 bytes), padded with
  zeros.

### The ROM images

Copied from the original disc with `oaknut-disc get <image>:<file> <rom>
--meta-format none`:

| Bundled as (in `roms/`) | From | Size | ROM type byte | Title |
|------------|------|------|---------------|-------|
| `hybrid-ample_1_00.rom` | `R.AMPLE` (load and exec `&8000`) | 16384 | `&C2` (service and language) | `AMPLE`; reports "AMPLE Nucleus V1.00 (C) 1986 Hybrid Technology" |
| `hybrid-anhf.rom` | `$.ANHF`, 16383 bytes, plus one `&FF` | 16384 | `&82` (service) | `ANHF` (the AMPLE Nucleus Help File) |

`hybrid-ample_1_00.rom` is the file byte for byte. `$.ANHF` was saved as
`&3FFF` bytes, one short of the 16 KiB EPROM, so the build appends one `&FF`
(an erased EPROM byte) to make `hybrid-anhf.rom` a full 16 KiB image; a
short image draws a warning when it is fitted.

Colin Fraser describes the AMPLE image as a "patched ROM image"; what the
patch is, is not documented there.

The preset fits them as sideways ROM in slots 4 and 5, where the original
loader would have put them on a Master, so the B+ 128K's own sideways RAM
banks stay free for AMPLE.

## anex0102.dsd: Amplinex 001 and 002

| | |
|-|-|
| Download | http://www.colinfraser.com/m5000/disks/anex0102.zip |
| Zip SHA-256 | `48df3e09c8519b24f0af7df486ec5afe092a83b0070f4428cd84c46e7ab7ea6d` |
| Image | `anex0102.dsd`, the zip's only member (dated 1999-08-14), 326144 bytes |
| Image SHA-256 | `3433a63ebd66d367c3cbe2f494b6a415ed1784dbe1749f3c5a891bd5e8790356` |
| Format | Acorn DFS, double-sided 80 track (interleaved), boot option 0 on both sides |

Amplinex (AMPLE Information Exchange) was a disc magazine for Music 5000 users.
This image was first bundled unchanged as `amplinex-001-002.dsd`; the split
described under "The Amplinex issues" below now makes `amplinex_001.ssd` and
`amplinex_002.ssd` from it instead.

Side 0, "AMPLINEX 001":

| Directory | Files |
|-----------|-------|
| `$` | `VIOLA4`, `TOBLIN`, `SURVEY`, `RADIO`, `KBGATE`, `INDEX`, `CONCERT`, `CLARIN`, `BYSTAND`, `BELL4`, `AMPLINX`, `ALIEN` |
| `A` | `UTILS2`, `UTILS1`, `SV`, `QUEST1`, `NEWS1`-`NEWS4`, `INTRO1`-`INTRO5`, `HINTS1`, `FEAT1`-`FEAT3`, `ADS1` |

Side 1, "AMPLINEX 002" (as `*CAT 3` shows it):

| Directory | Files |
|-----------|-------|
| `$` | `ACTDEMO`, `AMPLINX`, `ASD`, `ASDDEMO`, `CANTATA`, `DRIP`, `ELITE`, `FYER`, `NITRAWL`, `OBOE`, `PAVANE`, `QWERTY`, `SKY`, `STORM`, `TERRACB`, `WHALE`, `YES` |
| `A` | `FEAT1`-`FEAT3`, `HINTS1`, `INTRO1`-`INTRO5`, `NEWS1`-`NEWS3`, `QUEST1`, `UTILS1` (and possibly more below the first screen of the listing) |

On side 0 the pieces, AMPLE programs saved with exec address `&30100`, are
`ALIEN`, `AMPLINX`, `BYSTAND`, `CONCERT` and `TOBLIN`. Files such as `VIOLA4`,
`BELL4` and `CLARIN` are instrument definitions, and `INDEX` is a
supplementary index to the Music 5000 User Guide.

## The Amplinex issues: anex*.dsd

All sixteen issues of Amplinex, and its music compilation, come from the same
page, http://www.colinfraser.com/m5000/disks/<name>.zip, fetched 2026-11-29
by Beebium's owner; the images are committed as downloaded. Every image is an
interleaved double-sided 80-track DFS disc stored truncated after its last
used sector, with boot option 0 on both sides. Each side has its own DFS title.

| Image | Image SHA-256 | Side 0 | Side 2 (drive 2) |
|-|-|-|-|
| `anex0102.dsd` | `3433a63ebd66d367c3cbe2f494b6a415ed1784dbe1749f3c5a891bd5e8790356` | AMPLINEX 001, 30 files | AMPLINEX 002, 31 files |
| `anex0304.dsd` | `eac97584c8cc1a28c5d46b4c889ec0be451ad9cfc1dee795b0cd4b24212aebb2` | AMPLINEX 003, 31 | AMPLINEX 004, 31 |
| `anex05.dsd` | `544e074265f7f393be9bf3397efe06a93e772f623c0606bf4f514d8e12a20141` | AMPLINEX 005, 31 | AMPLINEX 005, 17 |
| `anex06.dsd` | `85d85ae3b8d1443b7e8811c2f723cadb00a3c476cb3beefa2376489c00d3584f` | AMPLINEX 006, 31 | MUSIC 006, 19 |
| `anex0708.dsd` | `4ca77191da91bac22d6ad03f95d2d6ac1cf3e0f477f8eba1d70e5b1c241f94bb` | AMPLINEX 007, 30 | AMPLINEX 008, 27 |
| `anex09.dsd` | `0f0cec8f9601852539b6af949ccdbca19880a1700a664462339dccd000283067` | AMPLINEX 009, 31 | MUSIC 009, 18 |
| `anex1012.dsd` | `589fcdbeb8b94893ea5e684338b1869c23254b1fc79c47795443daf771c073fd` | AMPLINEX 010, 30 | AMPLINEX 012, 31 |
| `anex11.dsd` | `1fce17d11a7d871ab3b0a13d8ff682d8090ffb9e91a903c64cc6c4f3ef29fa70` | AMPLINEX 011, 31 | UTILITY 011, 6 |
| `anex13.dsd` | `c94de09727e8a56702bd59ff58c25e33a74ceb1d9ea1fa6f85af15acb66eb08a` | AMPLINEX 013, 31 | MUSIC 13, 18 |
| `anex1415.dsd` | `b697b0fc2bbb2e4226f30530c827c3b2db3e77413add7d555d6a430f7dca2bcb` | AMPLINEX 014, 31 | AMPLINEX 015, 31 |
| `anex16.dsd` | `265d23d610e03ed1e72c400a25933cfca2a08366bcf7202b6430f2c2794cc065` | AMPLINEX 016, 31 | AMPLINEX 016, 0 |
| `anex1-5m.dsd` | `0ca6e3c7fbb20d49dfa32dce5b079c457a724bef4f72c54510c3395696433470` | MUSIC 123, 27 | MUSIC 45, 18 |

Issue 001's menu program dates it September 1987; the other issues carry no
date in that form.

### What the build makes of them

One library item per issue, under `discs/preset-libraries/model-b-plus-128k-music-5000/`,
each with its sidecar:

- A **double-issue image** (`anex0102`, `anex0304`, `anex0708`, `anex1012`,
  `anex1415`) carries one issue per side, so it is split into two
  single-sided images, `amplinex_<issue>.ssd`, each a fresh 80-track SSD
  created by oaknut-disc with the side's own title, into which every DFS
  directory of that side is copied:

  ```
  oaknut-disc create amplinex_002.ssd --title "$(oaknut-disc title source.dsd::2)"
  for each directory D that `oaknut-disc ls source.dsd::2` lists:
      oaknut-disc cp 'source.dsd::2.D.*' 'amplinex_002.ssd:D/'
  ```

  (side 0 is `source.dsd:D.*`). The split was checked entry by entry: every
  directory's catalogue, with load, exec, length and lock, and every file's
  bytes are identical to the source side, and two runs produce identical
  images. The copies lay the files out afresh, so the sector layout and free
  space differ from the original; nothing a program reads does.
- A **single-issue image** (`anex05`, `anex06`, `anex09`, `anex11`, `anex13`,
  `anex16`) uses its second side for the same issue, so it is kept
  double-sided and unchanged as `amplinex_<issue>.dsd`.
- `anex1-5m.dsd`, the compilation of the pieces from issues 1 to 5, is kept
  unchanged as `amplinex-music_001-005.dsd`.

The earlier `amplinex-001-002.dsd` in the disc library, the unchanged
double-issue image, is retired by the split.
