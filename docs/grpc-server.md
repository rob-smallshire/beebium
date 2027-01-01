# Beebium gRPC Server Interface

Beebium provides model-specific server executables that run the BBC Micro emulator as a headless server, exposing video output, keyboard input, and debugging via gRPC.

## Available Executables

There is one server executable per machine variant (`beebium-model-b`, `beebium-model-b-plus`, `beebium-model-b-integra-b` and so on), each containing only the hardware emulation for that machine. The full list, with what each machine provides, is in [cli.md](cli.md); the ROMs each loads by default are in [deployment.md](deployment.md).

## Building

See [building.md](building.md).

## Running the Server

```bash
./src/server/beebium-model-b [options]
```

All arguments are optional. By default, the server loads the appropriate MOS ROM and BBC BASIC II for the machine type.

### Arguments

| Argument | Default | Description |
|----------|---------|-------------|
| `--mos <filepath>` | Machine-specific | Path to MOS ROM |
| `--rom <slot>:<filepath>` | Slot 15: bbc-basic_2.rom | Load ROM into sideways slot (0-15) |
| `--rom-dir <dirpath>` | Auto-detected | ROM directory path |
| `--port <port>` | 48875 | gRPC server port (use 0 for dynamic allocation) |
| `--tape <filepath>` | - | Insert a UEF, CSW or WAV tape and play it (see [cli.md](cli.md)) |
| `--wait[=mode]` | - | Delay emulation start (see [cli.md](cli.md)) |
| `--info` | - | Print machine info as JSON and exit |
| `--help` | - | Show usage |

### Examples

```bash
# Use all defaults (recommended)
./beebium-model-b

# Replace BASIC with Forth in slot 15
./beebium-model-b --rom 15:forth.rom

# Add DFS in slot 14
./beebium-model-b --rom 14:dfs.rom

# Multiple ROMs
./beebium-model-b --rom 14:dfs.rom --rom 13:viewsheet.rom

# Override ROM directory
./beebium-model-b --rom-dir /my/roms

# Machine discovery
./beebium-model-b --info
```

The server runs until interrupted with Ctrl+C.

### Machine Discovery

The `--info` flag outputs machine information as JSON:

```json
{
  "executable": "beebium-model-b",
  "machine_type": "ModelB",
  "display_name": "BBC Model B",
  "version": "0.1.0",
  "default_mos_rom": "acorn-mos_1_20.rom",
  "default_language_rom": "bbc-basic_2.rom",
  "default_language_slot": 15
}
```

Frontends can use this to enumerate available machine types.

See [deployment.md](deployment.md) for ROM discovery and installation details.

## gRPC Services

All core services are defined in `src/service/proto/`. The major services are documented below. Additional services (AudioService, DiscService, IndicatorService, SidewaysService, TubeService, SerialService, CoprocessorDebuggerControl) are defined in their respective proto files; ExtensionUiService, which serves extensions' control panels, is in `src/core/extension-api/proto/extension_ui.proto`. Extension-provided APIs (e.g. `AunService`) are not gRPC services of their own: they are reached through [ExtensionRpc](#extensionrpc).

`AudioService.SubscribeAudio` serves several streams at once: each subscriber sees its own continuous 48 kHz stream, with its own drops and `sequence` as the global produced index of each chunk's first sample (see `docs/sound-subsystem.md`, Several subscribers).

**Watch streams compare with what they sent.** A stream that sends a status at once and then again on each change must fix every baseline it compares with (a sequence number, a cycle count, a running flag) before it writes, and never from a reading made after the write: a change between the two would count as already reported, and if nothing else changed the client would never hear of it. Take a baseline that is in the message from the message itself, and read one that is not, such as a sequence number, before filling the message in, so that a change in between is sent twice and not missed. Later readings are compared with what was last sent. Three streams once had this wrong: `KeyboardService.WatchTypingStatus` lost a run made just after the first status, `SystemService.WatchServerStatus` a reset or a `SERVER_STATUS_GUEST_READY` that came while READY was being sent, and `EconetService.WatchEconetStatus` a change made just after the first snapshot. To test for it, make the change happen inside the gap, through something the service calls there, and do not wait for a loaded machine to do it (`tests/test_grpc_keyboard.cpp`, `tests/test_grpc_system.cpp`).

### VideoService

Streams video frames from the emulator.

**Proto file:** `src/service/proto/video.proto`

#### GetConfig

Returns video configuration.

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto video.proto \
  localhost:48875 beebium.VideoService/GetConfig
```

Response:
```json
{
  "width": 736,
  "height": 576,
  "framerateHz": 50
}
```

#### SubscribeFrames

Streams frames as they complete (at VSYNC, ~50Hz).

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto video.proto \
  localhost:48875 beebium.VideoService/SubscribeFrames
```

Each frame contains:
- `frameNumber` - Monotonically increasing frame counter
- `width`, `height` - Frame dimensions (736×576)
- `pixels` - BGRA32 pixel data (~1.7MB per frame)
- `cycleCount` - Emulated CPU cycle at which the frame completed

#### CaptureFrame

Returns the frame the machine completed at or after an emulated cycle
(`cycleCount >= afterCycle`): the current frame if it already qualifies,
otherwise the next to complete, never one stamped earlier. Frames completing
while the request waits are examined as they are published, so the one
returned is the first to qualify however busy the server is. Only the latest
frame is held, so a qualifying frame that completed before the request arrived
cannot be returned once a newer one has replaced it. The machine must run for
a later frame to complete; the server waits up to `timeoutMs` (default 5000,
at most 60000) and then fails with `DEADLINE_EXCEEDED`.

```bash
grpcurl -plaintext -d '{"afterCycle": 4000000, "timeoutMs": 2000}' \
  -import-path src/service/proto -proto video.proto \
  localhost:48875 beebium.VideoService/CaptureFrame
```

#### GetScreenText

Reads text from the display, whatever mode is producing it. The caller selects
in pixels -- the one coordinate system every mode shares -- and the server
chooses a reading strategy per band of scanlines, so a split screen is read a
band at a time and the caller never learns which mode produced what.

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto video.proto \
  localhost:48875 beebium.VideoService/GetScreenText
```

Request fields, all optional:
- `region` - `{x, y, width, height}` in frame pixels; the whole display when
  unset, and clipped to it rather than rejected
- `search` - `ALIGNED` reads only text on the character grid, which is what a
  snapped drag wants; `ANYWHERE`, the default, also reads text placed freely
  with VDU 5 and is a strict superset of `ALIGNED`. Honoured by strategies that
  recognise glyphs in pixels
- `layout` - `ROWS` (default) gives each grid row its own line; `FLOWED`
  rejoins a line that wrapped at the right edge
- `characters` - which meaning a MODE 7 byte carries. `CODES`, the default,
  takes the byte at face value, so `[`, `]` and `^` come back as themselves and
  a copied BASIC listing keeps its assembler blocks and its exponentiation.
  `DISPLAYED` reports the glyphs the SAA5050 actually drew for the eleven codes
  where its repertoire differs from ASCII -- arrows, fractions, a division sign
  -- for capturing a teletext page as it looked. Only the caller knows which was
  meant, so the mapping is the server's and the choice is theirs
- `holdId` - read a screen held by `HoldScreen` rather than the live one, so
  the reading describes the still the caller is looking at (see below).
  `NOT_FOUND` when the hold is unknown or has expired

Response:
- `supported` - whether any band of the region had a strategy that could read
  it. Distinct from readable-but-empty: a display that was read and found to
  hold no text is supported with no runs, whereas a display no strategy can
  read is unsupported. MODE 7 is read exactly from the character grid; MODEs
  0-6 are read by recognising glyphs in the pixels
- `runs` - each a piece of text, its pixel bounds, and the cell geometry it was
  read with, so a client can highlight or snap to exactly what it captured
- `runs[].cells` - the run's cells in reading order, each with its own `bounds`
  and a `matched` flag. A client highlighting what was read uses these rather
  than the whole run's bounds, which spans unmatched cells too: an unmatched
  cell had ink no glyph fit and copies as a space, so painting it would dress a
  failed read up as a success. A genuine space *is* matched. Empty from the
  teletext strategy, whose cells are exact characters and all matched
- `text` - the runs joined by `layout`, lines separated with LF. Every cell
  contributes a character, including the unmatched ones, so columns stay
  aligned, and **every row of the region contributes a line, including the
  blank ones** -- the gap between paragraphs is part of what was on screen.
  Trailing blank rows are stripped, because a screen is 25 rows tall whatever
  is written on it and a copy should not end in the empty part. Leading blank
  rows are **kept**: they position everything after them, so dropping them
  would leave a caller that finds a line here and then reads that row back
  with a row-indexed call off by however many went
- `unreadableCells`, `ambiguousCells` - cells a strategy could not identify at
  all, and cells it read but could not pin to one character because the font
  draws two the same. Both zero for MODE 7, whose cells are exact codes

#### GetScreenGeometry

Reports the character grid the display implies, per band, in frame pixels. It
exists separately from `GetScreenText` because snapping a drag has to happen
while the drag is in progress, when the client has nothing to send yet; one
call on mouse-down is ample.

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto video.proto \
  localhost:48875 beebium.VideoService/GetScreenGeometry
```

Takes an optional `holdId`, to report the grid of a held screen rather than the
live one.

Every band reports a grid, including one no strategy can read text from: where
the cells are and what is in them are separate questions. Each band carries
`top`/`bottom`, the cell size, the `columnPitch`/`rowPitch` step, and the grid
origin. The pitch is not the cell size -- MODE 3 and MODE 6 put an
eight-scanline glyph on a ten-scanline pitch and blank the two spare lines.

Observed geometries: MODE 7 is one band of 16x20 cells over 500 scanlines;
MODE 4 is 8x8 over 256; MODE 6 is an 8x8 cell on a `rowPitch` of 10.

#### GetTeletextScreen

Reads the MODE 7 screen as attribute-rich cells: the SAA5050's per-cell state,
resolved by the chip. For plain text, use `GetScreenText` instead -- it reads
every mode, and copy uses it. `GetTeletextScreen` is the way to the one thing
`GetScreenText` does not carry: each cell's foreground and background colour,
character set (alpha / contiguous / separated graphics), concealment, flash,
double-height half, cursor, and whether it is a control code.

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto video.proto \
  localhost:48875 beebium.VideoService/GetTeletextScreen
```

Takes an optional region (`row`, `column`, `rows`, `columns`) and a `layout`.
Returns `active` false in any non-MODE-7 mode, where the cells describe whatever
was last shown in MODE 7 rather than anything current, so a caller must check
it. The attributes are captured after the control codes are resolved, so nothing
downstream re-runs the serial codes to know what a cell looked like; the same
capture feeds the teletext strategy behind `GetScreenText`. The `text` field is
provided for a caller already holding the cells, and is the same conversion
`GetScreenText` returns for a MODE 7 band.

#### GetScreenSource

Where the screen the video shows lies in memory: the memory region it fetches
from (`main_ram`, or `shadow_ram` on a B+ or B+ 128K while ACCCON bit 7 shows
it; never `shadow_ram` on an Integra-B), the CPU address of the first displayed
byte, the bytes a frame displays, and where a read continues past &7FFF. All are
computed from the live 6845 start address and geometry, the System VIA latch's
screen size and the paging, not from a screen mode; see
[video-subsystem.md](video-subsystem.md#which-memory-the-video-reads).

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto video.proto \
  localhost:48875 beebium.VideoService/GetScreenSource
```

#### HoldScreen and ReleaseScreen

Holds the screen as it stands, so a selection reads the still it was drawn on
rather than whatever the machine has drawn since.

A reading depends on four things that move independently: the pixels, the band
geometry, the teletext grid, and the font in RAM, which `VDU 23` can redefine at
any moment. Read at four different instants they describe a screen that never
existed, and on a moving display the text a user copies is not the text they
selected. `HoldScreen` captures them together; `GetScreenText` and
`GetScreenGeometry` then take a `holdId` and read the capture.

```bash
grpcurl -plaintext -d '{"includeFrame": true}' \
  -import-path src/service/proto -proto video.proto \
  localhost:48875 beebium.VideoService/HoldScreen
```

The grid comes back with the hold, so holding costs no more round trips than
fetching the geometry alone did -- and the geometry cannot then describe a
different frame from the pixels. With `includeFrame` the captured still comes
too, in the same shape the frame stream carries, so a client can display exactly
the picture its reads will be made against rather than whichever frame it last
drew.

**The emulator keeps running.** A hold is a copy, not a pause: nothing about
holding a screen reaches the machine or any other client.

Naming a hold that is unknown or has expired fails with `NOT_FOUND`. Falling
back to the live screen would be the very confusion holding exists to prevent,
and it would be silent.

Holds expire (five minutes) so a client that dies does not leak one, and the
server keeps a bounded number, dropping the oldest. A client that has finished
should call `ReleaseScreen` rather than wait for either.

### KeyboardService

Controls the BBC keyboard matrix.

**Proto file:** `src/service/proto/keyboard.proto`

#### KeyDown / KeyUp

Press or release a key by matrix position.

```bash
# Press key at row 4, column 1
grpcurl -plaintext \
  -import-path src/service/proto -proto keyboard.proto \
  -d '{"row": 4, "column": 1}' \
  localhost:48875 beebium.KeyboardService/KeyDown

# Release the key
grpcurl -plaintext \
  -import-path src/service/proto -proto keyboard.proto \
  -d '{"row": 4, "column": 1}' \
  localhost:48875 beebium.KeyboardService/KeyUp
```

#### GetState

Returns the current keyboard matrix state.

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto keyboard.proto \
  localhost:48875 beebium.KeyboardService/GetState
```

Response:
```json
{
  "pressedRows": [0, 0, 0, 0, 2, 0, 0, 0, 0, 0]
}
```

Each element is a bitmask of pressed columns for that row.

### ControllerService

Sets the controls of the controllers a person holds: a joystick today, and
handsets, mice and light pens as they arrive. A controller publishes named
controls in its own vocabulary, each an axis (0 to 65535, centre 32768) or a
button; the client maps host controls onto those ids and applies any dead
zone or inversion itself. Served on every machine; see
`docs/analogue-port.md`.

**Proto file:** `src/service/proto/controller.proto`

- `ListControllers`: each attached controller's id (its extension instance
  id), display name and controls, in order. Empty with none attached.
- `GetControls(controller_id)`: every control's current value.
- `SetControls(controller_id, values)`: applies the values in order, or none
  of them. NOT_FOUND for an unknown controller; INVALID_ARGUMENT for an
  unknown control, a value of the wrong kind, or an axis above 65535, with a
  sentence in the status details.

```bash
# On a server started with --joystick: push stick 1 hard left and press fire 1
grpcurl -plaintext \
  -import-path src/service/proto -proto controller.proto \
  -d '{"controllerId": "joystick", "values": [{"id": "stick1.x", "axis": 65535}, {"id": "fire1", "pressed": true}]}' \
  localhost:48875 beebium.ControllerService/SetControls
```

#### Type-ahead and guest readiness

`TypeQuickly` queues text, which the server types by pressing keys in the
matrix, paced in emulated time. It presses nothing until the guest is ready for
input: `TypingStatus.guest_ready`, also on every `WatchServerStatus` event, with
a `SERVER_STATUS_GUEST_READY` event when it is set. That is the first time,
after a reset, that the guest removes a character from the MOS keyboard buffer:
an opcode fetch at the address held in the REMV vector (&022C) with X = 0. Every
MOS text-input path (OSRDCH, OSWORD 0, INKEY) makes that call, whatever the
language and with or without a Tube, and the vector is read rather than a MOS
address assumed (IBOS moves it). A reset clears it.

A reset of any kind -- power-on, Break pressed, a reset without Break -- also
discards the string being typed and every string queued behind it, releasing
any key held for it: what was typed of them went with the old session, and the
rest must not arrive in the new one (#206). `TypingStatus.discarded_by_reset`
counts what was discarded since text was last queued or the queue cleared, and
the clients' waits for typing raise on it. Text queued after the reset, or while
Break is held, is for the new session and waits for the guest to be ready. The
pacing is 80 ms a character at 2 MHz (40 ms down, 40 ms up), 12.5 characters
an emulated second whatever the speed multiplier.

Earlier is too early. Keys pressed while the MOS resets are lost (with
`*RUN !BOOT` typed 0.0, 0.1 and 0.3 emulated seconds after power-on a Model B
said "No such variable", "File not found" and "Syntax error"), and, while the
ROMs take their reset service calls, read as reset options (an Integra-B started
without its filing system). The MOS enabling the keyboard interrupt is not
enough either: it scans once straight afterwards and ignores a key already down.

A guest that never asks the MOS for typed input -- a program scanning the
keyboard itself, a machine stopped at "Language?" -- holds the queue, and a
`TypingStatus` with `guest_ready` false and characters pending says so.
`KeyDown`/`KeyUp`, for game control, are never held.

The server gives no verdict on how long is too long, since a long `!BOOT`
before the first prompt is legitimate. `TypingStatus.cycles_since_reset` counts
the emulated cycles since the last reset began (power-on, or Break pressed), and
`WatchTypingStatus` pushes it as it advances while the guest is not ready, so a
client budgets its own wait. The clients' waits for typing and for readiness
take that budget in emulated seconds (`ready_within`, default 5: a normal boot
takes well under one) and, when it runs out, raise naming the held queue and
pointing at `KeyDown`/`KeyUp`; no budget waits indefinitely.

### CassetteService

The cassette deck behind the Serial ULA's cassette interface. There is one
deck, so no drive number anywhere. The deck is the user's transport: inserting
leaves it stopped at the start, and play is a separate request. The tape moves
only while the deck plays or records and the machine's motor relay (Serial ULA latch bit
7, at &FE10) is closed. Served on every machine, beside `DiscService`; see
[cassette.md](cassette.md).

**Proto file:** `src/service/proto/cassette.proto`

| RPC | Behaviour |
|-----|-----------|
| `InsertTape` | Insert the tape at `url`, a `file://` URI or an absolute path on the server's host. Its format, UEF, CSW or WAV, is judged by content, not by its name; a WAV plays through a model of the machine's cassette input (see [cassette.md](cassette.md)). The optional `channel`, `"left"` or `"right"`, chooses a stereo WAV's channel; without it the louder over the first 10 s is played, and any other value is refused. The deck is left stopped at 0. Refused with `DECK_OCCUPIED`, naming both tapes, when a tape is already in, and with `INVALID_IMAGE` for a file in the server's own blank tapes directory (compared as canonical paths): a template is copied with `CreateTape`, never inserted. The response's `tape` describes the tape inserted. |
| `EjectTape` | Stop and remove the tape. |
| `Play` | Start the deck. At the end of the tape it succeeds and leaves the deck stopped at the end. |
| `Stop` | Stop the deck where it is. |
| `Record` | Start recording. Like `Play`, the tape moves only while the motor relay is closed; every clock under the head replaces what the tape held with what the Serial ULA's tone synthesiser sends, an edge, or silence when RTS is high or RS423 is selected, so a recording deck erases to silence while the machine is quiet. A relay opening only stops the tape. `Stop`, `Play`, `Seek`, `Rewind`, `FastForward`, `EjectTape` and the end of the tape end the recording, each leaving the deck as it would leave a playing one, except that a `Seek` leaves it stopped; at the end of the tape `Record` succeeds and leaves the deck stopped. Only a UEF is recorded on: on a CSW it is refused with `READ_ONLY` ("The tape Elite.csw is a CSW image, and Beebium records only on UEF tapes."), and so, for now, on a UEF carrying an &0113 change of base frequency, which the writer cannot yet keep, and on a UEF whose file, or the folder it is in, the server cannot write. The refusal's sentence is the tape's `record_refusal`. |
| `Rewind`, `FastForward` | Wind the tape backwards or forwards at 30 times real speed, whether or not the motor relay is closed; the Serial ULA receives nothing while it winds. A wind ends a recording. The wind ends on `Stop`, `Play`, `Record`, `Seek` or `EjectTape`, or at an end of the tape, where the deck stops. At the start (or the end) it succeeds and leaves the deck stopped. |
| `Seek` | Move the tape to `position_seconds`; a seek ends a wind and leaves a playing deck playing. `Seek` to 0 is the instant return to the start. A position beyond the end lands at the end, and the deck stops; a negative position is refused with `INVALID_POSITION`. |
| `ListBlankTapes` | The blank tape templates the server ships, in file name order, as `BlankTape`s: `label` (the file name without its extension, which `CreateTape` takes), `filename`, `kind` (`"tape"`), `size_bytes` and `duration_seconds`. The templates are found as the blank discs are (see [deployment.md](deployment.md#blank-tape-templates)). |
| `CreateTape` | Copy the template with `label` to `destination_path` on the server's host, byte for byte, as `DiscService`'s `CreateDisc` does for a disc, and return the new tape's absolute `path`. A destination without an extension gets `.uef`; one with another extension is refused (`WRONG_EXTENSION`), as is an existing destination unless `overwrite` is set (`DESTINATION_EXISTS`), an unknown label (`UNKNOWN_LABEL`) and a copy that cannot be written (`WRITE_FAILED`), with the same messages as `create-tape` (see [cli.md](cli.md#create-tape)). The copy is not inserted: `InsertTape` does that. |
| `GetDeckStatus` | One `DeckStatus`. |
| `StreamAudio` | Client stream of `AudioInputChunk`: first an `AudioInputFormat` (`sample_rate` 8000 to 192000, `sample_format` S16 or F32, `channels` 1 or 2, the `channel` to take from two, and a `device_name`), once, then `samples`, little-endian. The stream is the live tape: a valid format inserts it, stopped, format `LIVE`, named after the device; the client calls `Play`, and the relay does not gate it. Refused with `DECK_OCCUPIED` while a tape is in, and with `INVALID_FORMAT` when the first message is not a format, the format is out of range, or a second comes. When the client closes the stream, a playing deck plays out what the ring holds and then ejects the tape; a stopped one ejects at once. `EjectTape` ends the stream. Returns a `StreamAudioSummary`: `samples_received`, `samples_dropped` (overruns) and `silence_samples_inserted` (underruns), and `error` and `kind` for a refusal. A live load is for real speed: there is no resampling (see [cassette.md](cassette.md#live-input)). |
| `GetTapeSignalMap` | The tape's signal map, `TapeSignalMap`: `success`, `error` and `kind` (`DECK_EMPTY` with no tape, `NO_CASSETTE_INTERFACE`), then `ready`, `seconds` (the tape's duration rounded up) and `levels`, one byte a second from 0 (silent throughout) to 255 (signal throughout): the fraction of that second within a run of edges less than 4 ms apart, carrier included. The server computes it off the emulation thread when a tape is inserted and again when a recording ends, and while recording keeps it current in the head's wake, republishing at most once per second of tape time; until the first map, and for a live tape, `ready` is false (see [cassette.md](cassette.md#signal-map)). |
| `SeekToAppendPoint` | Seek to the append point: the end of the last second of the tape's signal map with any signal, plus two seconds, so a new recording follows the last with a short gap; the start of a silent tape. As `Seek`, it ends a recording or a wind first and a playing deck plays on; a recording just ended counts in full. Returns `position_seconds` and `at_end`, true when the point was at or past the end, where the deck stops. Refused with `DECK_EMPTY`, `LIVE_SOURCE` ("A live input has no end to append to.") or `NOT_READY` before the map is computed ("The tape's signal map is not ready yet; try again in a moment."), the same sentence `DeckStatus.append_refusal` carries beforehand (see [cassette.md](cassette.md#the-append-point)). |
| `SubscribeDeckStatus` | Server stream of `DeckStatus`: the current status at once, then one on every change of presence, transport, relay, tape or signal map, and, while the deck plays or records, the position no more often than `min_interval_ms` (default 100) of emulated time; while it winds, as often as the position moves thirty times that much tape. |

`DeckStatus` gives `has_cassette_interface`, `tape_inserted`, the `tape`
(`TapeMetadata`: the file's `name`, the `url` as given, `format` `"UEF"`,
`"CSW"` or `"WAV"`, the image's own `title`, `origin` and `target_machine` where
it carries them, `duration_seconds`, 0 when unknown, `recordable`, whether
`Record` can record on it: true for a UEF without &0113 whose file and folder the server can write, false for a CSW or WAV, with `record_refusal` the sentence `Record` would refuse with when it is false,
and for a WAV or a live tape its `sample_rate` and, from a stereo source, the `channel` played, empty for mono), the `transport`
(`TAPE_TRANSPORT_STOPPED`, `_PLAYING`, `_RECORDING`, `_REWINDING` or
`_FAST_FORWARDING`), `position_seconds` in tape time,
`motor_on` (the relay, whether or not a tape is in), for a live tape `live_ring_fill` (0 to 1), `live_overruns` and `live_underruns`, `ula_part`
(`"ferranti"` or `"vlsi"`), `signal_map_ready` and `signal_map_generation`, which counts the
signal maps published so a client knows when to fetch one with `GetTapeSignalMap`, and
`append_refusal`, empty when `SeekToAppendPoint` would be accepted now and otherwise the sentence
it would refuse with, so a client can grey its key with the server's reason. The presence field is `tape_inserted` rather than
`has_tape` because protobuf derives `has_tape()` from the `tape` field. The
status is read without stopping the machine, from values the deck publishes
atomically as it runs.

A tape recorded on is written back to its file whole and atomically (written
beside it and renamed over it, gzipped if it was) when a recording ends, on
`EjectTape`, on `SaveMachine`, on a move of the machine directory and at
shutdown, and only if it has been recorded on since it was last written.
Beebium writes the UEF in its own chunk vocabulary at the nominal 1200 Hz
base: what the tape holds is preserved cycle for cycle, its chunk layout is
not.

Errors are reported in the response's `success`, `error` and `kind` fields,
not as a gRPC status. Every error is a sentence naming the tape by the name the
client gave, and its `kind` is one of `NO_CASSETTE_INTERFACE`, `CANNOT_OPEN`
(missing, or no permission), `UNREADABLE`, `UNSUPPORTED_FORMAT` (not a UEF or
CSW), `INVALID_IMAGE` (recognised but refused: a disc chunk, a version, a
value out of range), `DECK_OCCUPIED`, `DECK_EMPTY` (eject, play, stop, seek, wind or record
with no tape), `INVALID_POSITION` and `READ_ONLY` (record on a CSW, or on a UEF with an &0113 chunk).
`CreateTape` reports its own `CreateTapeErrorKind`, as `CreateDisc` does.

```bash
grpcurl -plaintext -import-path src/service/proto -proto cassette.proto \
  -d '{"url": "/Users/me/Tapes/Elite.uef"}' \
  localhost:48875 beebium.CassetteService/InsertTape

grpcurl -plaintext -import-path src/service/proto -proto cassette.proto \
  localhost:48875 beebium.CassetteService/Play
```

### DebuggerControl

Execution control, breakpoints, watchpoints, memory access, and CPU state for 6502-based machines. Available on both host and parasite processors.

**Proto file:** `src/service/proto/debugger.proto`

#### Execution Control

| RPC | Description |
|-----|-------------|
| `GetState` | Returns `ExecutionState` (is_running, cycle_count, halt_reason, sequence) |
| `Run` | Start execution. Returns `RunResponse` with success/error. Resumes as a debugger's continue does: the breakpoints at the instruction the CPU is stopped on are stepped over (not disabled, just not reported again for that instruction), so the run stops at their next hit. `RunRequest.stop_at_current` evaluates them instead, so one there stops the CPU again at once. |
| `Stop` | Stop execution. Returns `StopResponse` with the state at stop. |
| `Reset` | Reset the machine (leaves it stopped at cycle 7). |
| `StepInstruction` | Execute N instructions (count in `StepRequest`). Returns cycles/instructions executed. Refused on a running CPU, which it never stops itself: "machine is running; call debugger.stop() before stepping" (`StepCycle` alike). A step executes the instruction it is at whatever breakpoints are there. An instruction that meets a watchpoint ends the step early, after that instruction: `instructions_executed` says how many ran, the response's `halt_reason` names the watchpoint, and `WatchExecutionState` sends the same WATCHPOINT event as for a run. |
| `StepCycle` | Execute N cycles (count in `StepRequest`). Returns cycles/instructions executed. May stop part-way through an instruction. Ends early at a cycle that meets a watchpoint, reported as for `StepInstruction`. |

**Register writes need an instruction boundary.** `StepCycle` can leave the CPU between the cycles of an instruction. A register write there would corrupt the in-flight instruction (it would fetch its remaining operands from a new PC, or overwrite the written value with its own result), so `SetCpuState` refuses it with `FAILED_PRECONDITION`: "CPU is mid-instruction after StepCycle; call StepInstruction(1) to reach the next instruction boundary before writing registers". `StepInstruction(1)` from that state completes only the in-flight instruction. A freshly reset CPU is in its reset sequence and is refused the same way; `Reset` itself leaves the machine at a boundary. A halted CPU has no instruction in flight and accepts writes. The rule applies to `CoprocessorDebuggerControl` too.

**Stops land on instruction boundaries.** A running CPU only ever stops at an instruction boundary (or while halted, which has none), so `StepCycle` is the only way to reach a mid-instruction state. A breakpoint stops before the instruction at its address. A `Stop`, or a watchpoint that fires on one of an instruction's bus accesses, completes that instruction first, with breakpoint and watchpoint callbacks suppressed, so the stop reports post-instruction state. The access a watchpoint reports has therefore already happened, and a read-modify-write instruction's second access does not fire the watchpoint again. `Stop` returns once the CPU has stopped.

```bash
# Get current execution state
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  localhost:48875 beebium.DebuggerControl/GetState

# Step 10 instructions
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  -d '{"count": 10}' \
  localhost:48875 beebium.DebuggerControl/StepInstruction
```

#### Event Streaming

`WatchExecutionState` is a server-streaming RPC that pushes `ExecutionStateEvent` messages whenever execution state changes (breakpoint hit, manual stop, run resumed, step complete, watchpoint hit, or counterpart stop).

The server sends the current state immediately on subscription. Multiple concurrent subscribers are supported; each receives all events independently via per-subscriber fan-out.

Each event contains:
- `reason` -- `StopReason` enum: BREAKPOINT, MANUAL, ERROR, STEP_COMPLETE, WATCHPOINT, COUNTERPART
- `state` -- Current `ExecutionState` (is_running, cycle_count, sequence)
- `message` -- Human-readable description (e.g. "breakpoint at $0402")
- `watchpoint_hit` -- For WATCHPOINT stops: watchpoint_id, address, value, is_write, and `pc`, the address of the instruction that made the access (the CPU has completed it, so its own PC is at the next)

#### Breakpoints

Breakpoints fire at instruction boundaries when PC falls within a specified address range.

| RPC | Description |
|-----|-------------|
| `AddBreakpoint` | Add a breakpoint. Returns the breakpoint ID. |
| `RemoveBreakpoint` | Remove by ID. Returns success/failure. |
| `ListBreakpoints` | List all breakpoints with live hit counts. |
| `ClearBreakpoints` | Remove all. Returns count removed. |

`AddBreakpointRequest` fields:

| Field | Description |
|-------|-------------|
| `start_address` | Start of range (inclusive) |
| `end_address` | End of range (exclusive). 0 means start+1 (single address). For a full-range breakpoint use 1 << the descriptor's `address_bits`: 0x10000 on the 6502, 0x1000000 on the 32016. |
| `condition` | Optional expression. Empty = unconditional. |
| `stop_counterpart` | Signal the other processor (host/parasite) to stop. |

**Condition expressions** are compiled server-side when the breakpoint is added. An invalid expression returns gRPC `INVALID_ARGUMENT` with the parse error as the status detail. Available variables:

| Variable | Description |
|----------|-------------|
| the CPU's registers | Every register its CPU descriptor lists, by name: `A`, `X`, `Y`, `SP`, `PC`, `P` on a 6502; `R0` to `R15`, `PSR` and the banked registers on the ARM Evaluation System |
| the CPU's flags | Every named bit of a register's `flag_names`, 0 or 1: `C`, `Z`, `I`, `D`, `B`, `V`, `N` on a 6502; `M0`, `M1`, `F`, `I`, `V`, `C`, `Z`, `N` of the AES's `PSR` |
| `cycles` | Machine cycle count (uint64) |
| `hits` | Number of times this breakpoint has been reached |
| `mem[addr]` | Peek memory at address (side-effect-free), the address cut to the CPU's `address_bits` |
| `true`, `false` | Boolean literals |
| the machine's latches | Read as the hardware holds them, write-only ones included: `bank` and `romsel` on every model; `acccon`, `andy`, `vdusel` and `vdu` on the B+ and B+ 128K; `ramsel`, `shen`, `prven`, `memsel`, `prvs1`, `prvs4` and `prvs8` on the Integra-B |
| the beam | On every model: `crtc_row`, `crtc_column`, `raster`, `cycles_since_vsync`, `display_enabled`, `in_vsync`, `odd_field` (as `GetCrtcState` names them), and `field`, the vsyncs since the machine started (no reset clears it). A condition is judged after its cycle's CPU access and before that cycle's CRTC tick, so these are the beam's for the access being judged |
| `addr`, `value`, `write` | Watchpoint conditions only: the access being judged (`write` is 1 for a write) |
| `shadow_access` | Watchpoint conditions only, on the B+, B+ 128K and Integra-B: 1 if the access went to shadow RAM |

The server is the source for this vocabulary: `GetCpuDescriptor` lists every name a condition accepts on the machine, with a one-line description and its scope (`CONDITION_VARIABLE_BUILT_IN`, `_MACHINE` or `_WATCHPOINT`), and `describe-conditions` prints the same list. The names a condition has from its CPU come from the target's CPU descriptor, so a coprocessor's conditions name its own registers and a 6502 name on another CPU is refused. A name the machine lacks is refused with `INVALID_ARGUMENT` naming it and the names available, the CPU's first ("no variable 'acccon' on model-b-integra-b; available: A, X, Y, SP, PC, P, C, Z, I, D, B, V, N, cycles, hits, bank, romsel, ramsel, ..."), and a watchpoint-only name in a breakpoint condition is refused the same way. `romsel & 0x80` reads ROMSEL bit 7 on every model; what it means is the model's, so there is no neutral alias. The design is [discussion/paging-qualified-breakpoints.md](discussion/paging-qualified-breakpoints.md).

Operators: `==`, `!=`, `<`, `<=`, `>`, `>=`, `+`, `-`, `*`, `/`, `%`, `&&`, `||`, `!`, `(`, `)`. Integer literals: decimal, `0x` hex, `0b` binary.

**When conditions are evaluated.** A condition is normally evaluated at instruction boundaries. A `cycles >= N` budget therefore stops at the first instruction boundary at or after cycle N, never inside an instruction, and can be up to one instruction late (the state is always that of a completed instruction). While the CPU is halted -- the Break/reset line held, or the CPU jammed on a KIL opcode -- there are no instruction boundaries, so a **whole-address-space** (`start_address` 0, `end_address` 0x10000) breakpoint that **carries a condition** is evaluated on every cycle instead, and a cycle budget stops at exactly cycle N (a halted CPU has no instruction in flight to finish). Unconditional or partial-range breakpoints are not evaluated while the CPU is halted: the PC is static then and they would fire spuriously. This is what lets a client's cycle-budget wait (`run_until_or_timeout`) complete on a machine stopped at Break or on a jam.

Examples:
```bash
# Simple breakpoint at $C000
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  -d '{"start_address": 49152}' \
  localhost:48875 beebium.DebuggerControl/AddBreakpoint

# Conditional: stop when A == 0x42
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  -d '{"start_address": 1026, "condition": "A == 0x42"}' \
  localhost:48875 beebium.DebuggerControl/AddBreakpoint

# Hit count: stop on 5th hit
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  -d '{"start_address": 1026, "condition": "hits == 5"}' \
  localhost:48875 beebium.DebuggerControl/AddBreakpoint

# Cycle budget: full-range breakpoint that stops after 1000 cycles
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  -d '{"start_address": 0, "end_address": 65536, "condition": "cycles >= 1000"}' \
  localhost:48875 beebium.DebuggerControl/AddBreakpoint

# Memory predicate: stop when $0500 reaches $0A
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  -d '{"start_address": 0, "end_address": 65536, "condition": "mem[0x0500] == 0x0A"}' \
  localhost:48875 beebium.DebuggerControl/AddBreakpoint
```

#### Watchpoints

Watchpoints fire when a memory address within a range is read, written, or either, depending on the watchpoint type. They support the same condition expressions as breakpoints.

| RPC | Description |
|-----|-------------|
| `AddWatchpoint` | Add a watchpoint. Returns the watchpoint ID. |
| `RemoveWatchpoint` | Remove by ID. Returns success/failure. |
| `ListWatchpoints` | List all watchpoints with live hit counts. |
| `ClearWatchpoints` | Remove all. Returns count removed. |

`AddWatchpointRequest` fields:

| Field | Description |
|-------|-------------|
| `start_address` | Start of range (inclusive) |
| `end_address` | End of range (exclusive) |
| `type` | `WATCHPOINT_READ` (0), `WATCHPOINT_WRITE` (1), or `WATCHPOINT_BOTH` (2) |
| `condition` | Optional expression. Same syntax as breakpoint conditions. |
| `stop_counterpart` | Signal the other processor to stop. |
| `action` | Optional `WatchpointAction`: what the watchpoint does when it fires, in place of only stopping (below). |

When a watchpoint fires, the `ExecutionStateEvent` includes a `WatchpointHitInfo` with the watchpoint ID, the accessed address, the value, and whether it was a write. The machine stops at the end of the accessing instruction (see "Stops land on instruction boundaries" above).

**Actions.** A watchpoint may carry a `WatchpointAction`: a list of `WatchpointWrite`s and a `resume` flag. The emulation thread makes the writes itself, just after the access that fired the watchpoint and before the next one, through the same path as `WriteMemory` (a byte the target does not take is passed over; the writes do not themselves fire watchpoints), so the program sees them at once and no client need be connected. With `resume` true the machine runs on and no stop is reported; with it false the machine stops after the writes, as a watchpoint without an action does. Each write names an `address` and either `data` (the bytes) or an `expression`, one byte evaluated at the hit in the condition's scope, so it can name the access: `value | 1` is the byte being written with bit 0 set. A write that runs past the end of the address space is refused with `OUT_OF_RANGE`, an expression that does not compile with `INVALID_ARGUMENT`. `WatchpointInfo` reports the action, and `fired_count`, the hits whose condition held (each stopped the machine or ran the action), beside `hit_count`, every matching access. This is how the session console (`docs/console.md`) keeps the MOS's serial copy on without ever holding the machine; it exists so that a machine never waits on a client that may not be there.

#### Memory Access

Three access modes for the 16-bit address space:

| RPC | Side effects | Use case |
|-----|-------------|----------|
| `ReadMemory` | Yes | Trigger hardware behaviour (e.g. clear VIA interrupt flags) |
| `PeekMemory` | No | Inspect memory without disturbing hardware state |
| `WriteMemory` | Yes | Write data to memory-mapped hardware or RAM; a byte the target does not take (a coprocessor's ROM) stops the write with `FAILED_PRECONDITION` naming its address, the bytes before it written |

All three accept an optional `simulated_pc` field for Model B+ shadow RAM routing. When set, memory access is routed as if the instruction at that PC had made it (VDU driver code at $C000-$DFFF, or at $A000-$AFFF while ANDY's paged RAM is in, sees shadow RAM at $3000-$7FFF in a shadow mode). The CPU itself is routed as the B+ PAL (IC36) routes it: by a flag latched at each opcode fetch from the fetch address, which holds for every operand and data access of that instruction.

#### Memory Regions

Named regions provide direct access to physical memory areas, bypassing the address-space mapper. This is essential for inspecting shadow RAM, sideways ROM banks, or other hardware that occupies the same address range.

| RPC | Description |
|-----|-------------|
| `GetMemoryRegions` | List all regions with names, sizes, and properties |
| `PeekRegion` | Side-effect-free read from a named region |
| `ReadRegion` | Side-effecting read from a named region |
| `WriteRegion` | Write to a named region |

Each `MemoryRegionInfo` describes a region's name (e.g. `"main_ram"`, `"shadow_ram"`, `"bank_0"`), base address, size, and whether it is readable, writable, has side effects, is populated, and is currently active.

#### CPU State

| RPC | Description |
|-----|-------------|
| `Get6502State` | Returns all registers, flags, interrupt handler tracking, and device IRQ/NMI state |
| `Set6502State` | Set one or more registers (all fields are optional) |

`Cpu6502State` includes: A, X, Y, SP, PC, P, in_nmi_handler, in_irq_handler, nmi_pending, irq_pending, device_irq_flags, device_nmi_flags.

### DeviceInspection

Read-only access to BBC Micro peripheral state. Host-only; parasite returns UNIMPLEMENTED.

**Proto file:** `src/service/proto/debugger.proto`

| RPC | Returns | Description |
|-----|---------|-------------|
| `GetSystemViaState` | `ViaState` | System VIA (IC1): keyboard scanning, sound, timers, interrupts |
| `GetUserViaState` | `ViaState` | User VIA (IC69): user port, printer, timer interrupts |
| `GetCrtcState` | `CrtcState` | 6845 CRTC: 18 registers, timing counters, sync state, and the beam's field parity and cycles since the field's vsync |
| `GetVideoUlaState` | `VideoUlaState` | Video ULA: control register and 16-entry palette |
| `GetSaa5050State` | `Saa5050State` | SAA5050 teletext character generator (Mode 7): its line in the character row and CRS, the flash cycle (field 0-63 and whether flashing text shows), and the attributes in force at this point of the line: colours, character set, Flash, Conceal, Hold and the held mosaic, Double Height. Clocked by the video renderer, so it stands still on a machine with no video output |
| `GetAddressableLatchState` | `AddressableLatchState` | IC32 latch: screen base, LEDs, sound/speech enables |
| `GetSoundGeneratorState` | `SoundGeneratorState` | SN76489: 4 channels with frequency, volume, LFSR state |
| `GetTubeState` | `TubeState` | Tube ULA: control flags, all registers, FIFOs, status, interrupts, transfer counters |
| `GetAnalogueConverterState` | `AnalogueConverterState` | uPD7002: status and result as the guest reads them, the control bits last written, busy, the EOC level on System VIA CB1, 1 MHz clocks remaining in the conversion in progress, and the four input levels; read under quiesce (see `docs/analogue-port.md`) |

```bash
# Inspect System VIA state
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  localhost:48875 beebium.DeviceInspection/GetSystemViaState

# Inspect CRTC registers
grpcurl -plaintext -import-path src/service/proto -proto debugger.proto \
  localhost:48875 beebium.DeviceInspection/GetCrtcState
```

### SystemService

Provides system information and server lifecycle events.

**Proto file:** `src/service/proto/system.proto`

#### GetSystemInfo

Returns machine identification.

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto system.proto \
  localhost:48875 beebium.SystemService/GetSystemInfo
```

Response (abridged):
```json
{
  "identity": {
    "uuid": "6f1c...",
    "name": "Station 80 (AUN, Model B) #2",
    "modelType": "ModelB",
    "modelName": "BBC Model B",
    "description": "Station 80 (AUN)",
    "descriptionTemplate": "Station {econet-station} (AUN)"
  },
  "clockSpeedHz": 2000000,
  "protocolFingerprint": "...",
  "machineDirpath": "/Users/me/Library/Application Support/Beebium/machines/6f1c...",
  "machineSaved": false,
  "serverVersion": "0.29.0",
  "buildId": "d0f1d9bf, 2026-12-05"
}
```

`machineDirpath` is the machine's directory on the server's host: a saved
machine's, or the transient one a machine not yet saved runs in;
`machineSaved` says which, so a front-end offers Save for the one and Save
As for the other (see [machine-directory.md](machine-directory.md)).

`identity.name` is the machine's name: plain text, never a template, and what
titles and the mDNS announcement show. A saved machine's is its document's
name (its directory's name without `.beebium-machine`); a machine not yet saved
has the name it was launched with, else its preset's name and its launcher's
ordinal. `identity.description` is shown beside the name: the rendering of
`identity.descriptionTemplate`, a template (#153) in which `{key}` stands for a
placeholder's current value, re-rendered about once a second, so a placeholder
such as `{econet-station}` keeps it current; both are empty when the machine
has no description. See [cli.md](cli.md#machine-name-and-description).

#### SetMachineName

Renames the machine, to a plain name, and returns its identity. A machine not
yet saved simply takes the name. A saved machine is named by its document, so
its document is renamed: a [MoveMachine](#movemachine) to
`<parent>/<name>.beebium-machine`, after which `SystemInfo.machineDirpath`
reports the new directory. A name that cannot name a file on every host is
refused with `INVALID_ARGUMENT`, saying why, and one whose directory already
exists with `ALREADY_EXISTS`; nothing changes then. An empty name is
refused with `INVALID_ARGUMENT`; the same name succeeds and changes nothing. A
rename is announced to `WatchServerStatus` watchers and re-published over mDNS
at once.

#### SetMachineDescription

Sets the description template (empty for none) and returns the identity with
its new rendering, plus a `report` (a `DescriptionTemplateReport`) of what the
rendering could not substitute, so a client can warn without parsing the
template: `unknownKeys` (each `{...}` that is not a known key, rendered as
written), `inapplicableKeys` (known keys that do not apply to this machine,
rendered empty) and `malformed` (an unterminated `{...` or a lone `}`, rendered
literally). Only the caller gets the report; a client watching the status
stream that wants one calls `PreviewMachineDescription`. A saved machine keeps
it in its `machine.json`. The change is announced to `WatchServerStatus`
watchers.

```bash
grpcurl -plaintext -d '{"descriptionTemplate": "Station {econet-station} {econet-sttion}"}' \
  -import-path src/service/proto -proto system.proto \
  localhost:48875 beebium.SystemService/SetMachineDescription
```

```json
{
  "identity": {"description": "Station 80 {econet-sttion}",
               "descriptionTemplate": "Station {econet-station} {econet-sttion}", "...": "..."},
  "report": {"unknownKeys": ["econet-sttion"]}
}
```

#### ListDescriptionPlaceholders

Lists every placeholder a description template can use on this server -- the
core's and any loaded extension's -- with its `key`, `label`, `description`,
`group` (a picker heading), `insertion` (the text a picker inserts, `{key}`),
current `value`, and `applicable` (false when this machine cannot have a
value). Clients carry no list of keys; they ask. Every key begins with its
owner's domain (`machine-`, `econet-`, ...).

```json
{"placeholders": [
  {"key": "machine-model", "label": "Machine model", "group": "Machine",
   "insertion": "{machine-model}", "value": "BBC Model B", "applicable": true,
   "description": "..."},
  {"key": "econet-station", "label": "Econet station", "group": "Econet",
   "insertion": "{econet-station}", "value": "80", "applicable": true,
   "description": "..."}
]}
```

#### PreviewMachineDescription

Renders a description template against the current values without changing
anything, for a live preview while the user edits. Returns `description` and
the same `report` as `SetMachineDescription`.

#### WatchServerStatus (Server Streaming)

Subscribe to server lifecycle events. The server sends `SERVER_STATUS_READY` immediately upon subscription, then `SERVER_STATUS_SHUTTING_DOWN` when the server receives a shutdown signal (Ctrl+C or SIGTERM).

```bash
grpcurl -plaintext \
  -import-path src/service/proto -proto system.proto \
  localhost:48875 beebium.SystemService/WatchServerStatus
```

Events:
```json
{"status": "SERVER_STATUS_READY", "message": "Server ready", "identity": {"name": "Lab Beeb", "description": "Station 80 (AUN)", "...": "..."}}
```
```json
{"status": "SERVER_STATUS_IDENTITY_CHANGED", "identity": {"name": "Lab Beeb", "description": "Station 81 (AUN)", "...": "..."}}
```
```json
{"status": "SERVER_STATUS_SHUTTING_DOWN", "message": "Server shutting down", "shutdownGraceMs": 5000}
```

`SERVER_STATUS_READY` carries the machine's identity as the stream begins, so
a client that read it from `GetSystemInfo` first takes this one in its place and
misses no change made in between.

`SERVER_STATUS_IDENTITY_CHANGED` carries the new identity whenever its uuid,
name or description changes: a `SetMachineName`, `MoveMachine` or `SetMachineDescription`, a
re-rendering of the description in which a placeholder's value changed (a
renumbered station, at its next Break), or a Save that gives the machine a
document (its name) or a Save As (a new uuid and name). Every event, heartbeats included, carries `templateMediaWritten`: true
while a machine not yet saved has written to the copies of the media its
preset named, which are lost unless it is saved, so a front-end can ask
whether to save it before closing. It is always false for a saved machine, and
a Save clears it. Use this to detect server
shutdown and cleanly disconnect clients. The `shutdownGraceMs` field indicates how long clients have to finish pending operations before the server terminates.

#### SaveMachine

Saves the machine without stopping it. With emulation paused, the server
flushes the drives, makes the destination whole beside it and renames it into
place, re-points every medium open in the old directory at its copy, and moves
the machine's lock; the machine then runs on from the saved directory. Three
forms, by the machine and `destinationDirpath`:

| Machine | Destination | Result |
|---------|-------------|--------|
| not yet saved | a new directory | saved there with its uuid; its transient directory is removed |
| saved | empty | its battery-backed state, screen and description written in place |
| saved | a new directory | Save As: a copy with a new uuid, from which the machine runs on |

The response gives the machine's directory and identity now. A destination
that exists is refused with `ALREADY_EXISTS`, unless `replaceExisting`: then
a saved machine there, which no process is running and which is not this
machine's own, is replaced once the new one is whole (put back if anything
fails); any other is refused with `FAILED_PRECONDITION`, saying why. A machine
not yet saved with no destination is `INVALID_ARGUMENT`; a directory that
cannot be written is `INTERNAL`, with the machine left where it was.

```bash
grpcurl -plaintext -d '{"destinationDirpath": "/Users/me/Documents/Elite.beebium-machine"}' \
  -import-path src/service/proto -proto system.proto \
  localhost:48875 beebium.SystemService/SaveMachine
```

Two things a Save As does not change. An Econet transport keeps the uuid it
was given when the machine started (the AUN transport's identity on the
network) until the next start. The directory the machine leaves keeps its
media as they were written up to the moment of the Save -- media are written
continuously -- while its battery-backed state and screen are as at its last
Save.

#### MoveMachine

Moves a saved machine's directory to `destinationDirpath`, the new directory
in full, without stopping the machine, and returns its directory and identity
now, as `SaveMachine` does. This is what the macOS title bar's Name and Where
do. The machine keeps its uuid and runs on from the new directory: its open
media are re-pointed, its lock and document file follow, its name becomes the
new document name (announced as `SERVER_STATUS_IDENTITY_CHANGED` and
re-published over mDNS), and the old directory is gone. On one volume the
directory is renamed; across volumes, and always on Windows, which will not
rename a directory holding open files, it is copied as by Save As but keeping
its uuid and creation time, and the old one removed.

Moving to the machine's own directory succeeds and changes nothing. Refusals,
each leaving the machine where it was: `FAILED_PRECONDITION` for a machine not
yet saved (save it first); `INVALID_ARGUMENT` for a destination whose last
component is not `<name>.beebium-machine` with a name that can name a file on
every host, or that lies inside the machine's own directory; `NOT_FOUND` when
the destination's parent does not exist (it is not made); `ALREADY_EXISTS`
when the destination exists; `INTERNAL`, with a message, when the move fails.
A closed machine is moved with the file manager or `mv`.

```bash
grpcurl -plaintext -d '{"destinationDirpath": "/Users/me/Archive/Elite.beebium-machine"}' \
  -import-path src/service/proto -proto system.proto \
  localhost:48875 beebium.SystemService/MoveMachine
```

#### ResetBattery

Forgets the machine's battery-backed state, as taking out the battery does,
and returns the units forgotten (`resetUnits`: the machine's own, such as
`integra-b-rtc`, and its extensions', as `<instance id>/<unit>`, such as
`clock/saf3019p`). It takes effect when the machine is next started: the
running machine is unchanged, and neither a shutdown nor a Save keeps what it
holds. The command-line form is `reset-battery`.

### EconetService

Transport-agnostic Econet control and status: whether the hardware is fitted,
the station number, the ADLC and four-way-handshake state. Anything specific to
one transport lives on that transport's own API (see
[EconetTransportService](#econettransportservice) and [ExtensionRpc](#extensionrpc)).

**Proto file:** `src/service/proto/econet.proto`

| RPC | Behaviour |
|-----|-----------|
| `GetEconetStatus` | One `GetEconetStatusResponse`: `has_econet_socket`, `enabled`, `station_id` (the configured number: what the station links present now; 0 when not fitted), `station_in_force` (the number the guest is using: what it read from the links on its first read since the last reset, so a renumber shows here at the next Break; a change is pending while the two differ), `aun_mode`, `connected` (the backend's link state: socket bound and cable plugged for AUN, device responding for Piconet), `adlc`, `handshake`, the speed gate (`requires_real_time`, `gated_by_speed`), the AUN station-number collisions currently in effect (`aun_station_collision_count`, `aun_last_station_collision`; a gauge, not a running total), `station_min` and `station_max` (the station numbers a station may have, inclusive, as `EnableEconet` and `SetStationId` enforce them; given whenever `has_econet_socket`, fitted or not, so a station field needs no range of its own), and diagnostic counters. |
| `WatchEconetStatus` | Server stream of the same message: a snapshot at once, then one whenever the status changes, no more often than `min_interval_ms` (default 50). Use it instead of polling. |
| `EnableEconet` | Fit the hardware at `station_id` (`station_min`..`station_max`, 1-254). `no_network` fits it with no carrier. Otherwise, when a transport was configured at launch, that transport is brought up through its own backend, with `aun_port` (0 = 32768) written into its `port` parameter; with no transport configured, a bare AUN socket on net 0 is bound. `actual_aun_port` reports the bound port. Fails if Econet is already fitted. |
| `DisableEconet` | Remove the hardware; the transport stops announcing and browsing. |
| `SetStationId` | Change the station number (1-254) while fitted. The station register changes at once and an AUN transport re-announces and re-filters at once; the guest's network ROM reads the number at its next Break, when `station_in_force` follows and `WatchEconetStatus` pushes. |
| `SubscribeEconetEvents` | Server stream of `EconetEvent`s from now on: frames sent and received (typed, after the four-way handshake, with the AUN `handle`), handshake and connection changes. `max_batch` (default 64) and `min_interval_ms` (default 20). A gap in `sequence` means events were lost. `FAILED_PRECONDITION` when the machine has no Econet socket or Econet is not fitted. |

Errors in the unary RPCs are reported in the response's `success` / `error`
fields, not as a gRPC status.

```bash
grpcurl -plaintext -import-path src/service/proto -proto econet.proto \
  localhost:48875 beebium.EconetService/GetEconetStatus
```

### NonvolatileService

The non-volatile configuration store of a machine whose start-up options are
in battery-backed memory: the Master 128's CMOS RAM and the Integra-B's. The
bytes are the store as the firmware sees them; the options are the
firmware's `*CONFIGURE` vocabulary (`acorn-mos-3`, `integra-b-ibos`), which
`describe-preset-schema`'s `nvram` section lists with each key's words,
range, default and bits. The design is
`docs/discussion/nonvolatile-configuration.md`.

**Proto file:** `src/service/proto/nvram.proto`

| RPC | Behaviour |
|-----|-----------|
| `GetStore` | `present` (false on a machine with no store, the rest then empty), `size`, `vocabulary`, `bytes` (the whole store from address 0, as a read returns it) and `configuration`, every option's value as text by key; an option whose bits hold no value of its own (a screen mode of 8, say) is left out. |
| `SetBytes` | Values by address. `FAILED_PRECONDITION` on a machine with no store; `INVALID_ARGUMENT` for an address beyond it or a value above 255, and then nothing in the request is applied. Byte 0 on the Master is the Econet station and goes through `SetStationId`'s path, so the guest keeps its old number until Break. |
| `SetConfiguration` | Value text by option key (`"true"`, `"7"`, `"hard"`, `"0,1"`, `"4,5"` for `unplug`), leaving every other option's bits as they are; `station` is accepted. `FAILED_PRECONDITION` with no store; `INVALID_ARGUMENT`, with a sentence naming what the option takes, for an unknown key or a bad value, and nothing applied. |

Both setters answer with `message`, when the change takes effect: "The
change takes effect at the next Ctrl-Break", since the MOS reads BOOT, MODE
and FILE only then. Writes are applied under the emulation pause. The Python
client's `get_nvram`, `set_nvram_bytes` and `configure` are these three;
refusals raise `NvramError`.

```bash
grpcurl -plaintext -import-path src/service/proto -proto nvram.proto \
  localhost:48875 beebium.NonvolatileService/GetStore
```

### EconetTransportService

Says which Econet transport extension is loaded, and gives the instance id a
client needs for that transport's API and control panel.

**Proto file:** `src/service/proto/econet_transport.proto`

| RPC | Behaviour |
|-----|-----------|
| `ListTransports` | One `EconetTransport` per loaded transport (`--aun`, `--piconet`, or a preset's `econet.transport`): `name` (`"aun"`, `"piconet"`), `description`, `active`, `id` (the opaque per-instance id; pass it as `ExtensionRpc`'s `extension_id` and as the `ExtensionUiService` subscription key), `has_ui`. On BBC machines at most one is loaded, and it is active. |
| `GetActiveTransport` | The single active transport, or an empty response when none is configured. |

```bash
grpcurl -plaintext -import-path src/service/proto -proto econet_transport.proto \
  localhost:48875 beebium.EconetTransportService/ListTransports
```

```json
{
  "transports": [
    {
      "name": "aun",
      "description": "AUN (Acorn Universal Networking) UDP econet transport",
      "active": true,
      "id": "c62a8575-74a5-4777-8023-b636530ddae7",
      "hasUi": true
    }
  ]
}
```

### PeripheralExtensionService

Lists the peripheral extensions the running server loaded, and the machine's
attachment points. Everything a frontend shows about them comes from here -- the
points' names, where each extension is attached, each parameter's label, choices
and fields -- so a frontend needs no table of its own.

**Proto file:** `src/service/proto/peripheral_extension.proto`

| RPC | Behaviour |
|-----|-----------|
| `ListExtensions` | `extensions`: one `ExtensionInfo` per loaded instance, providers first. `attachment_points`: the machine's own connectors, then any an extension provides, in the catalogue's presentation order. |

`ExtensionInfo` carries the instance's `name` (type), `id`, `label` (the
instance's name), `display_name` (the manifest's), `description`, `has_ui`,
`config`, `storage_devices`, `attaches_to` and `provides`, and:

- `attachments`: one per `attaches_to` point, in that order, with the
  `provider_id` of the instance the extension is attached to there -- as the
  server chose it, by a `provider_of` parameter or else the last provider
  loaded -- or empty for the machine's own connector.
- `parameters`: each manifest parameter with every property
  `describe-extension --json` gives it (`label`, `is_list`, `default_value`,
  `default_from`, `effective_default`, `min`/`max`, `choices`, `choices_from`,
  `excludes`, `bundled`, `unique`, `provider_of`, `item_format`, `fields`,
  and `access` for a `filepath` or `dirpath`, empty for other types).
- `groups`: the manifest's groups of alternative parameters.

`AttachmentPointInfo` gives `id`, `display_name`, `description`,
`min_occupancy`, `max_occupancy` (absent when unbounded) and `provided_by` (the
providing instances' ids; empty for the machine's own), the same names and
descriptions `list-attachment-points` and `describe-preset-schema` give.

```bash
grpcurl -plaintext -import-path src/service/proto -proto peripheral_extension.proto \
  localhost:48875 beebium.PeripheralExtensionService/ListExtensions
```

### ExtensionRpc

The one core-hosted service through which clients call APIs that extensions
provide. Extensions never host gRPC services; the core tunnels each call's
serialized request and response to the extension as opaque bytes, so a plugin
never links gRPC.

**Proto file:** `src/service/proto/extension_rpc.proto`

| RPC | Behaviour |
|-----|-----------|
| `Invoke` | Unary. `InvokeRequest` names `extension_id`, `service`, `method` and carries the serialized request in `payload`; the response's `payload` is the serialized reply. |
| `ServerStream` | The same request, answered by a stream of `InvokeResponse`s. |

Routing: a non-empty `extension_id` selects that instance, whether a peripheral
extension's id (from `PeripheralExtensionService`) or a transport's id (from
`EconetTransportService`). An empty `extension_id` routes by `service` when
exactly one loaded instance offers it, and is `FAILED_PRECONDITION` listing the
candidate ids when several do. An unknown id, or no instance offering the
service, is `NOT_FOUND`; an unknown method is `UNIMPLEMENTED`. A non-OK reply
carries its error in the gRPC status with an empty payload. The request's
`metadata` map is not passed to the extension.

The AUN transport registers `AunService` (`src/extensions/aun/aun.proto`), reachable only when AUN is the loaded transport:

| Method | Behaviour |
|--------|-----------|
| `GetStatus` | `connected`, `local_port` (0 until the socket is up), `peer_count`, `map_file_path` (on the server's host; empty with `map-file=none`), `map_file_entry_count`, `map_file_error`, `discovery_mode` (`on`, `announce`, `browse`, `off`). |
| `SetConnected` | Plug or unplug the simulated cable (DCD). Accepted before the socket exists and applied when it comes up; `error` then says so. |
| `AddPeer`, `RemovePeer` | Add or remove a peer with provenance Api (net 0-255, stn 1-254, IPv4 `ip_address`, `port` 0 = 32768). Work with no socket up; the peer is applied when one is. |
| `ListPeers` | The resolved routing table, each entry with the `source` it won from: Api > Launch > MapFile > Discovered > Subnet. |
| `ReloadMap` | Re-read the map file now (`reloaded` is false only when the map file is disabled). |
| `AddMapPeer`, `RemoveMapPeer`, `AddMapSubnet`, `RemoveMapSubnet` | Edit the server's map file (written atomically on the server's host, then applied at once). Add is add-or-replace; Remove reports `removed`. |
| `ListMap` | The map file's entries as written, with labels and host resolution, as distinct from `ListPeers`. |

The Piconet plugin registers `PiconetService`
(`src/extensions/piconet/piconet_service.proto`) the same way. Clients normally
use the typed wrappers (`bbc.transport[Aun]` in Python, `Aun` in TypeScript);
with `grpcurl`, the payload is base64 protobuf:

```bash
grpcurl -plaintext -import-path src/service/proto -proto extension_rpc.proto \
  -d '{"service": "AunService", "method": "GetStatus"}' \
  localhost:48875 beebium.ExtensionRpc/Invoke
```

See [networking.md](networking.md) for the AUN peer table, map file and
discovery, and [howto_write_an_econet_transport.md](howto_write_an_econet_transport.md)
for registering a transport's dispatcher.

## BBC Keyboard Matrix

The BBC Micro uses a 10×10 keyboard matrix. Common key positions:

| Key | Row | Column |
|-----|-----|--------|
| SHIFT | 0 | 0 |
| CTRL | 0 | 1 |
| A | 4 | 1 |
| B | 6 | 4 |
| RETURN | 4 | 9 |
| SPACE | 6 | 2 |

For the complete matrix, see `docs/keyboard-and-display.md`.

## Testing

Every service has C++ gRPC tests under `tests/` (`test_grpc_*.cpp`), which start a server in-process and exercise it as a client. The Python and TypeScript clients have their own suites, which run against the built servers. After building (see [building.md](building.md)):

```bash
ctest --test-dir build --output-on-failure                 # C++
(cd clients/beebium-python-client && uv run pytest)        # Python client
(cd clients/beebium-typescript-client && npm test)         # TypeScript client
```

## Architecture

```
┌─────────────────────────────────────────────────┐
│  Client (grpcurl, Python, Swift, etc.)          │
└─────────────────────────────────────────────────┘
                      │ gRPC (port 48875)
                      ▼
┌─────────────────────────────────────────────────┐
│  beebium-model-b / beebium-model-b-plus         │
│  ├── Server<MachineType>                        │
│  │   ├── VideoService (frame streaming)         │
│  │   ├── KeyboardService (input handling)       │
│  │   ├── ControllerService (joysticks, ...)     │
│  │   ├── CassetteService (the tape deck)        │
│  │   ├── SystemService (identity, lifecycle)    │
│  │   ├── DebuggerControl (execution, memory,    │
│  │   │    breakpoints, watchpoints, CPU state)  │
│  │   └── DeviceInspection (VIA, CRTC, ULA,     │
│  │        sound, latch, Tube)                   │
│  └── Render thread (PixelBatch → FrameBuffer)   │
└─────────────────────────────────────────────────┘
                      │
                      ▼
┌─────────────────────────────────────────────────┐
│  beebium_core                                   │
│  ├── Machine<CpuPolicy, MemoryPolicy>           │
│  ├── OutputQueue<PixelBatch> (video pipeline)   │
│  └── SystemViaPeripheral (keyboard matrix)      │
└─────────────────────────────────────────────────┘
```

The server runs three threads:
1. **Main thread** - Emulation loop (~2MHz)
2. **Render thread** - Consumes PixelBatch queue, renders to FrameBuffer
3. **gRPC threads** - Handle client connections

## Frame Format

Frames are 736×576 pixels in BGRA32 format (4 bytes per pixel):
- Byte 0: Blue (0-255)
- Byte 1: Green (0-255)
- Byte 2: Red (0-255)
- Byte 3: Alpha (always 255)

Total frame size: 736 × 576 × 4 = 1,695,744 bytes (~1.7MB)

The frame includes overscan areas; the active display area depends on the video mode.
