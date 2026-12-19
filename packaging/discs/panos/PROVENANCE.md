# Panos 1.40: provenance

Panos is the operating system Acorn supplied with the 32016 Second Processor.
Beebium ships it twice: as its seven floppies, in the disc library, and
installed on a hard disc, in the `model-b-plus-32016-copro` preset. Both are
redistributed by the decision of Beebium's owner, Robert Smallshire
(2026-12-19).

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
