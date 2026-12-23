# Pointing devices on the User Port

The AMX Mouse as built, and the quadrature engine and seam behind it that
the tracker ball and the other mice will share. The design and its reasons
are in `docs/discussion/pointing-devices.md`; the survey of other emulators
in `docs/pointing/emulator-survey.md`; the AMX Mouse User Guide's text in
`docs/pointing/amx-mouse/`. The driving issue is #211.

State: milestones 3 and 5. The engine, the AMX wiring and the `amx-mouse`
extension are tested against the AMX Super ROM on a Model B and a Master
128, and the RB2 wiring and the `marconi-rb2-trackerball` extension against
the Softball disc's Paintball and the Acorn RB2 Pointer ROM; `PointerService`
carries a client's pointer to the device; the server finds the guest's own
pointer variables in memory and keeps the guest's pointer under the host's;
the macOS and Linux clients hide the host cursor over the display while the
guest is taking the pointer. The other mice follow.

## The parts and their roles

The whole is a loop with the guest's own software inside it. Reading from
the host inwards:

```
 host pointer (trackpad, mouse)
   |  position over the display, frame pixels, every button's state
   v
 client (macOS, Linux): PointerClient, PointerController
   |  StreamPointer                              ^ WatchPointerStatus
   v                                             |  converged, constrained
 PointerService ---------------------------------+
   |  target position                 ^ observed position
   v                                  |
 PointerFollower (the servo)    PointerVariableSearch (the observer)
   |  counts owed per axis            |  reads the guest's words each frame
   v                                  |
 QuadratureEngine -> PointerWiring -> User Port VIA lines
   |  edges in emulated time
   v
 the guest: driver ROM or program  ---- its X and Y words in RAM ----+
```

| Part | Where | Role |
|---|---|---|
| `QuadratureEngine` | `src/core/include/beebium/pointing/` | Turns counts owed into the four-phase edges a real mouse makes, in emulated time: whole cycles, the level settled before each pulse edge, the ceiling the ROM's latency allows, a count or two owed spread over half a frame, both axes over one horizon so a displacement closes on the straight line. Knows nothing of positions. |
| `PointerWiring` | same | Which port lines each axis and button drive; one table per device (AMX, RB2). |
| `PointingDevice`, `PointingDeviceRegistry` | `src/core/include/beebium/extension/` | The seam: a thing moved by counts with named buttons. A machine's devices register here. |
| `amx-mouse`, `marconi-rb2-trackerball` | `src/extensions/` | The two devices, one `QuadraturePointerExtension` body with a wiring and names each. |
| `PointerService` | `src/service/` | The gRPC face: lists devices, takes a client's stream of host positions and buttons, reports the relation between the two pointers. Owns the loop below per device. |
| `PointerFollower` | `src/core/include/beebium/pointing/` | The servo: each frame asks the engine for the whole error between the target and the observed position, through the gain. Defines converged and constrained. |
| `PointerVariableSearch`, `GuestRam` | same | The observer: finds and reads the words the guest keeps its pointer in, from the library's descriptors first, then its own memory of this session, then a passive search of RAM. |
| `PointerDescriptors`, the library sidecars | `src/server/include/beebium/server/`, `roms/*.json`, `discs/library/*.json` | Curated knowledge of where known software keeps its pointer and in what representation; the next section. |
| `PointerClient`, `PointerController` | `clients/macos/`, `clients/linux/src/app/` | Send the host pointer, hide or show the host cursor by what the server reports and the View > Host Pointer state, show the button legend in Peripherals. Never compute a mapping. |

The division of labour is the point: the client knows the host, the server
knows the guest, and nothing on either side recognises what is drawn. A
client is correct when it sends positions and obeys the status; a device is
correct when its edges are what the real hardware's would be; the loop is
correct when the guest's own variables say the pointer is under the host's.

## Describing where a program keeps its pointer

The observer can find a 16-bit position in BBC graphics units unaided, in
about a second of circling, and nothing else; everything else the loop
knows about a program's pointer comes from the library sidecar of the ROM
or disc that carries the program, as a `pointers` list. The schema is in
`docs/library-manifest.md`, "The pointer descriptors"; this section is the
procedure and the representations, because more programs will need
describing and each new representation is a schema decision.

**How the loop uses a descriptor.** On every attempt to find the pointer,
before its own cache and before any scan, the server reads every
descriptor of every fitted ROM and mounted disc and validates each against
the counts it is emitting: the words must move with the counts by the
stated gain, at least half of them, on both axes. A descriptor that fails
costs a moment and is tried again the next time tracking is lost. The
server cannot know which program is running (the BBC has no process), so
`program` is documentary and every descriptor is tried; a stale or wrong
descriptor is harmless, a right one makes the loop coherent within one
batch of counts instead of a second of searching. That is why Paintball,
CHAINed from a menu that keeps no position, is followed at once.

**How to establish one.** Mount the image, start the program, move the
host pointer in circles until the status shows converged, and read what
the search found from the per-user cache, `pointer-variables.json` in the
per-user state directory, written when the machine is stopped normally and
recording the addresses, widths and gain of every hit keyed by the fitted
ROMs (a trace, with
`BEEBIUM_POINTER_TRACE_FILEPATH` set, shows the observed position and the
search stage per frame but not the addresses); the Python client's
debugger can read the words to confirm. Then confirm in the code or
listing which routine writes those words and what it clamps them to
(`uvx oaknut-basic detokenise` for a BASIC program, a disassembly for
machine code), and write the entry with `notes` saying how it was
established. For a `pixels` grid, find the values the program takes at the
four edges of the display, not its clamps: Paintball draws at 4 + 2 x the
word, so its ranges are `[0, 635]` and `[507, 0]` with Y ascending. Run
`tools/library/validate_sidecars.py`, then the search again with the
sidecar in place to see the loop converge without scanning.

**The representations.** What the schema expresses today, and what is
known to exist and is not yet expressible. Each unexpressed form is added
to the schema only when a real program presents it, and the shape it will
take is noted so the addition is small.

| Representation | Example | Today | When needed |
|---|---|---|---|
| 16-bit, graphics units 0-1279 by 0-1023, origin bottom left | the AMX Super ROM's OSWORD 64 pair at &0DA6/&0DA8; AMX Design's &0708/&070A | `units: graphics`, `width: 2`, `ranges` = the clamps; also found unaided and placed at once | |
| 16-bit, the program's own pixel grid, either axis ascending or descending | Paintball's &0903/&0905, 0-635 by 507-0; Quest Paint's &0D92/&0D94, 0-319 by 255-0 | `units: pixels`, `ranges` = values at the display's edges; also found unaided and placed from its stops at the screen's edges, when they are the mode's pixels, twice them, or graphics units, or once both ends have been reached | |
| 8-bit, one byte per axis | MAX Desktop's Y at &570E | `width: 1`, read as a byte, with `pixels` ranges; found unaided as a word whose high byte stays 0 | |
| In shadow or sideways RAM | a Master or B+ program | `address_space: shadow` or `sideways:<slot>` | |
| Text cell coordinates | `*POINTER K`, menus moved by cursor keys | not handled; such software usually keeps no position (the Softball menus) | `units: cells`, mapped through the frame's per-region character geometry, which the server already publishes |
| Split tables, low bytes and high bytes at unrelated addresses | sprite games with X.lo and X.hi arrays | not handled | `x: { "low": "&...", "high": "&..." }` beside `address`, same width rules |
| Signed values | a position relative to a centre | not handled; the search treats a wrap as a wrong-way move | `signed: true` on the coordinate |
| BASIC integer variables | a program keeping `X%` and `Y%` | not handled; a 32-bit word at the variable's slot in the heap, which moves between runs | an address is wrong by construction; would need a name resolved through BASIC's variable list each attempt |
| Raw unbounded counts that wrap | the UTILS DIRECT driver, the Pointer ROM in user mode | no screen meaning, so no position to converge on; the loop stays open and the host cursor shows | nothing: the host cursor is the pointer |
| Joystick values in the MOS ADC workspace | the UTILS JOYSTICK driver | read as velocity by the software, so no position | nothing |
| Several programs on one disc with different mechanisms | the Softball disc: menus, DIRECT, JOYSTICK, Paintball | one descriptor per program that keeps a position; the rest need none | |

Two rules hold across all of these. The sidecar describes the software,
never Beebium: no address or gain is baked into the server, and a program
nobody has described still works through the search for the first form or
through the host cursor for the rest. And the server decides, not the
client: a client never learns an address, only converged and constrained.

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
- A count or two owed is spread over half a frame (`PACE_TICKS`, 10,000):
  a count's length is decided when it starts as the greater of the ceiling
  and 10,000 divided by the counts owed, so one owed count takes 10 ms, two
  take 5 ms each, and from five upwards the ceiling applies as before. The
  reason is the ROM's interrupt latency while it draws: at the ceiling the
  level line changes about 1 ms after the pulse edge, and the AMX ROM in
  *ART serves the interrupt 2 to 3 ms late at some points of its frame
  (p99 2.4 ms measured), so an isolated count asked from rest at a bad
  moment read the level after its next change and stepped the word one
  count backwards; the servo's closing of that gap next frame was the
  8-to-12-unit jerk seen under a slow hand. A real mouse moving slowly
  emits slowly and the ROM never misreads it; the ceiling is still the
  latency bound for working off a backlog. The fault hid from the test rig,
  whose frames were exactly 40,000 cycles and so a fixed phase against the
  guest's field; the server's frames run after each pacer slice, about
  40,160 cycles, and drift through every phase in about five seconds. The
  guarding test draws a slow circle in the ROM's *ART on drifting frames
  and fails unpaced. Replaying Rob's two recorded hands through the real
  server: 19 and 48 misread counts in the circles before, 0 and 0 after;
  Paintball on the RB2, which serves the ball within about 45 us, is
  unchanged.
- The two axes share one drain horizon, H = max(PACE_TICKS, ceiling x
  the larger axis's owed counts), and each axis's count length is
  max(ceiling, H / its own owed), so the larger axis runs at the ceiling,
  the smaller at the ratio, and a large displacement closes along the
  straight line instead of a 45-degree leg followed by an axis-aligned one
  (Rob saw the L on both clients; the old engine left the guest 65 units
  off the line on a 400-by-100 move, the shared horizon 15.5). The tail is
  harmonic because each count re-plans, so the axes end within a count of
  the line rather than at the same instant; the invariant tested is the
  remaining off-line distance, never more than one count of the smaller
  axis.

`request()`, `set_button()` and `owed()` may be called from any thread and
keep their state in atomics; `tick()` belongs to the emulation thread. Steps
happen in emulated time, so what the guest counts does not depend on how
fast the machine is run.

`PointerWiring` (`PointerWiring.hpp`) presents an engine at the port: for
each axis a Gray sequence of (pulse, level) per phase and the port B mask of
the level wave, and the three button masks. `AMX_POINTER_WIRING` is the
table above; the RB2 wiring (CB1 X1, CB2 Y2, PB3 X2, PB4 Y1, PB0 to PB2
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

## The extensions: the AMX Mouse and the Marconi RB2 Tracker Ball

A quadrature pointing device is a name, a wiring and its buttons over one
shared body, `QuadraturePointerExtension`: a plugin, like `acorn-rtc`,
attached to `user-port`, implementing `UserPortDevice` (driving CB1 and CB2
from the wiring on every tick and answering port B reads with the level
bits and buttons, unused pins 1, DDR honoured) and `PointingDevice`. The
port holds one device, so a pointing device and the real-time clock exclude
each other, as on the real connector. One stock preset attaches the mouse,
`model-b-disc-amx-mouse` (below); otherwise a user adds a device in New
Machine or on the command line.

`amx-mouse` ("AMX Mouse", `--amx-mouse`, `src/extensions/amx-mouse/`): the
AMX wiring, buttons `execute`, `move` and `cancel`, 2,048 ticks a count.

`marconi-rb2-trackerball` ("Marconi RB2 Tracker Ball",
`--marconi-rb2-trackerball`, `src/extensions/marconi-rb2-trackerball/`): the
RB2 wiring (CB1 X1, CB2 Y2, PB3 X2, PB4 Y1, buttons `left`, `middle`,
`right` on PB0 to PB2, active low; the same phase table as the AMX, since on
both axes the level line high at the pulse line's falling edge means right
and up), 1,024 ticks a count (976 counts a second, twice the mouse's): the
Softball disc's Paintball and the Acorn RB2 Pointer ROM both take IRQ1V and
read the direction within a median 39 to 45 us of the edge, 176 us at
worst over 500 counts on a lightly loaded machine, so half a count's 508 us
is ample. Paintball still loses about half a percent of counts at any speed,
its vsync handler reading port B and clearing the flags; the follower makes
them up. Paintball keeps its pointer at &0903 (0 to 635) and &0905 (0 to
507, counting upwards) and draws at 4 + 2 x the word, which is the first
`pixels` descriptor in the library (see "Finding and following"). The Acorn
RB2 Pointer ROM 0.03 is a 65C02 ROM: a Model B with it fitted does not
start, so it is offered for the Master 128 only, and on any Master 128: its
sidecar does not require the tracker ball extension, because a ROM that
requires an extension is dropped from the New Machine ROM pickers until the
extension is fitted, which the dialog's order (ROMs before peripherals)
makes non-obvious (Rob, 2026-12-04). All three of its modes read the ball:
`*POINTER U` keeps raw counts in its private workspace (HAZEL, &DBEF and
&DBF1 with the ROMs of the test rig) with no fixed relation to the screen,
so a host pointer stays open loop with it; `*POINTER K` moves the text
cursor with the ball, as observed; `*POINTER J` reads the port too but was
not seen to work. The ROM in user mode and the Softball disc's INTRO clash:
INTRO installs its own driver, which turns the buttons into keys, only if
IRQ1V still points into the MOS, and in user mode the vector is already the
ROM's, so at "Press RETURN or Centre button" the centre button does nothing
(press RETURN, or `*POINTER O` before booting the disc). Paintball installs
its own routine regardless and gets the ball and all three buttons either
way. The disc does not need the ROM.

The Softball disc holds four drivers in three shapes, all on one IRQ1V and
EVNTV skeleton. TBALL (built into INTRO, the UTILS option of that name, and
the saved copies CURS, DCODE, ECODE, FCODE and MCODE) turns every eight
counts into a cursor key through OSBYTE &99 and the buttons into DELETE,
RETURN and COPY; its two bytes are accumulators reset at eight, so the menus
have no position and nothing for the loop to follow, and the host cursor
rightly stays visible there. JOYSTICK writes two 8-bit values into the MOS
ADC results at &2BA to &2BD so ADVAL sees the ball. DIRECT keeps 16-bit X
and Y at code+3 and code+5 and the buttons at code+7, relocatable to &900,
&A00, &B00, &C00 or an address of the user's, free-running; Paintball
installs the same layout at &900 clamped to 0 to 635 and 0 to 507, which is
the disc's one sidecar entry. INTRO insists on BREAK before Paintball because
PBALL overwrites &900, where INTRO's driver lives.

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

## Finding and following the guest's pointer

The server does not trust the counts to arrive: the ROM loses them under
polling, the software clamps, and the first contact's assumption of
coincidence is only an assumption. So it observes where the guest's pointer
is and drives the error to zero.

**The observer** (`PointerVariableSearch`, `GuestRam`) finds the words the
guest keeps its pointer in, passively: the stimulus is the counts the engine
clocks out for the user. It has two regimes. Searching, it scans RAM (main,
shadow and sideways through the address-space views) once per batch of
counts and keeps the 16-bit words that moved with each axis by a consistent
step, dropping those that moved when the axis did not or moved the wrong
way, and keeping one that stopped at an extreme it had reached before; a
word that has survived a batch in each direction is a hit, and its step is
the gain. From a cold start the AMX ROM's X and Y are found in about a
second of circling the mouse, on a Model B and a Master 128 alike; a
scanning frame costs up to a millisecond on a Master. Tracking, it reads
only the found words each batch (under a microsecond a frame); a word that
ignores counts in both directions is dropped and the search resumes, trying
the known descriptors first, since the likeliest cause is the guest software
changing hands. The recall is immediate and on every batch while nothing is
tracked: the known and remembered words are tried alone for two batches,
then with a scan of RAM alongside, and the pause between scans applies to
the scan only. A sidecar's word is never dropped for moving wrongly (a clamp
at an edge, or a count the guest read the wrong way through a long plot);
it is set aside only when it ignores counts both ways or another word is
tracked, and is tried again the moment tracking is lost. To pass, a known
word must move by at least half the counts, since half of another word can
step by one unit. What the search found since power-on keeps the two-miss
rule but is likewise recalled before any scan. So a program started later
(Paintball CHAINed from the Softball menu) is followed within a batch of its
first move, measured at two batches after any still spell.

The search finds 16-bit words in any units, either way round, and learns
their gain only from readings of a settled axis: no count half done and the
pulse wave's last edge older than the guest's worst interrupt latency
(`PointingDevice::activity()`, the follower's `SETTLE_TICKS`, 3,000 VIA
ticks, above the 2.4 ms the AMX ROM takes at worst in *ART). Software that
counts on both edges of the pulse wave, as Quest Paint's and ConQuest's
drivers do, steps its word a unit an edge, two a count, so a word read
between a count's two edges is odd. The scan used to reject odd moves
outright, and the gain, learned from every reading, fell to one unit a
count, after which the word seemed to move twice as far as the counts
allowed and was dropped; so Quest Paint's pointer was never found. The gain
is now the power of two, up to 16, that all but one in ten settled steps are
multiples of (Quest Paint misses an edge now and then even settled),
believed once two settled readings have been an odd number of counts apart,
as a hand moving two counts a frame would otherwise double it; a known
word keeps its sidecar's.

Where a found word is on the screen is learned from where it stops. A word
that stays put for two batches in a row the way the counts push it, while
the host's pointer is at that edge of the screen or was within the last
second (the guest's arrives later, by the counts still owed), has stopped
there; a word still for one batch, or anywhere else, may be software busy.
A stop within a count of an extreme names the grid: across, the displayed
mode's pixels less one (319 in MODE 1, 159 in MODE 2, from the frame's
regions), twice them, or 1279; down, 255 or 1023; the other end is 0. A
stop at 0 fixes only the origin, and stops at both ends fix the map
whatever it is. An extreme the word has been beyond by more than a count is
ruled out (Quest Paint's driver steps to 256 and back within an interrupt),
and if one is left it is the mapping, so a word starting at 512 down is in
graphics units at once. There is no first-contact guess. Until both
coordinates are placed the observer does not report the pointer found
(PointerService's status is not MEMORY) and nothing converges; the follower
moves an unplaced coordinate open loop at the likeliest grid's gain, steers
a placed one closed loop on its own, and while the host's pointer is at an
edge keeps two batches owed towards it, dropping what is left when it
leaves, so that the guest's arrives and stops. A coordinate first found
after the hand's last visit to its edges waits for the next. Of two words
placed, the finer is followed: Quest Paint keeps &005C, about twice X
rounded to a step of 8, beside its driver's &0D92. A mirrored copy is
followed only after an upright one. The per-user cache keeps each word's
scale, origin and whether it is placed. With these rules the search finds
and places Quest Paint's &0D92 and &0D94 unaided, and MAX Desktop's &570C
and &570E with its sidecar's descriptor removed (Y a byte counting down the
screen, read as a word whose high byte stays 0).

Three more cases from the library's ROMs, each found unaided and then given
a sidecar entry so the next machine is immediate. The Wapping Editor runs
Quest Paint's driver and words on a 640-pixel screen, and is placed on 0 to
639. ConQuest's font editor keeps its pointer in zero page in two-pixel
units on a MODE 0 screen, 0 to 319 across 640 pixels, which no hypothesis
names; it is placed by the two-stops rule once both side edges have been
visited. A hypothesis for half the mode's width would place it after one,
and was left out on purpose: every added extreme is another way a drawing
area's own edge could be misnamed as the screen's. AMX Design drives the
mouse itself (a handler at &0A00 on IRQ1V, one User VIA interrupt a count)
and keeps graphics units at &0708 and &070A with different gains per axis,
2 and 4 a count by default; starting at 640 by 512, its words rule out
every other grid and are placed at once, so Design has no entry. Two
limits remain. A coordinate first found after the hand's last visit to its
edges stays unplaced until the next visit. A program that clamps short of
the screen, at a drawing area's edge, is mapped by two stops onto the whole
screen, and only a sidecar entry can say otherwise.

A `pixels` descriptor from a sidecar is followed too, its `ranges` giving
the word's values at the display's left, right, top and bottom edges (either
pair may descend, as Paintball's Y does), mapped linearly onto the frame. A
sidecar may say a coordinate is a byte (`width` 1): it is recalled and read
as one, mapped through the same `ranges`, and never found by the scan,
which stays 16-bit; a byte is never torn, though the one-frame doubt that
guards against a half-written word still applies to a leap of 128 or more.

**Descriptors come from the library first.** A ROM's or a disc's sidecar may
carry a `pointers` list (`docs/library-manifest.md`), one entry per program
on the image that keeps a position; the server reads every fitted library
ROM's and mounted library disc's entries on attach and tries them all before
anything else, validated against the counts it emits before the loop trusts
one. An entry's `program` name is for the reader: the server cannot know
which program is running, so it tries every entry. An off-by-one descriptor
is rejected and the search takes over. Next comes the
per-user cache, `pointer-variables.json` in the server's subtree of the per-user directory, keyed by
a hash of the fitted ROMs' SHA-1s with the MOS included, written when the
server stops normally and holding only what the search found for software
without a sidecar. With a sidecar or a cache entry the pointer is followed
within 0.2 s of emulated time. No address is in Beebium's code.

**The follower** (`PointerFollower`): a position sets the target; every
frame while a target is set the error between target and observed position
is turned into counts through the gain, with the remainder carried, so a
count the ROM lost is requested again. Converged means the observed
position is within 32 graphics units, one MODE 4 character cell, of the
target; a moving hand leaves the guest a frame behind, measured at 7 to 22
units, so a tighter definition was never true while moving. Constrained
means the guest has held its pointer more than a cell short of the target
through 48 clocked counts (about 100 ms; a program polling OSWORD 64 hard
lost 13 counts in a row, and 24 still gave false positives); while
constrained the server requests nothing, then tries again every half second
with at most 48 counts, so lost counts cannot leave the pointer stuck and
nothing is banked. A target off the screen clamps to the edge, which the
guest can reach, so it is converged, not constrained. Both flags change only
after holding for 100 ms, in the server, so no client debounces. A program
polling OSWORD 64 without pause still converges, in one to three and a half
seconds for a large move on a Model B, and may report constrained on the
way. The learned gain also scales motion events.

**The law was tried against alternatives and kept (2026-12-05).** Four
amendments (a frame-bounded straight step, a windowed hand speed, a
time-bounded in-flight horizon, a rest rule) and then a replacement law,
motion first with the observed error as a bias and the guest never moving
on an axis the hand had not moved, were each built, measured on synthetic
paths and found wanting under Rob's hand in the AMX ROM's basic Art. The
decision was made on two recorded traces of his drawing (see the trace
below), replayed through both laws against the model guest and the ROM:
on his circles the servo holds the guest 4 to 7 units from the finger,
never loses converged and never leaps, where the motion-first law drifted
15 to 45 units, showed the host cursor for spans of four to six seconds
(its bias, bounded to a quarter of the hand's motion, cannot close an error
the ROM's misread counts keep reopening), leapt 60 units when its entry
approach fired mid-stroke, and left a still hand 47 units off. The servo's
remaining jerks, five of 8 to 12 units in four circles, are each Art's own
coordinate stepping backwards (a count read the wrong way under the ROM's
interrupt latency while plotting) and then catching up. Paintball on the
RB2 was smooth under the straight-step amendment and remains the one case
the servo does less well, a zig-zag on diagonals; the history and the
numbers are in `docs/discussion/pointing-devices.md`, 4.2.

**The trace.** With `BEEBIUM_POINTER_TRACE_FILEPATH` set, the server
appends one line per pointer event received (time of receipt, cycle,
position or delta, buttons) and one per follower frame (target, observed
position, error, state, counts asked and owed, converged, constrained, the
search stage per axis) to that file, and `tests/pointer_trace_replay.hpp`
replays such a file through the follower over the model guest or an
in-process machine with the AMX ROM, placing each event in its frame by
time, with meters for stalls, cuts, reversals, flats and convergence lost
while still. A recorded hand is the test a synthetic path is not: two of
Rob's hands in the ROM's *ART, recorded 2026-12-05 under each law before
the pacing, are checked in under `tests/assets/pointing/traces/` with a
README naming the machine and the exercise, and `test_amx_mouse.cpp`
replays both through the in-process *ART rig on drifting frames, finding
the circles and the still hold from the events themselves, and asserts no
misread count, no jerk of 10 units or more and converged throughout (the
same test counts 20 and 32 misreads with the pacing removed). The proto
carries no client timestamp, so times are the server's.

**`PointerStatus`** reports the observer in use (`MEMORY` once a hit is
validated, `NONE` otherwise), the observed position in frame pixels (the
estimate, when `NONE`), `converged` and `constrained` as defined, the counts
owed and the last sequence applied, on change only.

## The macOS client

Hover mode. A `HostPointer` protocol owns everything that touches the real
cursor and the real events; its production conformance is file-private to
its own file, so no test can name it, a test scans the test sources for the
real-cursor APIs and fails on any mention, and the controller runs entirely
through the protocol. `PointerController` turns the display view's plain
mouse events into `PointerEvent`s: the position through the existing frame
coordinate mapper, `left_display` on leaving the display or the view
(letterbox included), the full button state every event, a monotonic
sequence per stream. Left is the device's first button, right its third,
middle its second, and Option with the left button is middle for one-button
devices. Command never reaches the guest: Cmd-drag stays screen-text
selection and a Cmd-click is dropped.

The host cursor follows ownership. It is hidden over the display while the
observer is in use, converged and not constrained, and shown otherwise:
over the letterbox, outside the view, while constrained, while the guest is
still catching up, and whenever no observer exists. Hiding is a transparent
per-view cursor installed through the view's cursor rects, never
`NSCursor.hide()`, so AppKit confines it to the view and restores the real
cursor on leaving, deactivation, close and disconnect. The View menu's
"Host Pointer" submenu (spec 15) holds the three states "Hidden", "Shown
When Apart" and "Shown", persisted in the user defaults, "Shown When Apart"
the default and the rule above; "Shown" shows the cursor always and
"Hidden" hides it over the display always, the loop unchanged in each. It
replaced the "Show Host Pointer" checkmark on 2026-12-05, once the paced
emission made the following good enough that a user may choose to forgo
the reappearing cursor.
Nothing announces the constrained state: the host cursor reappearing at a
distance from a pointer held at a dialog's boundary explains itself. No
decision is debounced in the client: the server's flags carry the
hysteresis.

`PointerClient` lists the pointers once on connect (peripherals are fixed at
machine start), opens one stream per device, watches the status, and ends
the stream on disconnect and window close, which releases the buttons and
lets the server stop. With no pointing device attached nothing is sent and
the view behaves as before.

## The Linux client

The same shape in Qt. One owner of the host cursor over the display widget
(`HostPointer`, with its production conformance `SystemHostPointer.cpp`
compiled into the `beebium` program only, so no test can link it, and a guard
test that fails on any mention of the real-cursor APIs in the tests; six
immersive-mode tests that had moved the real cursor were rewritten without
it). `PointerClient` lists the devices on connect and holds one event stream
and one status watch per device, resuming them when the server recovers on
the same connection after the watchdog; `PointerController` turns the
display widget's plain mouse events into events through the picture mapping
screen-text selection uses, with the full button state and a sequence
number. Alt is the selection qualifier on Linux: an Alt press and the drag
that follows reach the selection and never the guest, Alt held alone still
moves the guest's pointer, and the host cursor shows while a selection is
live. Hiding is a blank cursor on the display widget alone, composed with
immersive mode's idle hide so that either may hide and the cursor shows only
when neither wants it hidden; the View menu's "Host Pointer" submenu holds
the same three exclusive states as on macOS, persisted in the client
settings, "Shown When Apart" the default, and "Shown" does not stop the
idle hide. In immersive mode, while the machine has a pointing
device, mouse motion does not raise the exit bar (it would sit over an AMX
desktop's menu bar); the keyboard shortcuts leave immersive mode and show
the sidebar and status bar. Without a pointing device the bar behaves as
before.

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

## The AMX ROMs and the presets

The AMX driver ROM exists in two releases, both headed "AMX Mouse Support"
and both in the library: the Super ROM 3.41 for the Model B family and the
B+ (`roms/amx-super-rom_3_41`), and M3.61, the Master 128 release
(`roms/amx-super-rom_m3_61`, extracted from the RomI file on the AMX Super
Art Master disc). Each sidecar's `models` offers it on the machines it was
made for, so the Master's ROM picker shows M3.61 and not 3.41, though 3.41
runs on an emulated Master. M3.61 differs in two ways. It is 65C02 code, so
it needs the Master's CPU. And `*MOUSE ON` (and `*POINTER ON`) only mark
the ROM's workspace byte: the driver starts at the next Ctrl-Break, when the
ROM claims a page of hidden RAM and a page of main memory for an IRQ1V
trampoline, raising PAGE to &F00, through the Master's service calls; 3.41
enables the VIA at once. A program that turns the mouse on and reads OSWORD
64 straight away sees no movement on M3.61 until that Ctrl-Break. Both keep
the pointer in the same words, &0DA6 and &0DA8, four units a count at the
default sensitivity, clamped to 0-1276 by 0-1020; the sidecars carry that,
so the server finds the pointer from the sidecar as soon as the hand moves.

One system preset carries the mouse: `model-b-disc-amx-mouse` ("Model B
(Disc), AMX Mouse"), a 1770 DFS Model B with 3.41 in slot 13 below the DFS.
The Master has none, by decision (2026-12-06). A Master AMX preset with
M3.61 fitted was tried and dropped: the Super Art Master disc's boot file
tests OSWORD 64 first and, finding a driver, skips loading its own driver
and the Super Art ROMs into sideways RAM, so the disc then gives the ROM's
plain `*ART` with the menu's Super Art entries dead and the fill tool a
question mark; a Master preset without the ROM has no `*ART` without a
disc. Neither configuration serves both uses, so on the Master a user adds
the mouse to a plain Master 128 for the disc, or fits M3.61 from the ROM
picker for `*ART` from ROM.

The AMX software is in the library too, keyed to the hardware (2026-12-06).
The Model B discs AMX Art, Super Art, Paintpot, Desk and Database each
require the mouse and the Super ROM 3.41, and are offered on the B family
and B+; the library's reasons read "Needs the AMX Mouse fitted" and "Needs
the AMX Super ROM 3.41 ROM" when either is missing. AMX Super Art (Master)
requires only the mouse: its boot file `*SRLOAD`s its own driver and the
Super Art ROMs into banks W to Z, so on a Master with the AMX ROM already
fitted the boot file skips that load and the disc gives the ROM's plain
`*ART` without Super Art's options. Pagemaker Plus is a two-ROM set,
`amx-pagemaker-plus_1_7`, the program and its support ROM, which puts its
own handler on IRQ1V and so needs neither the Super ROM nor, strictly, the
mouse (the cursor keys and f0 work it); its utilities and fonts discs are
library items that require the set and the mouse, and their descriptions
say that the disc is not the program. MAX Desktop 1.2 is a language ROM
with its own CB1/CB2 handler, needing neither the mouse nor the Super ROM,
and keeps its pointer in its own words (x two bytes, y one byte, in pixels,
y counting down the screen), which its sidecar gives. Where a program keeps
only the driver's position (Art, Super Art, Desk, Database, Pagemaker) the
ROM sidecar's entry already covers it; Paintpot's own clamped copy has an
entry of its own. The images are the ROM Library's known-good ones where it
has them, which each sidecar's `source` cites. AMX Design 1.00, a 32K
PALPROM whose halves switch on reads of &BFxx, came in with the PALPROM
carrier (#335). It needs no AMX ROM: it has a mouse driver of its own,
reading the User VIA through its own interrupt handler, and its sidecar
requires only the mouse (the driver can also read a joystick through OSBYTE
&80, but no way to choose that was found in the program). The Watford
mouse software that came in with the carrier, Quest Paint, the Wapping
Editor and ConQuest's font editor, likewise drives the mouse itself and
needs no AMX ROM; each has a `pointers` entry, established as the observer
section records.

## Trying it by hand

The AMX preset is enough, since the ROM carries a painting program of its
own; so is a Model B with the DFS, the AMX Super ROM 3.41 in a high
sideways slot and the `amx-mouse` extension, or a Master 128 with M3.61
fitted and the mouse attached. At the prompt, `*POINTER ON`,
Ctrl-Break, then `*ART` starts it (the full Super Art disc adds what the ROM
leaves out; basic painting works without it); on the Master the Ctrl-Break
is what starts the driver. With an AMX disc in drive 0, Shift-Break boots
its menu. The
host cursor is visible until the arrow has converged within a character
cell, then hidden over the display, and back when the software holds its
pointer or the pointer leaves the display. Confirmed by hand on macOS and
on a Raspberry Pi 400 (2026-12-04).

## Testing

`tests/test_amx_mouse.cpp`: the phase sequence per axis per direction; one
count raises one interrupt flag whichever edge the PCR selects, on a real
`Via6522`; the edges counted equal the counts requested at any speed; the
bound, including across a reversal within a count; the level wave's hold
after each pulse edge; a reversal part way through a count loses no edge;
unused pins and active-low buttons; the registry listing; the port refusing
the mouse and the clock together; and, on a Model B under MOS 1.20 with the
AMX Super ROM 3.41 and a Master 128 under MOS 3.20 with M3.61 (given the
Ctrl-Break its driver waits for), the ROM's OSWORD 64 coordinates following
requested counts at four units each in both directions on both axes, and
the three buttons. The ROM test runs
`tests/assets/pointing/read_mouse.asm` from a beebasm disc; it reads the
mouse only when the test asks, for the reason above.

`tests/test_pointer_follower.cpp`: the candidate filter on synthetic RAM,
convergence on the AMX ROM rig against the ROM's words as oracle, a move
landing within a cell at 1x, 0.3x and 3x pacing on the server's accounting,
a held pointer reporting constrained with nothing banked, a validation miss
under polling not dropping the observer, the two regimes, a warm start from
a sidecar and from the cache, and a wrong sidecar rejected.
`tests/test_grpc_pointer.cpp`: the service's validation and the status
stream's first message. `clients/beebium-python-client/tests/test_pointer.py`:
two positions moving the ROM's coordinate by the expected units, buttons
through OSWORD 64, the stream's end releasing them, the error sentences, an
empty list without the extension. The macOS `PointerControllerTests`: the
mapping at two window sizes, sequence numbers, each button and Option as
middle, Command and a live selection reaching nothing, leaving the view and
the letterbox, every observer, converged and constrained combination to
hidden or shown, the View toggle, and the guard that no test names a
real-cursor API.
