# Getting Started with the Coprocessors

How to do the first things with each second processor Beebium ships: start a
machine with one fitted, get to BASIC in it, load and run a program, run the
software Acorn supplied with it, and get out again. The hardware, the
coprocessor contract and the debugger are in `tube-subsystem.md`; this document
is the user's path through them.

Everything below was checked on the presets named, through the Python client,
and the banner and prompt texts are what the machines printed.

## The presets

A coprocessor is an extension on the Tube, fitted at launch like any other
hardware; a running machine is never changed. The quickest way to one is a
system preset:

| Preset | Machine | Coprocessor | Language ROMs fitted |
|---|---|---|---|
| `model-b-disc-65c02-copro` | Model B, 1770 DFS | 6502 Second Processor, 3 MHz | BASIC II (slot 15), Hi-BASIC 3 (slot 13) |
| `model-b-plus-128k-65c02-copro` | B+ 128K | 6502 Second Processor, 3 MHz | BASIC II (slot 15), Hi-BASIC 3 (slot 9) |
| `model-b-plus-128k-65c102-copro` | B+ 128K | 65C102 Co-processor, 4 MHz | BASIC II (slot 15), Hi-BASIC 4.01 (slot 9) |
| `model-b-integra-b-disc-65c02-copro` | Model B with Integra-B | 6502 Second Processor, 3 MHz | BASIC II (slot 3), Hi-BASIC 3 (slot 2) |
| `master-128-65c102-copro` | Master 128, MOS 3.20 | 65C102 Co-processor, 4 MHz, internal Tube | BASIC IV (bank 12), Hi-BASIC 4.01 (bank 8) |
| `model-b-disc-aes-copro` | Model B, ADFS 1.30 and 1770 DFS | ARM Evaluation System, ARM1 at 6.67 MHz, 4 MB | BASIC II |
| `master-128-aes-copro` | Master 128, MOS 3.20 | ARM Evaluation System, external Tube | BASIC IV |
| `model-b-plus-32016-copro` | Model B+ 64K, ADFS 1.40 (slot 11) above 1770 DFS 2.26 (slot 9) | Acorn 32016 Second Processor, NS32016 at 6 MHz, 1 MB, Pandora V2.00, with Panos 1.40 on a 30 MB hard disc | BASIC II |
| `model-b-plus-large-32016-copro` | Model B+ 64K, ADFS 1.30 (slot 11) above 1770 DFS 2.26 (slot 9) | The Cambridge Workstation's Large 32016 Second Processor, NS32016 at 10 MHz, 4 MB, Pandora V2.00, with the same Panos disc | BASIC II |

From the command line:

```
beebium-model-b start --preset model-b-disc-65c02-copro
beebium-master-128 start --preset master-128-aes-copro
```

In the macOS and Linux apps the same presets are in the New Machine window's
preset library. A coprocessor can also be added
to any machine of your own with `--tube-65c02`, `--tube-65c102`, `--tube-aes`
or `--tube-32016`
(`cli.md`), or in New Machine's Tube step.

## Discs from the library

The software Acorn supplied with the coprocessors is in Beebium's library, and
each item is offered only on a machine that can use it: the 65C102 support disc
needs a 6502-family second processor and DFS, the ARM Evaluation System discs
need the AES and ADFS. In the apps an empty drive's menu in the Storage sidebar
has a Library entry beside Browse listing what this machine can take. From the
command line a library id goes wherever a disc path goes:

```
beebium-model-b list-library --preset model-b-disc-65c02-copro
beebium-model-b start --preset model-b-disc-65c02-copro --floppy 0:acorn-65c102-turbo-support-disc
beebium-model-b start --preset model-b-disc-aes-copro --floppy 0:acorn-aes-disc-3-basic-and-utilities-2
```

A borrowed floppy is your own working copy, kept between runs; the master stays
read-only.

## The 6502 Second Processor and the 65C102 Co-processor

### Where BASIC runs

The machine boots to its ordinary BASIC, in the host, exactly as without a
coprocessor; the banner's first line shows the second processor is there:

```
Acorn TUBE 6502 64K                    (6502 Second Processor)
Acorn TUBE 65C102 Co-Processor         (65C102 Co-processor)
Acorn 1770 DFS

BASIC
>
```

Whatever language is selected is copied across the Tube and runs in the
coprocessor, with the host left to serve the screen, keyboard and filing
system. Since the host's BASIC was assembled for the host's memory map it runs
in the coprocessor with the same `HIMEM`, 32768. Hi-BASIC is the same BASIC
assembled for the coprocessor, with `HIMEM` at &B800, so a program has about 44K
rather than about 30K. Each preset fits the right one below the host's BASIC:
Hi-BASIC 3 (BASIC II) with the 6502 Second Processor, Hi-BASIC 4.01 (BASIC IV)
with the 65C102.

### Selecting Hi-BASIC

The Hi-BASIC ROM is a language only and has no command of its own. Select it by
its slot with `*FX142`; the slot for each preset is in the table above and in the
preset's description:

```
>*FX142,13
BASIC
>PRINT HIMEM
     47104
```

`*BASIC` goes back to the host's BASIC, which is the highest-numbered BASIC
fitted, and so always the default at Break. A program saved from one BASIC
loads in the other.

### Loading and running a program

Nothing changes: the host's filing system is reached through the Tube, so
`LOAD`, `CHAIN`, `SAVE` and `*CAT` work on the discs in the drives as they do
without a coprocessor, from either BASIC. A program that pokes the screen
directly or depends on the host's memory map will not find it; the reference
machine's `*FX` and `OS` calls all do.

### The 65C102 Co-processor Support Disc

Acorn's Master Turbo came with one disc, library id
`acorn-65c102-turbo-support-disc`, and it serves the external 6502 Second
Processor too (both coprocessor kinds, DFS needed). On a Master, whose ADFS is
the filing system at Break, type `*DISC` first; do not Shift-Break with this DFS
disc in the drive, since the Master then starts an ADFS boot from it and never
reaches the prompt.

- `*HIbasic` runs Hi-BASIC 4.01 from the disc into the coprocessor: `PRINT
  HIMEM` gives 47104 and `REPORT` gives BASIC IV's "(C)1984 Acorn".
- `*HIedit` runs Hi-EDIT, Acorn's Edit relocated for the coprocessor; Edit's
  status line comes up, "Insert TAB cols Original".
- `*Buffer` installs a printer buffer in the host at &DD00 on a Master, taking
  over the buffer vectors; it prints nothing. On a Model B it installs nothing
  and returns quietly.

### Getting out

Break resets both processors and comes back to the host's BASIC; Ctrl-Break
does the same with a cold start. On a Master, `*CONFIGURE NoTube` then
Ctrl-Break runs the machine with the Tube switched off until `*CONFIGURE Tube`.
On the other models, use the ordinary preset for the model or take the
`--tube-` option out of your own configuration.

## The ARM Evaluation System

### The A* prompt

The AES preset boots into the ARM's Executive, which reports its memory and
gives its own prompt:

```
ARM Second Processor 4096K
Acorn ADFS
BASIC
A*
```

The `A*` prompt is the AES command line. Star commands go to the host
(`*CAT`, `*DIR`, `*TYPE README`), and anything else is the name of an ARM
program on the current disc, run directly. On the Model B preset ADFS is the
filing system at boot because the AES discs are ADFS; `*DISC` switches to DFS
for ordinary BBC discs and `*ADFS` back. The Master's ADFS needs no switch.

### The six discs

Acorn's six ARM Evaluation System discs are in the library, each a 640K ADFS
L-format image, offered on either AES preset. All have boot option 0, so
Shift-Break does not run them; insert one in drive 0, `*MOUNT 0` if the
floppy's root is not already the current directory, and `*TYPE README` reads
its own description. What each runs
from the floppy without any setup:

| Library id | Contents | Try |
|---|---|---|
| `acorn-aes-disc-1-twin-and-assemblers` | Twin editor, AAsm and ObjAsm assemblers | `AAsm` prints "ARM stand alone Macro Assembler Version 1.01" and `Action:` |
| `acorn-aes-disc-2-utilities-1` | Twelve utilities: LS, COMPARE, grope, DATE ... | `LS` catalogues the disc in two columns |
| `acorn-aes-disc-3-basic-and-utilities-2` | ARM BASIC, DeBug, the FPE, the linker | `AB` gives "ARM BBC Basic V version 1.00", then `PRINT 6*7` |
| `acorn-aes-disc-4-cambridge-lisp` | Cambridge LISP | `lisp`, then `(plus 2 3)` answers `Value:5` |
| `acorn-aes-disc-5-prolog` | Prolog-X 4.011 | `prologX zap_out`, then queries at `?-` |
| `acorn-aes-disc-6-fortran-77` | FORTRAN 77 compiler and run-time | Read its README: a compile needs `link` from Disc 3 beside it, so a Winchester layout or the files copied together |

### ARM BASIC

`AB` from the `A*` prompt is BBC BASIC V in the ARM, with the `>` prompt and the
host's filing system for `LOAD`, `CHAIN` and `SAVE`, as above. Break returns
the machine to the `A*` prompt.

### Getting out

Break resets both processors and returns to the Executive banner and `A*`. To
run the machine with the AES switched off, use the ordinary preset for the
model, or take `--tube-aes` out of your own configuration.

## The Acorn 32016 Second Processor

Two 32016 boards are available: the co-processor below (`--tube-32016`, 6 MHz
and up to 1 MB, with `clock=8` or `10` for the faster builds) and the Cambridge
Workstation's board (`--tube-acw-32016`, 10 MHz and 4 MB; the preset "Model
B+, Large 32016 Copro (10 MHz)" is the same machine as below with this board).
Everything in this section works the same on either; Panos has four times the
room on the Workstation's, which is what Acorn built it on.

### The Pandora prompt

The 32016 preset boots in about a second into Pandora, the board's ROM
kernel. The screen then holds three lines from two processors and a prompt:

```
Pandora 32000 V2.00     1024 KB

Acorn ADFS-32

BASIC

*
```

Only the first line is the coprocessor's. `Acorn ADFS-32` is the host's
filing system announcing itself: the string is in the ADFS 1.40 ROM in the
B+'s sideways socket, and the `-32` is how that build, the version Acorn
patched for the 32016 Second Processor, names itself (ADFS 1.30 prints a plain
`Acorn ADFS` in the same place). `BASIC` is the title of the host's BASIC ROM,
printed by the MOS as it enters the host's current language, exactly as on a
machine with no coprocessor; the Pandora ROM contains neither string. The blank
line between each is the MOS's own.

The `*` is Pandora's prompt. Star commands go to the host, so `*HELP`
lists the host's ROMs (Tube host 2.30, ADFS, the DFS, SRAM, the OS) and `*CAT`
catalogues the current disc; a bare name is a file on that disc, loaded
into the 32016 and run. Because the prompt is itself a star and the host's
command interpreter skips extra stars, `HELLO`, `*HELLO` and `*RUN HELLO` all
run the same file, and a typed `*HELP` echoes on screen as `**HELP`. The preset
fits ADFS 1.40 above the DFS, so ADFS is the filing system after any Break and
the hard disc is the current disc; `*DISC` switches to the DFS and the floppy
in drive 0, and with no disc there `*CAT` reports `Disc fault 18 at :0 00/00`
and returns to the prompt. BASIC 32 and Acorn's other languages are on the hard
disc, with Panos (below). On a Model B with `--tube-32016` and only the 1770
DFS the filing-system line reads `Acorn 1770 DFS`; on a Master 128 host,
`Acorn ADFS`.

### Panos on the hard disc

Panos is the operating system Acorn supplied with the 32016, with its editor,
assembler and linker, FORTRAN 77, ISO Pascal, C and Cambridge LISP. The preset
has version 1.40 installed on its hard disc, which is the current disc when
the machine starts, so run Panos straight from the prompt; it takes a few
seconds to start and changes the screen to 80 columns:

```
*Panos

Panos 1.4 (c) Acorn 1986
->
```

The `->` is Panos's prompt. Set the date each time you switch on or press
Ctrl-Break, because Panos dates the files it writes; use one from the 1980s,
since it is not known whether Panos copes with dates after 1999. This compiles,
links and runs the FORTRAN test program that the installation left on the disc:

```
-> set date 15-oct-86 16:10
Date set to '1986-10-15 16:10:00.00'
-> set dir $.PanosTests
adfs::0.$.PanosTests
-> f77 fworld
$ f77fe fworld-f77   -opt +
Program    WORLD Compiled
Total workspace used 5480
$ f77cg fworld-f77 -opt + -aof
Main program (WORLD): code 70; data 28
Total code size: 70; data size: 28
[[[ End of command file 'PanosLib:f77-cmd' ]]]
-> link fworld f77
-> fworld
Hello Fortran world
STOP
-> .quit
Leaving Panos
*
```

`help` describes Panos and `cat` catalogues the current directory. The Welcome
programs are in `$.PanosDemos`. `.quit` goes back to Pandora's prompt, where
`Bas32` starts BASIC 32 ("BBC Basic IV for 32000").

The hard disc is your machine's own copy. The seven floppies it was installed
from are in the library, as `panos-1_40-disc-1-startup-and-utilities` to
`panos-1_40-disc-7-welcome`; to start Panos from a floppy, put disc 1 in drive 0
and type `*DISC` and then `*Panos`; any Break returns to ADFS and the hard
disc. If `*Panos` answers `No!` after a plain Break, ADFS's current directory
is still where Panos left it, `$.PanosLib._lib`, which holds the linker's
library of the same name; type `*DIR` and try again, or use Ctrl-Break. Use ADFS 1.40, as the 6 MHz preset does, for any hard disc with the 32016
co-processor: ADFS 1.30 is too fast for it and loses data. ADFS 1.40 has no
floppy disc support, so floppies go through DFS. The large board at 8 or
10 MHz keeps up with ADFS 1.30, which its preset fits, and there ADFS floppies
work too.

### A first program

Programs for Pandora are written with the panasm assembler. Its smallest
example prints a greeting and returns to the prompt:

```
uv tool install panasm
panasm asm examples/hello.s --disc hello.ssd --boot
```

Insert `hello.ssd` in drive 0 and press Shift-Break: the disc's `!BOOT`
types `*RUN HELLO` at the prompt and the screen shows

```
**RUN HELLO
Hello, panasm!
*
```

after which `HELLO` at the prompt runs it again. (panasm 0.1.0 on PyPI
writes ADFS images only; a DFS `.ssd` needs a newer release.) Each `SVC` in
such a program is a call to Pandora, numbered by the byte after it and named
in panasm's `pandora.inc`; `OS_EXIT` is the way back to the prompt. A program
run from the prompt is entered in user mode at its catalogue load address
with R1 = 1; one that is itself `!BOOT` on a `*OPT 4,2` disc is entered from
a fresh stack with R1 = 0 (`32016-coprocessor.md`).

### Getting out

Break and Ctrl-Break reset both processors and return to the banner and the
`*` prompt. To run the Model B+ without the board, use the plain
`model-b-plus` preset or take `--tube-32016` out of your own configuration.

## Debugging a coprocessor

The Python client's coprocessor debugger stops, steps and reads either second
processor by the names its own CPU gives (`python-debugger-repl.md`,
`tube-subsystem.md` under Debugger), while the host debugger does the same for
the 6502 beside it.
