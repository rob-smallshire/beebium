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
| `run LINE [--prompt STR] [--timeout SECS] [--raw]` | Types the line and prints what comes back, up to the next prompt. |
| `read [--prompt STR] [--timeout SECS] [--raw]` | Prints what has arrived, without typing. With a time-out, waits for the prompt. |
| `escape [--prompt STR] [--timeout SECS] [--raw]` | Presses ESCAPE and prints what comes back, up to the prompt. |
| `break [--ctrl] [--shift] [--prompt STR] [--timeout SECS] [--raw]` | Presses Break and does the same. With CTRL it is a hard reset; with SHIFT it starts the disc's `!BOOT`. |
| `screen` | Prints the text on the screen. |
| `arm` | Turns the serial copy on again, at 19200 baud. `run` does this when it is needed. |
| `put FILE... [--as NAME]` | Writes files to the console's floppy and puts it in drive 0. |
| `get NAME... --to DIR` | Reads files from the floppy. |
| `rm NAME...` | Deletes files from the floppy. |
| `stop` | Shuts the machine down. |

`run` waits for the prompt that is on the screen when it starts: `>` (BASIC),
`*` (Pandora), `->` (Panos) or `A*` (the ARM Evaluation System). Give `--prompt`
when the line leads somewhere else, as `*Panos` does. The prompt must be alone
at the start of a line, with nothing after it for a fifth of a second.

Time-outs are in emulated seconds. The exit status is 0 at the prompt, 2 if the
time ran out, with what had arrived printed, and 1 for an error. After a 2,
`read --timeout` goes on waiting.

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

The floppy is a single-sided 80-track DFS disc, kept from one `put` to the next.
Panos writes a file's type after its name and DFS keeps it as the directory:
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

The floppy holds 31 files and about 200,000 bytes. When there is no room `put`
says so and writes nothing. `get` what you want to keep, then `rm` what you do
not need there; a compilation's `-aof` and `-rif` files are the large ones. To
start again with an empty floppy, `stop` the machine and delete `NAME.ssd`.

## Where things are kept

`~/.beebium/console/`, or `BEEBIUM_CONSOLE_DIRPATH`, holds for each name:

- `NAME.json`: where the machine is;
- `NAME.transcript`: every line typed and every byte received;
- `NAME.ssd`: the floppy.

They are not in the machine's own directory because an unsaved machine's is
removed when it stops.

## How it works

The output is the MOS's own copy to the serial port, as `*FX3,1` gives, with the
`rpc-serial` extension on the far end. The server holds what has not been read,
64 KB by default, and when that is full the machine waits.

The copy does not last by itself. Panos sets the output destination when it
starts and so does each program run from its prompt, and a Break resets it. So
while the console waits for output it keeps a watchpoint on the MOS's output
destination (OSBYTE 236). The machine stops at a write that turns the copy off,
before it prints anything more, and the console turns the copy back on and lets
it run. After a time-out the watchpoint stays, so a machine left alone then may
stop at the start of its next program, until a `read` or `run` lets it go on.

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

## Limits

- Only what goes through OSWRCH is copied. A program that writes to screen
  memory is seen with `screen`.
- The console types lines, and presses ESCAPE and Break, but no other single key.
- One command at a time for each machine.
- The floppy is a file on this host, so the server must be on this host too.
