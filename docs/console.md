# The session console

`beebium-console` operates a machine from the command line: it types a line at
the keyboard and prints everything the machine answers, complete and in order,
however long. It is for programs that have no screen to look at, such as a
Claude Code session writing C for the 32016 under Panos. It comes with the
Python client (`clients/beebium-python-client`), and the same operations are in
Python as `beebium.console.Console`. The design is in
[discussion/session-console.md](discussion/session-console.md).

## A session

```
$ beebium-console launch --preset model-b-plus-32016-copro
$ beebium-console run "*Panos" --prompt "->" --timeout 120
$ beebium-console put hello.c
$ beebium-console run "cc dfs::0.hello" --timeout 600
cc dfs::0.hello
Product:CC_NS32016, Version:cc version 1.6
->
$ beebium-console run "link dfs::0.hello c,pas" --timeout 600
$ beebium-console run "dfs::0.hello"
dfs::0.hello
Hello from the 32016
->
$ beebium-console get hello-rif --to build
$ beebium-console stop
```

Each command connects, acts and ends; the machine runs on in between. Panos
compiles, links and runs from the floppy as it is. To keep a file on the hard
disc, copy it there with Panos's own `copy`.

## Commands

`--name NAME`, before the command, says which machine when there are several.

| Command | |
|---|---|
| `launch [--preset P] [--model M] [--server FILE] [--tx-buffer N] [-- SERVER ARGUMENTS]` | Starts a machine and prints its screen. `--server` is `beebium-server` or any of its `beebium-<model>` names; the preset or `--model` says which machine it runs, a Model B otherwise. The arguments after `--` go to the server: `-- --speed 10` makes it ten times as fast as a real one. |
| `attach --port N` | Uses a machine that is already running with `--rpc-serial`. |
| `run LINE [--prompt STR] [--until TEXT] [--no-wait] [--timeout SECS] [--raw]` | Types the line and prints what comes back, up to the next prompt, or until the text is printed. With `--no-wait` it returns as soon as the line is typed. |
| `read [--prompt STR] [--until TEXT] [--timeout SECS] [--raw]` | Prints what has arrived, without typing. With a time-out, waits for the prompt, or for the text. |
| `escape [--prompt STR] [--timeout SECS] [--raw]` | Presses ESCAPE and prints what comes back, up to the prompt. |
| `break [--ctrl] [--shift] [--prompt STR] [--timeout SECS] [--raw]` | Presses Break and does the same. With CTRL it is a hard reset; with SHIFT it starts the disc's `!BOOT`. |
| `screen` | Prints the text on the screen. |
| `arm` | Turns the serial copy on again, at 19200 baud. `run` does this when it is needed. |
| `put FILE... [--as NAME]` | Writes files to the floppy in drive 0, or, when the drive is empty, to the console's own floppy, which it puts there. |
| `get NAME... --to DIR` | Reads files from the floppy in drive 0, or from the console's own. |
| `rm NAME...` | Deletes files from the floppy in drive 0, or from the console's own. |
| `stop` | Shuts the machine down. |

`run` waits for the prompt that is on the screen when it starts: `>` (BASIC),
`*` (Pandora), `->` (Panos) or `A*` (the ARM Evaluation System). Such a prompt
must be alone at the start of a line, with nothing after it for a fifth of a
second, since one or two characters at the end of any line would match too much.
Give `--prompt` when the line leads somewhere else, as `*Panos` does. A prompt
given so need only end the unfinished line, whatever is before it on that line,
still with nothing after it for a fifth of a second: `--prompt "->"` finds
Panos's prompt after a program that ends with `printf("done>")`, which leaves
`done>->` on the screen. `read`, `escape` and `break` look for a given prompt at
the end of the bottom line of the screen in the same way.

`--until TEXT` waits instead for the text to be printed, and ends as soon as it
is, whether a newline follows or not and with no fifth of a second to wait: for
`run`, anywhere in what the machine prints after it echoes the line typed; for
`read`, anywhere in what has arrived since the last command. It is matched
literally, within a line. With `--prompt` as well, whichever comes first ends
it. Whatever the program goes on to print waits for the next `read`. `read
--until` waits 60 seconds unless given a `--timeout`.

`run --no-wait` types the line and returns at once, printing only what was
already waiting, so that a script can start a long program and then drive it:
keys through the Python client, output through `read`. Until that `read`, a
program that turns the serial copy off stops there and waits for it, as after a
time-out (see How it works), so nothing it prints is lost.

Time-outs are in emulated seconds. The exit status is 0 at the prompt, or when
the text has appeared, 2 if the time ran out, with what had arrived printed, and
1 for an error. After a 2, `read --timeout` goes on waiting.

The line is typed exactly as given: the console turns CAPS LOCK off first.

### Stopping a program

`escape` stops a BASIC program, and a program under Panos, which says
`Fatal event: Escape`. `break` stops anything. On the 32016 it leaves Panos for
Pandora's `*` prompt. A plain Break keeps ADFS's current directory, which Panos
moves as it looks for files, and if it was last in its own library directory
(after a `link`, say) `*Panos` finds the linker library of that name there and
ADFS answers `No!`; type `*DIR` first, or use `break --ctrl`, which puts the
directory back to the root, after which `*Panos` starts as it did at first.

## Files

`put`, `get` and `rm` work on the DFS disc in drive 0, `.ssd` or `.dsd`: the one
the machine was launched with (`-- --floppy 0:work.dsd`) or one inserted since
from a file. A borrowed library disc is refused, since the drive names it by its
library id, not by a file; save a copy of it and insert that. The console finds
the image's file from the drive, takes the disc out, changes the file with oaknut, and puts
it back; the drive must be one the machine has finished with, and the disc not
write-protected. A name that starts with the drive, `:2.c.zmach` as DFS writes
it or `::2.zmach-c` as Panos does, is on the disc's second side (drive 2);
without one, or with `:0.`, it is on the first. `get` names the host file
without the drive: `get ::2.zmach-o --to .` writes `./zmach-o`.

When drive 0 is empty they use the console's own floppy, a single-sided 80-track
DFS disc kept from one `put` to the next. Panos writes a file's type after its name and DFS keeps it as the directory:
`hello-c` is `c.hello`. `get`, `rm` and `put --as` accept both forms. `put` goes
by the host file's extension, so `chess.h` becomes `h.chess`, which Panos finds
as `chess-h`. Any other extension is dropped: `data.bin` becomes `$.data`.

| Type | DFS | | Type | DFS | | Type | DFS |
|---|---|---|---|---|---|---|---|
| `aof` object | `o` | | `f77` FORTRAN | `f` | | `map` | `m` |
| `asm` assembler | `a` | | `h` C header | `h` | | `pas` Pascal | `p` |
| `bbc` | `6` | | `lib` library | `q` | | `rif` program | `r` |
| `c` C source | `c` | | `lim` | `i` | | `src` | `s` |
| `cmd` command file | `e` | | `lis` listing | `y` | | `tmp` temporary | `z` |
| `dat` data | `d` | | `lsp` LISP | `l` | | `txt` text | `t` |

A DFS name has seven characters at most. Files go across byte for byte. `put`,
`get` and `rm` need `oaknut-dfs`: `pip install 'beebium[console]'`.

The console's floppy holds 31 files and about 200,000 bytes, and each side of a
double-sided 80-track disc as much. When there is no room `put` says so and
writes nothing, on either side. `get` what you want to keep, then `rm` what you do
not need there; a compilation's `-aof` and `-rif` files are the large ones. To
start again with an empty floppy, `stop` the machine and delete `NAME.ssd`.

## Where things are kept

The Python client's subtree of the per-user directory, `clients/python/console/` under the root given in [deployment.md](deployment.md) (`~/.config/beebium/clients/python/console/` on Linux, `~/Library/Application Support/Beebium/clients/python/console/` on macOS), or `BEEBIUM_CONSOLE_DIRPATH`, holds for each name:

- `NAME.json`: where the machine is;
- `NAME.transcript`: every line typed and every byte received;
- `NAME.ssd`: the console's own floppy.

Before this layout the console kept these under `~/.beebium/console/`. The
console moves that directory into its place at start-up on the rules in
[deployment.md](deployment.md), with one addition: `put` leaves a floppy there
in a running machine's drive, which the server writes to by path, so while the
machine of any record still answers at its recorded address the old directory
stays in use and the move waits for the first console command after it has
stopped. `~/.beebium/roms`, which the pytest plugin once looked in, is not
moved and is no longer looked in; ROMs kept there belong in the per-user
directory's `roms/`.

They are not in the machine's own directory because an unsaved machine's is
removed when it stops.

## How it works

The output is the MOS's own copy to the serial port, as `*FX3,1` gives, with the
`rpc-serial` extension on the far end. The server holds what has not been read,
64 KB by default, and when that is full the machine waits.

The copy does not last by itself. Panos sets the output destination when it
starts and so does each program run from its prompt, and a Break resets it. So
while the console waits for output it keeps a watchpoint on the MOS's output
destination (OSBYTE 236) whose action turns the copy back on: at a write that
turns it off, the server itself writes the destination again with the serial
bit set, keeping the rest of what the program wrote, before the program prints
anything more, and the machine runs on. It never stops for the console. After a
time-out, a `run --no-wait` or an `--until` match the watchpoint stays, so what
the machine prints after the command has returned is still copied, for the
next `read`.

### Speed

The machine prints at its own rate or the line's, whichever is slower, in
emulated time. Measured from the first byte of the reply to the last:

| Output | 9600 baud | 19200 baud |
|---|---|---|
| BASIC, MODE 7, 200 lines of up to 8 characters | 664 bytes/s | 637 bytes/s |
| BASIC, MODE 7, 200 lines of 39 characters | 953 bytes/s | 1330 bytes/s |
| Panos, a full catalogue of 118 lines | 485 bytes/s | 490 bytes/s |

9600 baud, where the MOS starts, is 960 bytes/s, so only output that the screen
could show faster than that gains from 19200.

The copy slows everything that goes through OSWRCH, not only text: every byte
of a VDU sequence waits for the line as well, so a program drawing a picture
with VDU 23 and printed characters runs at about 1,900 bytes/s at 19200 baud
(0.5 ms a byte) where the machine alone would manage it in 0.2 ms. A program
timed on a machine the console launched is timed with the copy on, however
its command was typed; time it on a machine without the copy, or turn the
copy off with `*FX3,0` for the measurement.

## Limits

- Only what goes through OSWRCH is copied. A program that writes to screen
  memory is seen with `screen`.
- The console types lines, and presses ESCAPE and Break, but no other single key.
- One command at a time for each machine.
- The floppy is a file on this host, so the server must be on this host too.
- `--until` matches literal text; there is no pattern form.
