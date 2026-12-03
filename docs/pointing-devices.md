# Pointing devices on the User Port

The AMX Mouse as built, and the quadrature engine and seam behind it that
the tracker ball and the other mice will share. The design and its reasons
are in `docs/discussion/pointing-devices.md`; the survey of other emulators
in `docs/pointing/emulator-survey.md`; the AMX Mouse User Guide's text in
`docs/pointing/amx-mouse/`. The driving issue is #211.

State: milestone 2. The engine, the AMX wiring and the `amx-mouse`
extension exist and are tested against the AMX Super ROM on a Model B and a
Master 128; `PointerService` carries a client's pointer to the device, open
loop, with Python and TypeScript bindings; the macOS client sends hover-mode
positions with the host cursor always visible. The correspondence loop and
its observers, which let the client hide the host cursor, are milestone 3;
the Linux client milestone 4.

## The hardware

The AMX Mouse is raw quadrature on the User Port: two waves per axis whose
phase relationship gives the direction. Nothing between the mouse and the
port decodes them. The AMX ROM is interrupted by one wave's edge and reads
the other's level for the direction.

| Signal | Pin | | Signal | Pin |
|---|---|---|---|---|
| X1 (pulse) | CB1 | | Execute (left) | PB5 |
| X2 (level) | PB0 | | Move (middle) | PB6 |
| Y1 (pulse) | CB2 | | Cancel (right) | PB7 |
| Y2 (level) | PB2 | | unused, read 1 | PB1, PB3, PB4 |

Buttons are active low. The AMX Super ROM 3.41 and its Master release M3.61
both set DDRB with `AND #&1A`, enable only the CB1 and CB2 interrupts, and
never write PCR, so they take whichever edge the MOS left selected (falling,
PCR &0E under MOS 1.20 and MOS 3.20) and add to a coordinate when the level
they then read is high. `*SENSITIVITY sx [sy]` sets the units added per
count to 2^sx, default 4, into the 0 to 1279 by 0 to 1023 space OSWORD 64
reports.

## The engine

`QuadratureEngine` (`src/core/include/beebium/pointing/QuadratureEngine.hpp`)
is two `QuadratureAxis` objects and the buttons. An axis owes a signed number
of counts and works them off one phase step at a time, 0 to 3, up for a
positive count and down for a negative one:

- A count is a whole cycle, so each wave rises once and falls once in it and
  software interrupting on either edge of either wave sees one interrupt
  per count.
- The level wave changes four ticks before each pulse edge rather than
  midway between two, which leaves the ROM nearly half a count to read it.
  Under MOS 1.20 the ROM reads the level about 450 us after the edge on an
  idle machine and up to 800 us when OSWORD 64 is being polled, because the
  MOS offers a paged ROM the interrupt only after its own devices.
- A count once begun finishes before a reversal is looked at, so a reversal
  neither loses nor invents one.
- `QuadratureConfig::ticks_per_count` is the ceiling: 2,048 VIA ticks
  (488 counts a second) by default. At 1,024 the AMX ROM moved the pointer
  the wrong way. A real mouse was measured to interrupt a Beeb at about 700
  Hz at most.
- `QuadratureConfig::max_owed` bounds the backlog, 512 counts an axis by
  default; motion beyond it is dropped, never saved, so the guest's pointer
  stops soon after the hand does.

`request()`, `set_button()` and `owed()` may be called from any thread and
keep their state in atomics; `tick()` belongs to the emulation thread. Steps
happen in emulated time, so what the guest counts does not depend on how
fast the machine is run.

`PointerWiring` (`PointerWiring.hpp`) presents an engine at the port: for
each axis a Gray sequence of (pulse, level) per phase and the port B mask of
the level wave, and the three button masks. `AMX_POINTER_WIRING` is the
table above; the Compact wiring (CB1 X1, CB2 Y2, PB3 X2, PB4 Y1, PB0 to PB2
buttons, Y's phase order mirrored), which the Marconi RB2 tracker ball and
the Master 512 mouse share, is a second table to come.

## The seam

`PointingDevice` (`src/core/include/beebium/extension/PointingDevice.hpp`)
is a mouse or a tracker ball: something that reports motion, not position.
It publishes `device_id()` (the extension instance id), `display_name()`,
its `buttons()` by stable id and display name in the device's order,
`move(dx_counts, dy_counts)` (positive right and up; motion the device
cannot keep up with is dropped), `set_button(id, pressed)` (a sentence
naming the id for a button the device lacks) and `owed()`. Unlike a
`Controller`, whose controls are absolute values, it is moved by counts, so
a pointing device does not appear in `ControllerService`; `PointerService`
will serve it.

Each machine has one `PointingDeviceRegistry`, owned by the assembled
machine beside its `ControllerRegistry` and reached with
`ExtensionContext::get<PointingDeviceRegistry>()`; a device adds itself in
`init()` and removes itself in `shutdown()`.

## The AMX Mouse extension

`amx-mouse` ("AMX Mouse", `--amx-mouse`, no parameters,
`src/extensions/amx-mouse/`) is a plugin, like `acorn-rtc`, attached to
`user-port`. The port holds one device, so the mouse and the real-time clock
exclude each other, as on the real connector. It implements `UserPortDevice`
(driving CB1 and CB2 from the wiring on every tick and answering port B
reads with the level bits and buttons, unused pins 1, DDR honoured) and
`PointingDevice`, with buttons `execute`, `move` and `cancel`. No stock
preset attaches it; a user adds it in New Machine or with `--amx-mouse`.

## PointerService

`pointer.proto`. Adding it changed the protocol fingerprint.

- `ListPointers`: every attached pointing device, by id (the extension
  instance id), display name and buttons; empty when none.
- `StreamPointer`: a client-streaming RPC of `PointerEvent`s for one device,
  each carrying the device id, a client sequence number, one input and the
  full state of every button. The input is a `position` in frame pixel
  coordinates (the ones `ScreenGeometry` and screen-text selection use), a
  `motion` in host points with the view's size (for capture, should it ever
  be built), or `left_display`, which says the host pointer has left the
  display. NOT_FOUND, with a sentence, for an unknown device; INVALID_ARGUMENT
  for an unknown button, a non-finite position or motion, or a motion with a
  view of no size; an error ends the stream and nothing further is applied.
  When the stream ends for any reason every button is released, as the
  keyboard's keys are on focus loss.
- `WatchPointerStatus`: a server stream, once on subscribe and then on
  change: the observer in use (none, until milestone 3), the server's
  estimate of the guest pointer in frame pixels (absent until the first
  position), `converged`, `constrained`, the counts owed per axis and the
  last sequence applied.

The server keeps, per device, an estimate of the guest pointer in graphics
units (0 to 1279 by 0 to 1023, origin bottom left, the AMX ROM's space),
clamped to the screen as the guest's software clamps its pointer, and a gain
of 4 units per count (`*SENSITIVITY 2`) that milestone 3 will learn. Frame
pixels map to graphics units through the current mode geometry: the
displayed area's position and size, y inverted, and on a split screen the
width of the band the pointer is on; a position outside the displayed area
clamps to its edge. The first position after a stream opens or after
`left_display` sets the estimate, which is to say the server assumes the
host and guest pointers coincide at first contact, the open-loop fallback.
Each later position requests (position minus estimate) over the gain in
counts, with the fractional remainder carried, and the estimate advances by
what was requested, not by where the hand is. A motion requests
dx_points times 1280 over the view's width, over the gain. Buttons are set
before the motion is requested.

The Python client has `bbc.pointer` (`list`, `move_to`, `motion`, `buttons`,
`release`, `status`, `watch_status`); the TypeScript client the same shape.

## The macOS client

Hover mode, open loop, host cursor always visible (milestone 2). A
`HostPointer` protocol owns everything that touches the real cursor and the
real events; its production conformance is file-private to its own file, so
no test can name it, and the controller runs entirely through the protocol.
`PointerController` turns the display view's plain mouse events into
`PointerEvent`s: the position through the existing frame coordinate mapper,
`left_display` on leaving the display or the view (letterbox included), the
full button state every event, a monotonic sequence per stream. Left is the
device's first button, right its third, middle its second, and Option with
the left button is middle for one-button devices. Command never reaches the
guest: Cmd-drag stays screen-text selection and a Cmd-click is dropped.
`PointerClient` lists the pointers once on connect (peripherals are fixed at
machine start), opens one stream per device, watches the status into a small
model with no UI yet, and ends the stream on disconnect and window close,
which releases the buttons and lets the server stop. With no pointing device
attached nothing is sent and the view behaves as before.

## Stopping with a stream open

A server sent SIGTERM while a client held a server-streaming watch open did
not exit: `Server::stop()` called gRPC's `Shutdown()` with no deadline,
which waits for open streams. It now has a 500 ms deadline, after which the
calls still open are cancelled and their handlers return; four tests in
`test_signal_shutdown.py` hold each kind of stream open under SIGTERM. A
watch that sleeps for a client-chosen interval before checking can still
delay the exit by up to that interval.

## Polling OSWORD 64 loses counts

OSWORD 64 reads ORB for the buttons, and a 6522 clears the CB1 and CB2 flags
on that read, so an edge the ROM's handler has not yet seen is lost. On
Beebium an assembler loop calling it without pause registered 35 to 45
percent of the counts, one call per vsync 96 to 99 percent, a read only when
asked all of them. This is 6522 behaviour and presumably true of the
hardware too, though it has not been measured there. Software that polls
hard therefore undercounts, which is one reason the design closes a loop on
the guest's own pointer rather than trusting the counts to arrive.

## Testing

`tests/test_amx_mouse.cpp`: the phase sequence per axis per direction; one
count raises one interrupt flag whichever edge the PCR selects, on a real
`Via6522`; the edges counted equal the counts requested at any speed; the
bound, including across a reversal within a count; the level wave's hold
after each pulse edge; a reversal part way through a count loses no edge;
unused pins and active-low buttons; the registry listing; the port refusing
the mouse and the clock together; and, on a Model B under MOS 1.20 and a
Master 128 under MOS 3.20 with the AMX Super ROM 3.41, the ROM's OSWORD 64
coordinates following requested counts at four units each in both
directions on both axes, and the three buttons. The ROM test runs
`tests/assets/pointing/read_mouse.asm` from a beebasm disc; it reads the
mouse only when the test asks, for the reason above.

`tests/test_grpc_pointer.cpp`: the service's validation and the status
stream's first message. `clients/beebium-python-client/tests/test_pointer.py`:
two positions moving the ROM's coordinate by the expected units, buttons
through OSWORD 64, the stream's end releasing them, the error sentences, an
empty list without the extension. The macOS `PointerControllerTests`: the
mapping at two window sizes, sequence numbers, each button and Option as
middle, Command and a live selection reaching nothing, leaving the view and
the letterbox, the status model, and that no test hides the cursor.
