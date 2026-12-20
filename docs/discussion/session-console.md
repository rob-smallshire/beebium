# Driving a Beebium machine from a session: the console

A design discussion, December 2026. Non-normative.

Phase 1 is built: [console.md](../console.md) is the tool as it is. One thing
here turned out otherwise. Panos, and each program it starts, sets the output
destination itself, so `*FX3,1` does not survive `*Panos`, and the console
keeps the copy on from outside.

## The use case

Rob wants to write programs with Acorn's C compiler under Panos on the 32016
co-processor, with a Claude Code session doing the typing and reading the
compiler's messages. The session must be able to:

1. run a command on the emulated machine as if it had been typed;
2. read everything the machine prints in reply, in order and without loss,
   including output longer than a screen;
3. move source files onto the machine's disc and results back off it.

Panos is the hard case. Its prompt is `->`, its command files print their own
`$` lines, the compiler and linker print several screens for a program of any
size, and all of it goes through the Tube to the host's VDU driver. Anything
that works for Panos works for BASIC, Pandora and the AES too.

## What the emulator already provides

Every piece is in the tree today; the tests exercise them daily.

- **Typing**: `KeyboardService` with type-ahead, paced by the Python client so
  the MOS buffer is not overrun during disc activity (`Beebium.keyboard.type`).
- **The screen as text**: `video.screen_text()` recognises the bitmap modes
  and `video.teletext_screen()` reads MODE 7 cells exactly. The Panos installer
  (`packaging/discs/build-panos-image.py`) drives a whole installation this way
  with an `Operator` class that types a command, waits for the prompt, and
  keeps a transcript of every screen it saw.
- **The serial port as a byte stream**: the `rpc-serial` plugin makes the gRPC
  client the device on the far end of the RS423 line. `RpcSerial.Receive`
  collects the bytes the machine has transmitted; they wait in the server's
  transmit buffer (4,096 bytes by default, `tx_buffer=`) and when the buffer
  is full the Serial ULA asserts `/CTS` and the guest stalls, losslessly, as a
  real ACIA does. The Python client exposes it as `bbc.rpc_serial`.
- **The MOS's own redirection**: `*FX3,1` adds the RS423 port to the output
  stream while the screen keeps working. Everything printed through OSWRCH is
  copied, and a co-processor's output reaches OSWRCH through the Tube, so Panos,
  the compiler and the program under test are all included.
- **Discs from the host**: oaknut writes DFS and ADFS images, and
  `DiscService` inserts and ejects them on a running machine.

## The design

Keyboard in, serial out, floppies for files, the screen as a check.

### Output: the serial copy, not the screen

The screen is a 25-line window onto a stream. Reading it frame by frame works
(the installer does it) but has to reconstruct scrolling, and a burst of
output between two reads is gone. The serial copy is the stream itself: exact
bytes, exact order, nothing lost, buffered in the server until read. Its cost
is the Beeb's: 19,200 baud at best, about 1,900 characters a second, and the
machine itself slows to that rate while printing because OSWRCH waits for the
buffer. A hundred-line compiler listing takes four seconds. For a
compile-link-run loop that is acceptable; for a long listing, `*FX3,1` can be
turned off around it and the screen read instead.

The stream carries VDU control codes as well as text: `VDU 22` when Panos
changes mode, cursor movements if a program makes them. The console strips or
renders the common ones and keeps the raw bytes in the transcript.

What the serial copy does not catch is a program that writes to screen memory
directly or reads the keyboard through the hardware. Games and full-screen
editors do; compilers do not. The screen reader remains available for those.

### Input: the keyboard, not `*FX2`

Input could also go through the port with `*FX2,1`, but the keyboard service
needs no guest-side setting, has no baud limit, and keeps working after a
Break. Typing a line and reading the serial stream until the prompt appears is
the whole `run` operation.

### Once per Break: `*FX3,1`

A Break resets the output stream to the screen alone. The console re-arms the
copy whenever it sees the machine's start-up banner on the screen, or when a
`run` times out with nothing on the serial stream while the screen shows a
prompt. This is the one piece of guest state the design depends on, and the
console owns it.

### Prompts

Each environment answers with a different prompt: `>` for BASIC, `*` for
Pandora, `->` for Panos, `A*` for the AES, and the `$` of a Panos command file
in between. `run` takes the prompt to wait for, with a default per preset, and
returns when the stream ends in that prompt at the start of a line. A timeout,
in emulated seconds as the tests measure it, returns what arrived so far and
says that the prompt did not.

### Files: by floppy

Writing into the hard disc image while the machine has it mounted is unsafe.
The clean path is a floppy: oaknut writes the files onto a DFS image (the DFS
is in the preset, and Panos reads `dfs:` as the installer did), the console
inserts it in drive 0, and Panos copies to the hard disc with its `Copy`
command (Guide to Operations 6.5; the `-exact` option matters for non-Panos
files, since Panos keeps dates in the load and execution address fields). The
other way, a listing or an object file comes back on a floppy the console
ejects and reads with oaknut. Both directions are a `put_files` / `get_files`
pair whose only parameters are host paths and the guest directory.

### The screen, still

`screen` returns the current screen text; it is the check when the stream is
silent, the way to see the banner after a Break, and the view for anything
full-screen. The debugger stays reachable for a program that misbehaves on the
32016: stop, registers, memory, step.

## The shape: a command-line tool, not a server

The question of whether this should be an MCP server deserves a plain answer:
for a Claude Code session it does not need to be, because the state that
matters lives in the Beebium server, not in the client. A session already runs
Python and shell commands; a small command-line tool on the Python client,
connecting to a running server by port, gives it everything:

```
beebium-console launch --preset model-b-plus-32016-copro --rpc-serial
beebium-console run "*Panos" --prompt "->"
beebium-console put work/hello.c --as hello-c
beebium-console run "Copy dfs:$.hello-c $.work.hello-c -exact"
beebium-console run "cc hello"            # returns the compiler's messages
beebium-console screen
beebium-console get $.work.hello -to work/
```

Each invocation connects, acts, and exits. Output that arrived between
invocations waited in the server's transmit buffer, so nothing is lost by the
tool not running, and a long-running compile stalls the guest harmlessly at
the 4 KB mark until the next `run` or `read` drains it; a larger `tx_buffer`
removes even that. A transcript file in the machine's directory records every
byte received and every line typed, so a session can reread anything.

An MCP server would wrap the same operations as tools with schemas and would
let a client that cannot run commands, such as a chat interface, drive a
machine. That is a thin layer over the tool if it is ever wanted. It is not
needed for the use case here, and building it first would put the machinery
ahead of the work.

## What this is not

- **Not a Pi1MHz emulation.** Pi1MHz's telnet daemon reaches the same two
  byte streams by loading a stub into JIM that hooks the keyboard and RS423
  vectors and sets `*FX3,1`, because on real hardware there is no host to do it
  from outside. In the emulator the host is present; the stub, the FRED
  command register and the Pi firmware would add a guest dependency that a
  Break undoes, for no gain. A Pi1MHz-compatible 1 MHz bus device is a worthy
  feature for other reasons (its ROMs, VFS and planned network service would
  run unmodified) and is a separate programme.
- **Not a change to the emulator.** No MOS hook, no fantasy hardware, no new
  service. The console is a client.
- **Not a replacement for the tests' own helpers.** The installer's `Operator`
  and the AES tests' host helpers stay as they are; the console may borrow
  from them.

## Open points

- The Acorn C command set under Panos (the compiler's name and options, the
  linker's library arguments) is to be confirmed from the Guide to Operations
  and the language discs before the first session, not assumed.
- Whether the serial copy's VDU codes are better stripped by the console or
  kept verbatim for the caller to interpret; the transcript keeps the raw
  bytes either way.
- `tx_buffer` for a compiler session: 4 KB stalls the guest more often than a
  reader would like; 64 KB is cheap.
- Whether the console should re-arm `*FX3,1` by typing it, or by `*FX` through
  a keyboard macro the preset carries at boot.

## Effort

The hard parts exist. A first `run`, `screen`, `put` and `get` with the serial
transcript is a day or two for the core developer on the Python client, in
`clients/beebium-python-client` as a console-script entry point, with tests
that drive the 32016 preset through a compile under Panos.
