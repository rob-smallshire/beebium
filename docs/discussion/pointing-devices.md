# Pointing devices on the User Port: design outline

Status: built through milestone 3 on macOS, 2026-12-04, and confirmed by
hand: with the loop closed the host pointing device drives the guest pointer
with no capture and no abrupt change of relationship from host to guest, which
was the aim. Drives #211 (AMX mouse) and the devices that
follow it (the Marconi RB2 tracker ball, the Acorn Master 512 mouse, other
mice). Companion material: `docs/pointing/emulator-survey.md` (how B-Em,
BeebEm, b2, jsbeeb and MAME do it), `docs/pointing/amx-mouse/` (the AMX Mouse
User Guide as text), and the three design notes on #211 (closing the loop on
the guest's pointer, finding the guest's pointer variables by perturbation,
guest-constrained pointers and the shared host cursor), which this outline
assumes rather than repeats.

## 1. The goal

Using the host's pointing device as the guest's should feel natural: no
jarring transitions, no second pointer wandering off from the first, no
velocity mismatch between the hand and the guest's pointer, no cursor that
appears and disappears at inconvenient moments, and a guest that constrains
its pointer (a dialog that must be dismissed) is allowed to, without the
emulator fighting the host's cursor to do it.

The emulators surveyed fail this in characteristic ways: they stream deltas
open-loop so the pointers drift (all), they bank an unbounded backlog of
counts so the guest pointer keeps moving after the hand stops (B-Em, BeebEm,
b2), they ask the user to tune a "map size" and an "adjust percentage" and
then line the pointers up by dragging to the window edge (BeebEm), or they
route pointer events to the guest without any capture at all (B-Em today).
None observes where the guest's pointer actually is. That observation is the
thing Beebium can do that they cannot, and it is the heart of this design.

## 2. The hardware

### 2.1 Wiring

Two wirings cover every device in scope. The AMX column is confirmed by the
AMX Mouse User Guide section 3.3 ("only 5 bits of the port, and CB1,CB2 are
used: This leaves bits 1,3 and 4 available") and by the ROM code itself: both
the AMX Super ROM 3.41 (Model B) and M3.61 (the Master release on the Super
Art disc) set DDRB with `AND #&1A`, leaving PB0, PB2, PB5, PB6 and PB7 as
inputs, enable only the CB1 and CB2 interrupts (`LDA #&98: STA &FE6E`), and
never write PCR. The RB2 column is the Marconi RB2 User Guide section 9,
which MAME reproduces verbatim, and is also the Master 512 mouse's and
Acorn's own mouse's.

| Signal | AMX (BBC B, B+, Master 128) | RB2 wiring (Marconi RB2 / Acorn Tracker Ball, Acorn Master 512 mouse; both on the user port) |
|---|---|---|
| X pulse (X1) | CB1 | CB1 |
| Y pulse | CB2 (Y1) | CB2 (Y2) |
| X second phase (X2) | PB0 | PB3 |
| Y second phase | PB2 (Y2) | PB4 (Y1) |
| Left button | PB5 | PB0 |
| Middle button | PB6 | PB1 (absent on the two-button 512 mouse) |
| Right button | PB7 | PB2 |
| Unused, read 1 | PB1, PB3, PB4 | PB5, PB6, PB7 |
| Buttons | active low | active low |

### 2.2 "Direction plus clock" is quadrature

#211 describes the AMX interface as turning each axis's quadrature pair into
a direction level plus a movement clock. The survey corrects this: there is
no such decoder. The RB2 guide describes the device as two trains of square
waves whose phase relationship gives the direction; SmallyMouse2's author
states the AMX mouse and the RB2 are electrically identical apart from the
pin-out; and all four emulator cores that implement the AMX mouse model the
"direction" bit as the second quadrature phase (b2 and B-Em toggle it on
alternate edges, BeebEm inverts it when PCR selects the falling edge, MAME
runs a four-phase Gray sequence). The ROM reads the second phase after the
active edge of the first, and that read gives the direction; after the other
edge the bit is the opposite.

Consequences for the design:

- One quadrature engine serves every device; only the pin map changes.
- The engine drives the VIA's real CB1 and CB2 inputs and the port B bits.
  PCR edge selection, latching and the independent-interrupt mode then come
  out right with no knowledge of what the ROM programmed. BeebEm, the one
  emulator that sets IFR bits directly, has to inspect PCR and clear both CB
  flags on every IRB read, and breaks independent-interrupt mode doing so.
- On the RB2 the Y pair is mirrored (the pulse line is Y2, the level line
  Y1), so Y's phase order is the reverse of X's. MAME and b2 both reproduce
  this; the pin map carries it as a per-axis phase order.

### 2.3 Rates and resolution

- The fastest a real mouse was measured to interrupt a Beeb is about 700 Hz
  (b2's author, a Quest mouse). SmallyMouse2 has to rate-limit its output
  for 8-bit VIAs, and AMX software on a Master was reported to fail when it
  did not. Measured on Beebium with the AMX ROM 3.41 under MOS 1.20: the ROM
  reads the direction level about 450 us after the edge on an idle machine
  and up to 800 us when OSWORD 64 is being polled, because the MOS offers a
  paged ROM the interrupt only after its own devices. So the ceiling is one
  count per 2,048 VIA ticks (488 counts per second per axis, the level held
  for about a millisecond after each edge); at 1,024 the pointer went the
  wrong way. A ROM that copes with a real mouse copes with Beebium at that
  ceiling.
- Polling OSWORD 64 loses counts, on Beebium and presumably on the hardware:
  the call reads ORB for the buttons, and a 6522 clears the CB1 and CB2 flags
  on that read, so an edge the handler has not yet seen is lost. An
  assembler loop calling it without pause registered 35 to 45 percent of
  the counts, one call per vsync 96 to 99 percent, a read only when asked
  all of them. An IFR gate would not recover these (the flag is cleared
  without the handler counting); the correspondence loop of section 4 does.
- The RB2 gives 200 pulses per ball revolution on a 57 mm ball. No
  counts-per-inch figure for the AMX mouse was found in any source; it only
  matters for the default gain under capture (section 5.3), where it is a
  tunable, and for nothing in hover mode.
- The AMX ROM adds 2^sx graphics units per count (`*SENSITIVITY`, default
  sx=2, so 4 units, one MODE 4 pixel) into a 0 to 1279 by 0 to 1023 space
  that OSWORD 64 reports. `*MCURSOR ON` turns counts into cursor-key presses
  instead. Harston's driver and the AMX ROM both read IFR, then IRB for the
  direction, then write IFR to clear; buttons are read on demand through
  INKEY, not in the handler.

## 3. Architecture

### 3.1 Who does what

The division follows the controllers (`docs/analogue-port.md`, Controllers):
the client owns the host hardware and the host's pointer; the server owns
the emulated device and the relation between the two pointers. The server
is the single source of truth for where the guest's pointer is and for how
far the host's is from it. Clients report host pointer events and display
what the server tells them; no client computes a mapping of its own.

```
host pointer events  --PointerService-->  Pointer target
                                              |
                                   Correspondence loop  <-- Observer (ROM workspace / sprite / none)
                                              |
                                      Quadrature engine  (per axis: counts, phases, ceiling)
                                              |
                                           Pin map   (AMX, RB2)
                                              |
                                   UserPortDevice: PB bits, CB1, CB2  -->  User VIA
```

### 3.2 The quadrature engine (`src/core`, no gRPC)

Per axis: a signed count of edges still owed, the current phase (0 to 3),
and the emulated-time instant at which the next phase step may occur. Each
VIA tick (`UserPortDevice::update_control_lines` and `update_port_b` are
called every tick, with CB1 and CB2 by reference, which is exactly the hook
a scheduled edge needs) the engine advances at most one phase per axis when
its interval has elapsed, forwards for a positive count and backwards for a
negative one. One count is a whole cycle of four phase steps, so each wave
rises once and falls once and a ROM interrupting on either edge of either
wave sees one interrupt per count; two Gray steps would give a ROM on one
polarity half the counts. The level wave changes a few ticks before each
pulse edge rather than midway, so the ROM has nearly half a count to read
it. A count once begun finishes before a reversal is looked at. The interval
sets the ceiling (default one count per 2,048 VIA ticks, 488 counts per
second, section 2.3; configurable per device because the RB2's hand speed
differs from a mouse's). As built: `QuadratureEngine` and `PointerWiring`
in `src/core/include/beebium/pointing/`, the seam `PointingDevice` and its
`PointingDeviceRegistry` beside the controller registry.

The engine is defined once and knows nothing about pins. The pin map turns
(phase X, phase Y, buttons) into the port B byte and the two CB levels for a
wiring; the AMX and RB2 maps are two tables, including Y's phase order.

Rules the engine keeps, each pinned by a unit test:

- Edges happen in emulated time, so the counted deltas are identical at any
  pacing (the keyboard rule; the test asserts on the server's accounting at
  1x, 0.3x and 3x).
- The backlog is bounded. An owed count beyond the bound is dropped, never
  banked: a flick must not leave the guest pointer travelling after the hand
  has stopped. In hover mode the loop re-derives the target from the host's
  position anyway; under capture the drop is the lesser evil, as MAME
  found.
- No gating on the guest's IFR by default. BeebEm and B-Em refuse the next
  edge until the ROM has cleared the previous flag, which paces motion by the
  guest's reads; that is software-aware, not hardware, and both block Y on
  X. A hardware-faithful ceiling plus the correspondence loop gets the same
  effect (a missed count is an error the loop closes) without it. If
  measurement shows a ROM losing counts at the ceiling, a per-axis gate can
  be added behind a seam that lets the device see the User VIA's CB flags;
  that is the one addition to `UserPortDevice` this design may need.

### 3.3 The devices (extensions on `user-port`)

Separate extensions, one per device a user would name, sharing the engine
and the pin maps from a common library (as the serial extensions share
`rfc2217-common`):

| Extension | Display name | Wiring | Buttons, in the device's words |
|---|---|---|---|
| `amx-mouse` | AMX Mouse | AMX | Execute (left), Move (middle), Cancel (right) |
| `marconi-rb2-trackerball` | Marconi RB2 Tracker Ball | RB2 | Left, Middle, Right |
| `acorn-master-512-mouse` (later) | Acorn Master 512 Mouse | RB2 | Left, Right |

Each attaches to `user-port` (occupancy 0..1, so it excludes the user-port
RTC, as the real connector does), implements `UserPortDevice`, and registers
itself as a pointer with the machine's pointer registry (section 3.4). No
stock preset attaches one; a user adds it in New Machine or with
`--amx-mouse`, as with the joystick, except the AMX software presets of
section 7, which carry it. The wiring is a property of the device, never
inferred from the coprocessor as B-Em and BeebEm infer the 512 wiring from
the 80186: the RB2 wiring is also the 512 mouse's and is useful on a plain
Master.

### 3.4 `PointerService` (new proto, `pointer.proto`)

Why not `ControllerService`: a controller's controls are absolute values set
statelessly, and the server does no interpretation. A pointer is the reverse
on both counts: the input is motion, relative or absolute to a view, and the
server runs a stateful loop and has state to report back (where the guest's
pointer is, whether it is constrained). Buttons travel in the same event
stream as motion so a click lands at the position it was made at. A pointing
device therefore does not appear in `ControllerService`; it appears here.
Adding a service changes the protocol fingerprint, so this is a minor-version
item.

```
service PointerService {
  rpc ListPointers(ListPointersRequest) returns (ListPointersResponse);
  rpc StreamPointer(stream PointerEvent) returns (StreamPointerResponse);
  rpc WatchPointerStatus(WatchPointerStatusRequest) returns (stream PointerStatus);
}
```

- `ListPointers`: each attached pointing device's id (the extension instance
  id), display name, and its buttons by the device's names and order.
- `StreamPointer`: a client-streaming RPC of events for one pointer. An event
  carries either a **position** in frame pixel coordinates (the same frame
  coordinates `ScreenGeometry` and screen-text selection use, so the client's
  existing view-to-frame mapper serves) or a **motion** of signed deltas in
  host points together with the view's size in points, so the server can
  express the delta as a fraction of the screen; plus the state of every
  button and a client sequence number. Position events are hover mode;
  motion events are capture (section 5.2). The stream ending releases
  every button, as focus loss does on the keyboard.
- `WatchPointerStatus`: a server stream, on change: the mode the server is
  in (hover, captured), the observer in use (guest memory, sprite, none),
  the guest pointer's estimated position in frame pixels, whether the loop is
  converged, whether the guest is constraining its pointer (section 4.3), and
  the owed counts. Clients use it to decide cursor visibility and to show
  the quiet indicator; tests use it to assert convergence.

Python and TypeScript bindings follow the controller pattern
(`bbc.pointer.move_to(x, y)`, `bbc.pointer.motion(dx, dy)`,
`bbc.pointer.buttons(execute=True)`, `bbc.pointer.status()`).

### 3.5 Coordinates

The client speaks frame pixels. The server maps frame pixels to the guest's
coordinate space using the current mode geometry it already has for
`GetScreenGeometry`: the displayed area's position and size in the frame and
the mode's pixel dimensions give graphics units (0 to 1279 by 0 to 1023,
which is the AMX ROM's space and the one OSWORD 64 reports). For software
that keeps its own space, the observer (section 4) reports in that
software's units and the loop's gain estimate carries the conversion.

## 4. The correspondence loop (server)

This is the #211 design notes made concrete. The loop runs on the emulation
thread from the pointer's tick, so everything it reads and emits is in
emulated time.

### 4.1 Observers

In decreasing fidelity, tried in this order, with the choice reported in
`PointerStatus`:

1. **Guest memory.** The guest's X and Y variables, found by the search of
   the second #211 note, with one change: the stimulus is the counts the loop
   is emitting for the user anyway, not an injected batch. Every emitted
   batch is a labelled perturbation, and the hand's natural wandering
   supplies the sign reversals and the other axis within a second or two, so
   nothing twitches on first contact; until the search converges the loop
   runs open at the default gain. The search reads RAM on the emulation
   thread (main, shadow and sideways RAM through the address-space views)
   and never writes it. It keeps bytes and little-endian pairs that moved by
   the batch or a small multiple or fraction of it, keeps clamped candidates
   so the screen edge does not defeat it, rejects coincidental counters by
   the sign reversals, and intersects across batches. The survivors are
   normally the ROM's pair (2^sx per count for the AMX ROM) and the
   application's own copy. Validated on every later batch, re-run when it
   stops predicting. Once a pair is found the observer reads only those few
   bytes each batch (tracking); the full scan runs only while searching, and
   a decorrelation returns to searching through the known descriptors first,
   since the likeliest cause is the guest software changing hands. The
   descriptor (addresses, width, gain, units, ranges) is library metadata,
   not code: a driver ROM's sidecar in `roms/` carries the ROM's pair and an
   application disc's sidecar a list, one entry per program on it that keeps
   a position (a disc may hold several programs with several mechanisms, and
   the BBC has no notion of a process, so the server cannot tell which is
   running and tries every entry; a `program` name on an entry is for the
   reader), so a stock preset starts warm and nothing is baked into Beebium;
   a per-user cache holds only what the search found for software without a
   sidecar; precedence is sidecar, then cache, then search, and every
   descriptor is validated before the loop trusts it. Known descriptors and
   what the search has found since power-on are recalled on every batch
   while nothing is tracked, never after a pause and never dropped for
   missing, since that recall is far cheaper than a scan and is what lets a
   program started later cohere within a batch (Rob, 2026-12-05). Which survivor to follow when the two
   disagree, the ROM's or the application's with its own clamping, is a
   measurement for milestone 3: the one whose clamping matches what the
   screen shows, which the sprite observer arbitrates when it exists, and
   the ROM's pair otherwise.

   Representations a guest may keep its position in, and where each
   stands (Rob's question, 2026-12-05): 16-bit OS graphics units (1280 by
   1024, origin bottom left) are the one shape the search finds unaided
   and a sidecar describes (the AMX ROM); a 16-bit pixel grid of the
   program's own, either axis ascending or descending, is sidecar only
   through `units: pixels` and edge ranges (Paintball); an 8-bit variable
   is sidecar only, by width 1, recalled and read as a byte; raw unbounded counts that wrap (the UTILS
   DIRECT driver, the Pointer ROM in user mode) have no screen meaning, so
   the loop stays open; joystick values in the MOS ADC workspace (the
   UTILS JOYSTICK driver) are read as velocity by most software, so there
   is no position to converge on; text cell coordinates (`*POINTER K`,
   menus) are not handled, though the frame metadata's per-region
   character geometry would make a `units: cells` descriptor cheap; BASIC
   integer variables (32-bit), split low and high byte tables as sprite
   games keep, and signed values are not handled. Cells, split bytes and
   signed forms are added only when a real program presents one.
2. **The drawn pointer.** The pointer sprite located in the framebuffer by
   differencing frames around an emitted batch; works for software that
   counts edges itself and observes what the user sees, a frame late. The
   screen-text library has the framebuffer access.
3. **None.** Open loop with the default gain, which is what every other
   emulator always is.

### 4.2 Controller

Error = target minus observed position, in guest units. Counts owed =
error divided by the gain estimate, bounded. The engine emits them at a
rate proportional to the error up to the ceiling, so the guest pointer's
velocity follows the hand's for small errors and closes a large jump (the
host pointer entering the view) in bounded time: 1,280 units at 4 per count
is 320 counts, about two thirds of a second at the 488-count ceiling, so an
entry jump starts the engine at the ceiling and eases off as the error
closes, and the bound (512 counts, just over a second's worth) may want to
come down once hover is measured. The loop is also what recovers the counts
software loses by polling OSWORD 64 (section 2.3).

**Superseded (2026-12-05): motion first, correction riding on motion.**
The position servo above was built and then amended four times against
the AMX ROM's basic Art (a frame-bounded step, a windowed hand speed, a
time-bounded in-flight horizon with no lead, a rest rule) and each round
moved the symptom rather than removing it: every threshold misbehaves
where the error hovers around one count, which is slow careful drawing,
"the worst possible moment" (Rob). A real mouse has no target: it turns
hand travel into counts deterministically and the guest integrates them,
and slow drawing is its best case. The replacement law, approved by Rob:
the host's movement becomes counts by the gain with a fractional
accumulator per axis (relative, as a mouse); the observer's error is a
bias, never a move: each frame the request is the hand's motion plus a
correction bounded to a quarter of that motion (the whole of it when the
error exceeds two cells, so entry still snaps under the pointer within a
short movement); an axis the hand did not move this frame requests
nothing, ever, which is the invariant that removes every uncommanded
excursion; lost and misread counts are drift the bias absorbs on the next
movement, not re-requested; edges and clamps have no special case, since
the guest simply moves again with the hand and the bias closes the
offset as it goes; the device's queue is capped at about two frames and
motion beyond it dropped, so nothing is banked. Converged keeps its
meaning and the cursor rule is untouched. The trade is that alignment
after a disturbance takes a little travel rather than being instant,
invisible with the host cursor hidden, against the guest never moving on
its own.

**Outcome (2026-12-05, same day): the servo is the law again.** Built as
ee5f01ba and d0f1d9bf, the motion-first law passed its synthetic tests and
failed under Rob's hand within minutes, as the four servo amendments had.
The decision was then taken on data: a server trace of every pointer event
and follower frame (`BEEBIUM_POINTER_TRACE_FILEPATH`) and a replay harness,
with Rob drawing the same circles, strokes and holds under each law in the
AMX ROM's basic Art. Replayed through both laws, his circles under the
servo: converged throughout, gap 4 to 7 units, no leaps; under motion-first:
100 to 170 frames a circle not converged, gap 15 to 45, 15 to 36 far
episodes a circle. The model's premise failed on a guest that misreads
counts: a bias bounded to a fraction of the hand's motion cannot close an
error that the misreads keep reopening, so the host cursor showed for
seconds at a time; the entry approach, meant for arriving over the display,
fired mid-stroke when that creeping error reached two cells and leapt 60
units; and a still hand was left wherever the drift had put it. The servo's
own jerks on his hand were five in four circles, each Art's coordinate
stepping backwards under interrupt latency and then catching up. Lessons:
no control law is tuned on a synthetic path again; a recorded hand is the
test. Pacing the emission to the hand (spreading a frame's owed counts
over half a frame instead of bursting at the ROM's ceiling) was then
measured against both traces: a first probe said it removed every misread,
but that probe's frames overran (Machine::run finishes the instruction in
progress), and with frames timed exactly the replay shows almost no
misreads with or without pacing, so it was withdrawn before commit. What
remains open is why Rob's live runs show Art's coordinate stepping
backwards (18/10/5/7 frames a circle in run 1) when a correct replay of the
same events into the ROM's *ART shows none: the live machine's ROM set and
IRQ chain, or the attribution of counts requested between frames in the
metric. The trace header now records the machine so a trace is
self-describing. Resolved the same evening: replaying the recorded events
through the real server reproduced the misreads, and the difference from
the rig was the frame phase. The server's follower frames run about 40,160
cycles and drift against the guest's 40,000-cycle field; the rig's exact
40,000-cycle frames held one phase, and only a few phases are bad. At a bad
phase the ROM serves the interrupt after the level line has changed for the
next count, so a lone count from rest reads backwards. Pacing a count or
two owed over half a frame (b7d1d6cd) removes every misread in the live
replay of both hands and leaves Paintball unchanged. The frame hook's
phase was left alone: a hand is not phase-locked and neither is a real
mouse; pacing is the fix and drifting frames merely exposed the fault.

### 4.3 Saturation, not fighting

When the observer reports the pointer not moving while counts are being
emitted, the guest is clamping: at a screen edge, or inside a constraint
the software imposes. The loop stops emitting toward the unreachable target,
owes nothing, and reports `constrained`. When the target comes back inside
the reachable region the error closes and `converged` returns. The host
cursor is never warped, in either mode.

## 5. The host side (clients)

One mode, hover, which the third #211 note calls uncaptured, with capture
kept as an explicit command for the rare software that needs it rather than
as a second mode the user must understand. With the ownership rule of 5.1,
hover over the display already feels like capture: host cursor hidden, guest
pointer under the hand, clicks delivered; in immersive mode the display fills
the screen and hover is capture in all but name. What capture adds (the user
is pinned by a guest constraint, the hand never meets the display's edge in a
purely relative-use program) is marginal on the Beeb, and what it costs (a
chord, a stolen first click, focus-loss rules, a title marker, a second mental
model) is exactly the part of every surveyed emulator its users complain
about.

### 5.1 Hover mode (the mode)

The host cursor is visible and the loop keeps the guest pointer under it
whenever it is over the machine view. Transitions:

- **Entering the view**: the client starts sending positions; the loop
  closes the gap within a fraction of a second. The guest pointer catches
  up to the host's, never the other way round.
- **Over the view, the guest taking the pointer**: the host cursor is hidden
  over the view and the guest owns the pointer. The guest shows whatever its
  software shows, as the real machine would: an arrow, a text cursor moving
  under `*MCURSOR ON`, or nothing. "Taking the pointer" is what the loop
  measures anyway: the counts it emits move the guest's counter. Nothing
  about recognising a drawn pointer enters this decision; a rule keyed on
  recognition would hide the cursor sometimes and not others with nothing on
  screen to say why, which is itself a jarring transition. The sprite
  observer is only one more way to close the loop.
- **Over the view, no observer**: open loop. The server cannot measure
  whether the guest is taking the pointer, so it claims nothing: the host
  cursor stays visible, the guest's pointer follows at the default gain, and
  the indicator offers capture. This is the fallback for unknown software;
  the perturbation search works on any RAM counter that moves with the
  edges, a game's own X and Y included, so it is rarer than it sounds.
- **The screen edge** is not a divergence case in practice: the guest clamps
  at its edge only when the host pointer has passed the display's edge, and
  there the host cursor is outside the view and visible anyway. The
  letterbox margins count as outside the display.
- **Guest not taking the pointer**: a dialog pinning its arrow, `*MOUSE
  OFF`, a BASIC prompt with the ROM idle. The counter does not move while
  counts are owed, the server reports the guest constrained, and the host
  cursor reappears where it is, at a distance from the guest pointer, which
  is informative rather than jarring and needs no indicator: a status-bar
  message was built and dropped as superfluous, since a pointer held at a
  dialog's boundary explains itself and the reappearing cursor makes it
  plainer. Clicks still go to the guest, at the guest pointer. A short
  hysteresis on both the constrained and the converged transitions stops
  the cursor chattering at a dialog's edge.
- **Leaving the view**: positions stop; the guest pointer stays where it was;
  the cursor is the host's again. No warp.
- **Showing the host cursor on demand**: one control, needing no heuristic:
  a "Show Host Pointer" toggle on the existing View menu (a state control,
  with the Linux equivalent on its View menu) keeps the host cursor visible
  over the display at all times, the guest pointer sitting under it; the
  loop is unchanged. It is also the debugging view of the loop. Amended
  2026-12-05, once the paced emission made the following good enough: the
  toggle became a "Host Pointer" submenu of three exclusive states, "Hidden",
  "Shown When Apart" (the default, the ownership rule) and "Shown"; "Hidden"
  trades away the reappearing cursor that announces the constrained state,
  a trade only worth offering when the guest rarely falls behind. A held
  modifier that reveals the cursor was built and dropped: Command, the
  natural key on macOS, already freezes the display for screen-text
  selection, and rather than find another key for a feature of unproven use
  Rob chose to add one only when a need appears.

Cmd-drag selection on macOS and its Linux equivalent keep working: the
display view already reserves the plain drag for the machine and the
qualified drag for selection.

### 5.2 Capture (a command, built only if needed)

"Capture Pointer", a command with a shortcut that is always honoured, for
software that uses the mouse as a purely relative device or that must pin the
user as it pins its arrow. Left by a chord (Ctrl+Alt as BeebEm, or the
client's immersive-exit chord), by focus loss or by the window closing, with
every button released on leaving. While captured the host cursor is hidden
and the view owns relative motion (macOS:
`CGAssociateMouseAndMouseCursorPosition(false)` with `NSEvent` deltas, as
games do; Linux: X11 pointer grab with XInput2 raw motion, Wayland pointer
constraints and relative pointer, which Qt 6 does not expose publicly). The
client sends motion events. On release the host cursor is shown where the
guest pointer is, when an observer gives that position, so nothing jumps. No
capture-on-click: a click over the display is the guest's. This is built
after the Linux client, and only if milestone 3's measurements turn up
software that hover cannot serve.

### 5.3 Velocity

In hover mode velocity needs no tuning: the guest pointer follows the host
pointer, whose motion the host already accelerates and scales to the user's
taste. Under capture the server converts a host delta into counts as
`delta_points * (guest_width_units / view_width_points) / gain`, with the
remainder carried (BeebEm's scaler), so moving the hand by a given distance
moves the guest pointer the same fraction of the screen that the host
pointer would have moved across the view. The gain is the observer's
estimate when there is one and the device's default (4 units per count for
the AMX ROM at `*SENSITIVITY 2`) when there is not. No per-client scaling
constants.

## 6. Tests, test-first

Core (`tests/`): the quadrature phase sequence for each direction and each
pin map, including Y's mirrored order on the RB2 map; the User VIA's CB1
and CB2 flags set under each PCR edge setting with no PCR knowledge in the
device; counted edges equal requested counts at 1x, 0.3x and 3x pacing on the
server's accounting; the backlog bound; saturation detection with a fake
observer; the pin map's unused bits read 1 and the RTC's exclusion on the
connector.

Integration (Python, from disc, never typed): a BASIC program that reads
OSWORD 64 after the test asks for a position, under the AMX Super ROM 3.41
on a Model B and M3.61 on a Master 128; the perturbation search finding the
ROM's X and Y and their gain, and the result cached; AMX Super Art drawing a
line between two requested points (the acceptance test of #211); the three
buttons through INKEY -107, -108, -109.

Client (macOS, Linux): hover enter and leave, view-to-frame mapping, which
events become `StreamPointer` messages and in what order, the ownership rule
turning `PointerStatus` into hide and show, the View menu toggle, buttons
released when the stream ends, selection drags unaffected.

**No client test may touch the host's real cursor.** `NSCursor.hide()` is
application-wide, `CGAssociateMouseAndMouseCursorPosition(false)` is
system-wide, posting `CGEvent`s moves the user's cursor, and
`QTest::mouseMove` on a `QWidget` moves the real pointer with
`QCursor::setPos` except under the offscreen platform. So each client puts
everything that touches the real cursor behind one `HostPointer` seam (hide
and show, dissociate and associate if capture is ever built, and the event
source), with a production implementation over `NSCursor`, `CGAssociate...`
and `NSEvent`, or `QWidget::setCursor` and `QMouseEvent`, and a test
implementation that records calls and lets a test feed events in. Tests
construct events in process and deliver them to the view or controller
directly (`NSEvent.mouseEvent(with:...)` to the handler; `QMouseEvent`
through `QCoreApplication::sendEvent`), never `CGEventPost`, `XTest`,
`xdotool` or `QTest::mouseMove` on a widget. The production `HostPointer` is
not linked into the test targets, so a test that reaches for it fails to
build. The real cursor behaviour is verified by hand on an acceptance build,
as every other front-end behaviour that touches the host is.

## 7. Software and the library

The AMX Super Art Master disc in hand is the Master release: its boot file
loads AMX Super ROM M3.61, Super Art M5.01 (two 16 KB images) and a support
ROM into sideways RAM W to Z with `*SRLOAD`, then asks for Ctrl-Break,
`*POINTER ON` and Ctrl-Break again before chaining the menu. With the mouse
emulated, a Master 128 preset that carries those four images as ROMs (as the
Music 5000 preset carries its library) boots straight into the menu, since
the boot file's first test is an OSWORD 64 that succeeds. The Model B
release (Super ROM 3.41, already in `roms/`, with the 3.61 utilities disc)
should be a separate preset: the catalogue at mybbcmaster.nl notes that
Super Art 3.61 "doesn't work well on real Master".

Six Model B discs are in hand for the compatibility matrix: AMX Art (the
original MODE 4 program, with the demos and the Icon Designer), Super Art,
Paintpot, Desk, Pagemaker and its font disc. Every one that has a readable
boot file follows the User Guide's recipe: `*POINTER ON`, `*KEY 10 CHAIN
"!MENU"|M`, `*BREAK`, with the Super ROM in a socket. So one Model B preset
with the 3.41 ROM, the mouse and `*POINTER ON` already in effect would boot
each of them to its menu; Pagemaker also needs its own ROM set, which is not
on the disc. The wider AMX corpus catalogued at mybbcmaster.nl (Desk, MAX,
PageMaker 1.3 and 1.7, Stop Press 1.9, Art 2.1, Utilities) is the source for
later rounds. Whether any of it enters the library is a curation decision.

## 8. Milestones

1. **Engine and device**: quadrature engine, pin maps, `amx-mouse` extension,
   the core tests, a test-only way to request counts; OSWORD 64 from disc on
   a Model B. No service yet.
2. **Service and hover, open loop**: `PointerService`, Python and
   TypeScript bindings, the macOS client's hover mode with the host cursor
   visible, the hold-to-reveal key and the View menu toggle. Two pointers
   that may drift, for one milestone.
3. **Observers and the ownership rule**: the passive memory search and its
   cache, the loop, `PointerStatus`, the hidden cursor over the display, the
   constrained indicator, the sprite observer if the AMX programs need it,
   and the measurements of 4.1 and 5.2.
4. **Linux client**: hover, with the Wayland question answered if capture
   is ever built.
5. **The RB2 tracker ball** (built 2026-12-04), then the 512 mouse: the RB2 pin map, their
   extensions, the RB2's ceiling; the Watford mouse and others as their
   wiring is confirmed. Capture, if milestone 3 showed a need.
6. **Library**: the AMX presets and whatever curation admits. Built
   2026-12-06: M3.61 in the library for the Master only, 3.41 re-keyed to
   the B family and B+, and the preset `model-b-disc-amx-mouse`. A Master
   AMX preset with M3.61 in bank 8 was built and dropped the same day: the
   Super Art Master disc expects no AMX ROM and loads its own, so no one
   Master configuration carries value. Then
   the discs (Art, Super Art, Paintpot, Desk, Database, Super Art Master,
   Pagemaker Plus utilities and fonts), the Pagemaker Plus 1.7 ROM set and
   MAX Desktop 1.2, each keyed to the mouse where it needs one; AMX Design
   followed with the PALPROM carrier (#335).

## 9. Open points

- `Via6522` calls `update_control_lines` on some CPU accesses to the port
  registers as well as once per tick, so the engine sees a few extra ticks
  under heavy polling: a count is slightly shorter, the number of counts is
  unchanged. A tick hook distinct from the register-access path would make
  the engine's time exact; not worth doing until something depends on it.

- The IFR gate (section 3.2): off by default; measure before adding.
- The AMX mouse's counts per inch: unknown, affects only the captured-mode
  default gain.
- Wayland pointer constraints from Qt 6 on the Pi: a client-round question.
- Whether the pointing device should also publish its buttons through
  `ControllerService` so a gamepad can drive them: not in this design, easy
  to add.
- #211's text should be corrected on the direction-plus-clock point once
  this outline is agreed.
