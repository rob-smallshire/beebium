# Panos 1.40: provenance

Panos is the operating system Acorn supplied with the 32016 Second Processor.
Beebium ships it three times: as its seven floppies, in the disc library, and
installed on two hard discs, the 30 MB one in the `model-b-plus-32016-copro`
preset and the Cambridge Workstation's 20 MB one in the `model-b-plus-acw-32016`
preset. Panos is
Copyright Acorn Computers.

## The floppies

`discs/library/panos-1_40-disc-1-startup-and-utilities.dsd` to
`panos-1_40-disc-7-welcome.dsd` are the discs of a Panos 1.4 Upgrade Kit,
archived by VectorEyes in March 2026
(<https://archive.org/details/panos-14-upgrade-kit>): Acorn DFS, 80 tracks,
double-sided. The archive has Greaseweazle flux captures of the original
floppies, HFE images converted from them, and notes on how they were checked.
Its HFE images were decoded to DSD with Greaseweazle
(`--format acorn.dfs.ds80`): all 1,600 sectors of each disc were read, with no
errors. The archive's notes say that disc 7's flux has recoverable errors. Each
disc's sidecar has its SHA-1.

The images therefore have the originals' layout, cycle numbers and boot options.
Only the first sides of disc 1 and disc 3 have boot option 3 (`*EXEC`).

They were compared with the B-Em emulator's `Pan141.dsd` to `Pan147.dsd`, which
David Banks added to that project in February 2017, on 2026-12-19. The same 106
files are on both, with the same load and execution addresses and the same
contents, but for one character: the comment in disc 1's `!Boot` says version
1.10/01-01 on the kit's disc and 1.40/01-01 on B-Em's. B-Em's files are in turn
the same as those in J.G. Harston's extracted copy of the discs (mdfs.net,
downloaded 2026-12-19).

## The hard disc

`discs/library/panos-1_40-winchester-30mb.dat` was made once, on 2026-12-19, by
`../build-panos-image.py`, which installs the seven floppies on a blank disc by
typing the commands that Acorn's Cambridge Co-Processor User Guide gives. It has
no sidecar, because the library has no kind for hard discs.

| | |
|-|-|
| Image SHA-256 | `b09f6f8f5ca75b220a0e893ea0536d3c13cc43eec79c928ccad86e67877b0cf1` |
| `.dsc` SHA-256 | `dcc10cf20310c94bb4a1e6606796432b76c65d8d4fcd5836023c84e187fca720` |
| Size | 32,440,320 bytes: 640 cylinders, 6 heads, 33 sectors a track |
| Format | Acorn ADFS, title "Panos 1.40", boot option 0, no `!Boot`; 91 files |

- **The drive** is the Acorn Winchester Disc 130's, a Rodime RO203E. The sources
  for its geometry are thin, and one, a draft table, gives 32 sectors a track.
  33 is what Beebium's hard discs have.
- **The date** in the machine was set to 1 December 1986, after the last date on
  the floppies' files. The files that the installer copies exactly keep their
  own dates. LISP, the Welcome programs and the compiled test programs have the
  date of the installation.
- **The floppies it was made from** were B-Em's images, which the library had
  then. Nothing that the installer copies differs on the kit's discs. The program
  was run with those too: the same 91 files, with the same contents but for the
  compile time in two object files, and dates up to about ten seconds apart.
- **Running the program again** with the same floppies gives the same 91 files with the same contents,
  but for the time in a compiled file or two, and dates a few hundredths of a
  second apart, so the image's hash differs.

### What was checked

- 85 of the 91 files are byte-identical to files on the floppies. The other six
  are the object files and programs that the FORTRAN, Pascal and C discs' checks
  compile in `$.PanosTests`; each program printed its greeting.
- All 91 are also in J.G. Harston's archived installation of Panos 1.40
  (`PanSyst14.zip`, mdfs.net), and 87 are identical there. His `!Panos` is the
  floppies' version for the Econet, where this disc has the one for ADFS, and
  the three object files contain the time they were compiled. His has 24 more
  files, which the installer does not put there.
- The installer reported two errors, both expected: disc 5 (C) has copies of
  `LLbe-rif` and `pas-lib`, which disc 4 (Pascal) had already installed. They
  are the same files, and the installer carries on.

### Where the procedure differs from the User Guide

Section 3.4 says to press RETURN after changing disc 1 for disc 2. Disc 1's own
closing text says to give the `Install` command again, and the program does
that.

## The Workstation's hard disc

`discs/library/panos-1_40-winchester-20mb.dat` was made on 2026-12-25 by the
same program, from the kit's floppies, with the options for the Cambridge
Workstation (ACW 443):

    build-panos-image.py WORK_DIRPATH --image-id panos-1_40-winchester-20mb \
        --geometry 615x4x33 --adfs acorn-adfs_1_30.rom --tube=--tube-acw-32016

| | |
|-|-|
| Image SHA-256 | `6b07f43abc7c67eefbec9d322179e5c215bbb44b9c8ff0dc3fc1043a1bfff823` |
| `.dsc` SHA-256 | `0865a09b90703bba5b6ca2bb46aaa95a44c173bdf76cd4b97fe1c8ed0f9083be` |
| Size | 20,782,080 bytes: 615 cylinders, 4 heads, 33 sectors a track |
| Format | Acorn ADFS, title "Panos 1.40", boot option 0, no `!Boot`; 91 files |

- **The drive** is the Workstation's, an Adaptec ACB-4000 with an NEC 5126,
  formatted with 615 cylinders, as the service manual's formatting
  instructions give (p131; its specification says 612, p110). The facts are
  in `docs/discussion/acw-32016-board.md`, "The machine around the board".
- **The `.dsc`** is the one oaknut wrote, with its last two bytes, the landing
  zone and the step rate code, changed by hand from 0 and 1 to the manual's
  49 and 2 (hex `31 02`). ADFS reads them through MODE SENSE; nothing in
  Beebium uses them.
- **The machine** was the Workstation's: its 32016 board at 10 MHz with 4 MB
  and a wait state, and ADFS 1.30, the version it shipped with, which has the
  floppy driver that 1.40 lacks. Every check passed, as on the 30 MB disc,
  and the same two copy errors were reported.
- **Against the 30 MB disc** (`oaknut-disc compare`): the same 91 files with
  the same contents but for the compile time in three object files in
  `$.PanosTests`, and the dates of 46 files that Panos wrote.
