# Pointing devices on the User Port

The AMX Mouse as built, and the quadrature engine and seam behind it that
the tracker ball and the other mice will share. The design and its reasons
are in `docs/discussion/pointing-devices.md`; the survey of other emulators
in `docs/pointing/emulator-survey.md`; the AMX Mouse User Guide's text in
`docs/pointing/amx-mouse/`. The driving issue is #211.

State: milestone 1. The engine, the AMX wiring and the `amx-mouse` extension
exist and are tested against the AMX Super ROM on a Model B and a Master
128. There is no gRPC service yet, so nothing moves the mouse but a test.
`PointerService`, the clients and the correspondence loop are the milestones
that follow.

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
