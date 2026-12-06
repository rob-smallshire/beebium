# Sideways ROM/RAM Slots

Beebium models the BBC Micro family's paged-memory area (`&8000`-`&BFFF`,
selected by ROMSEL at `&FE30`) as a fixed slot topology that varies by
machine variant. The topology dictates which logical slot numbers exist,
which physical sockets they map to, what types each socket can hold
(ROM/RAM/empty), and whether the type can change at runtime. Every CLI
validation, gRPC response, and front-end UI decision about sideways
memory is driven from this single source of truth.

This document covers:

- the slot/socket layout for each supported machine variant;
- the rules that startup configuration is validated against;
- the motherboard-link mechanism (currently Model B+ S13);
- how the topology is exposed through `SidewaysService.GetSlotStatus`;
- known links not yet modelled, with pointers to manuals.

## Concepts

### Logical slot vs physical socket

A **logical slot** is a four-bit ROMSEL value (0-15) the BBC writes to
`&FE30` to select which paged ROM the CPU sees at `&8000`-`&BFFF`. A
**physical socket** is the EPROM socket on the motherboard that the
slot's reads and writes are routed to. The relationship depends on the
PCB:

- **Model B** (`AliasedBankedMemory`): partial address decoding (only
  two ROMSEL bits reach the decoder) means each of the four sockets
  responds to *four* slot numbers. IC52 answers slots 0/4/8/12, IC88
  answers 1/5/9/13, IC100 answers 2/6/10/14, IC101 answers 3/7/11/15.
  This is why MOS finds BASIC at slot 15 even though there are only
  four chips installed - slot 15 aliases to the same socket as slot 3.

- **Model B+** (`BankedMemory<...>`): six independent ROM sockets, each
  wired to a fixed pair of slots: IC35 = 2/3, IC44 = 4/5, IC57 = 6/7,
  IC62 = 8/9, IC68 = 10/11, IC71 = 14/15 (or 0/1, see S13 below). No
  socket is wired to slots 12 or 13 on a stock B+; reads from those
  slots return open bus.

- **Model B with ROM/RAM expansion board** (`ConfigurableBankedMemory`):
  full 4-bit ROMSEL decoding, sixteen independent slots, each its own
  socket. Beebium does not model a specific real-world board; this is
  a notional "sufficiently sophisticated" board with hot-reconfigurable
  slot types - useful as a flexible test bed.

- **Model B with ATPL Sidewise** (`ConfigurableBankedMemory`): the
  historical ATPL Sidewise board, full 4-bit ROMSEL decoding, sixteen
  slots. Slots 0-14 are ROM sockets; slot 15 is the board's single
  RAM/ROM socket (the real 15a/15b halves modelled as one 16K slot).
  Slot 15 has two distinguishing behaviours: **write-through** (any write
  to `&8000-&BFFF` is latched into the slot-15 RAM regardless of the
  currently paged ROM, so the RAM only reads back when slot 15 is paged
  in) and a runtime **write-protect** switch. Chip population is fixed at
  launch; the write-protect switch is the only runtime control. Intended
  to replace the notional ROM/RAM board.

- **Model B with Integra-B** (`ConfigurableBankedMemory`): the Computech
  Integra-B board, full 4-bit ROMSEL decoding. Slots 0-3 are the motherboard
  sockets, slots 4-7 the board's always-fitted RAM, and slots 8-15 four
  socket pairs that each hold ROMs or one 32K RAM spanning both slots.
  Write protection is per RAM chip (two slots). See
  `docs/integra-b/README.md`.

### Socket capabilities

Each socket carries these boolean capability flags:

| Flag | Meaning |
|------|---------|
| `supports_rom` | A ROM image can be loaded into this socket. |
| `supports_ram` | The socket can be configured as sideways RAM. |
| `supports_empty` | The socket can be left vacant. |
| `runtime_configurable` | The socket *type* (ROM/RAM/empty) can be changed at runtime via `SidewaysService.ConfigureSlot`, without restarting the server. |

Write-protect and hide switches are not socket capabilities: they are
reported as protection groups (see [gRPC API](#grpc-api)), since one
board switch can cover a single slot, a pair of slots or the whole board.

### PALPROM carriers

A socket that `supports_rom` can also take a PALPROM carrier (#335): a
32K, 64K or 128K EPROM behind a PAL that watches the addresses the CPU
reads in the ROM window and switches which bank the window shows. The
carrier occupies one socket and one ROMSEL value, as the real board does.
`PalpromCarrier` holds the image, a bank register (0 at power-on; Break
leaves it, since the PALs have no reset line) and a table compiled when the
ROM is fitted from the trigger list in its library sidecar's `palprom`
block, so a read costs one lookup: the slot's reads go through the carrier,
which switches first and then serves the byte from the bank it selected;
writes do nothing; the debugger's peek and `SidewaysService`'s slot data
read the window without switching. The equations, their schema and the ten
carriers known so far are in [library-manifest.md](library-manifest.md),
"PALPROM ROMs". A carrier is fitted only by library id (the sidecar is where
the equations live), so an image over 16K given by path is refused with a
sentence; the B+'s BASIC sockets, which hold a ROM of the board's own,
refuse a carrier too; cartridge banks are unchanged.

**Every present socket supports the ROM/RAM/empty trifecta.** Third-party
sideways-RAM modules that plugged into a ROM socket (with a flying lead for
the R/W line) were commonplace, so Beebium lets any socket hold a ROM, be
sideways RAM, or be left vacant rather than encoding per-machine
restrictions that buy little accuracy and would force a separate mechanism
for configuring RAM in those sockets. This is the `SocketSpec` default; a
machine only sets a capability `false` for a socket that genuinely cannot
be it. (We favour this flexibility over strict historical accuracy.)

`runtime_configurable` is an orthogonal axis. Real chip sockets are not
runtime-reconfigurable: changing the type means powering off, swapping a
chip, and powering back on. The flag reflects emulator policy, not hardware
capability:

| Variant | `runtime_configurable` |
|---------|------------------------|
| Model B | `false` (real-hardware-faithful) |
| Model B+ | `false` (real-hardware-faithful) |
| Model B with ROM/RAM board | `true` (fantasy hot-swap test bed) |
| Model B with ATPL Sidewise | `false` (real-hardware-faithful) |
| Model B with Integra-B | `false` (real-hardware-faithful) |
| Master 128 | `false`; its cartridge banks are an extension's (below) |

The Master 128's cartridge slots are not runtime-configurable sockets. They
are extension attachment points, `cartridge-rear` (banks 0 and 1) and
`cartridge-front` (banks 2 and 3), and a cartridge is an extension instance
placed at one of them (`at`). Without a cartridge those banks have no socket:
the topology gives them `provided_by_point`, the slot's point, and only the
`empty` capability, and the cartridge's manifest says what it brings
(`provides_sideways`: its banks and what each can hold). The cartridge provides the slot's two banks: it
fits itself to the slot as a `SidewaysBankProvider`
(`devices/SidewaysBankProvider.hpp`, `extension/CartridgeSlot.hpp`), and from
then on the sideways memory, the debugger and `SidewaysService` ask it for
those banks' contents, which it holds itself; ROMSEL bit 0 (ROMQA) chooses
between the two. `SidewaysService` reports the banks with the cartridge's
image names, read only: `ConfigureSlot` on them is refused with a sentence
saying how to fit a cartridge. A cartridge is changed with the machine
relaunched, as Acorn told owners to change one with the power off. The
built-in `acorn-rom-cartridge` (two 16K sockets, whose ROMs are the slot's banks'
`sideways_bank` entries, read by the server and handed to the slot before the
cartridge starts; an empty socket an empty bank) is the simplest provider; a RAM
cartridge would be a provider taking writes, and a cartridge decoding FRED and
JIM on the cartridge bus would add its bus handlers to the same extension.

### Motherboard links

Some BBC Micro variants have physical jumpers on the motherboard that
change the slot-to-socket wiring. The user picks a position once, when
configuring the server, via the `--motherboard-link KEY=VALUE` CLI
option (see [cli.md](cli.md#motherboard-links)). The link state is
not runtime-mutable; servers report their configured link state to
clients via `GetSlotStatus`.

The only link currently modelled is **Model B+ S13**:

- `s13=south` (factory default) - IC71 answers slots 14 and 15. Slots
  0 and 1 are not wired to any socket and read as open bus.
- `s13=north` - IC71 answers slots 0 and 1. Slots 14 and 15 are not
  wired and read as open bus.

The compass directions match the Model B+ Service Manual (sec. 5.4.1).

This is the link selecting where the standard 16K BASIC ROM appears.
With S13=North, slot 15 is freed for a different language ROM, with
BASIC paged in at slot 0/1.

## Per-machine reference

### Model B

```
| Socket | IC    | Slots         | Default content    |
|--------|-------|---------------|--------------------|
|   0    | IC52  | 0, 4, 8, 12   | (empty)            |
|   1    | IC88  | 1, 5, 9, 13   | DFS (when fitted)  |
|   2    | IC100 | 2, 6, 10, 14  | (empty)            |
|   3    | IC101 | 3, 7, 11, 15  | BASIC              |
```

All four sockets support ROM/RAM/empty at startup. None are
runtime-reconfigurable.

### Model B+

```
| Socket | Slots               | Default content | Capabilities      |
|--------|---------------------|-----------------|-------------------|
| IC35   | 2, 3                | (empty)         | ROM / RAM / empty |
| IC44   | 4, 5                | (empty)         | ROM / RAM / empty |
| IC57   | 6, 7                | (empty)         | ROM / RAM / empty |
| IC62   | 8, 9                | (empty)         | ROM / RAM / empty |
| IC68   | 10, 11              | DFS             | ROM / RAM / empty |
| IC71   | 14, 15 / 0, 1 (S13) | BASIC           | ROM (fixed)       |
```

IC71's slot pair is selected by link S13; the inactive pair is
electrically dead. Slots 12 and 13 do not exist on a stock B+.

The five user ROM sockets (IC35..IC68) accept ROM, third-party
sideways RAM, or an empty socket - so the integral DFS at IC68 can be
removed or replaced and any user socket can be configured as RAM. IC71
is the soldered MOS+BASIC system ROM and cannot be reconfigured: it
reports `supports_rom=true, supports_ram=false, supports_empty=false`,
so `--sideways slot=14:type=ram` or `--sideways slot=15:type=empty` are rejected at
startup. None of the B+ sockets is runtime-reconfigurable.

The B+ 64K has no built-in sideways RAM - that arrives with the B+
128K, documented separately below.

Each B+ ROM socket also has a **device-size link** (S9 IC35, S11 IC44,
S12 IC57, S15 IC62, S18 IC68, S19 IC71) that selects 16K mode (West,
default) or 32K mode (East). In 16K mode, ROMSEL bit 0 is not routed
to the chip's A14, so the 16K image is aliased across both slots of
the pair - this is what our emulator models for every user socket.
In 32K mode, the two slots of the pair address different halves of
the 32K device; we don't model this today. IC71 is hardwired East
because the stock B+ system ROM is a 32K MOS+BASIC combo, with the
MOS in the high 16K (at &C000-&FFFF, not sideways) and BASIC in the
low 16K (sideways, aliased across the S13-selected pair).

### Model B+ 128K

```
| Socket | Slots                       | Default content | Capabilities      |
|--------|-----------------------------|-----------------|-------------------|
| IC35   | 2, 3                        | (empty)         | ROM / RAM / empty |
| IC44   | 4, 5                        | (empty)         | ROM / RAM / empty |
| IC57   | 6, 7                        | (empty)         | ROM / RAM / empty |
| IC62   | 8, 9                        | (empty)         | ROM / RAM / empty |
| IC68   | 10, 11                      | DFS             | ROM / RAM / empty |
| IC71   | 14, 15 / 0, 1 (S13)         | BASIC           | ROM (fixed)       |
| SRAM W | 12                          | (RAM, blank)    | RAM (fixed)       |
| SRAM X | 13                          | (RAM, blank)    | RAM (fixed)       |
| SRAM Y | 0 / 14 (opposite IC71, S13) | (RAM, blank)    | RAM (fixed)       |
| SRAM Z | 1 / 15 (opposite IC71, S13) | (RAM, blank)    | RAM (fixed)       |
```

The B+ 128K adds 64K of soldered sideways RAM split into four 16K banks
labelled W/X/Y/Z (Acorn AN 030). W and X are wired permanently to slots
12 and 13. Y and Z share the same two slot numbers as IC71 (BASIC) and
swap pairs based on link S13:

- **S13=South** (factory default): BASIC at 14/15, SRAM Y/Z at 0/1.
- **S13=North**: BASIC at 0/1, SRAM Y/Z at 14/15.

The five user sockets (IC35..IC68) behave exactly as on the B+ 64K.
IC71 is again ROM-only. The four SRAM banks report
`supports_rom=false, supports_ram=true, supports_empty=false` - they
are soldered RAM, so `--sideways slot=12:type=rom:image=foo.rom` is rejected at
startup; pre-loading a RAM image with `--sideways slot=12:type=ram:image=foo.bin` is
supported. None of the B+ 128K sockets is runtime-reconfigurable.

### Model B with ROM/RAM expansion board

Sixteen independent slots, each a single-slot socket of the same name
(`Slot 0` through `Slot 15`). Each supports ROM/RAM/empty and is
runtime-reconfigurable. No aliasing.

### Model B with ATPL Sidewise

Sixteen independent slots, no aliasing. Slots 0-3 are the relocated
motherboard sockets (`Motherboard ROM 0-3`) and slots 4-14 are the
board's ROM sockets (`Sidewise ROM 4-14`): all `supports_rom=true,
supports_ram=false`. Slot 15 (`Sidewise RAM/ROM 15`) is the board's only
RAM-capable socket (`supports_rom=true, supports_ram=true`). No socket is
runtime-reconfigurable: chip population, and whether slot 15 holds RAM or
a ROM, is fixed at launch with `--sideways`.

Slot 15 has two board-specific behaviours when fitted with RAM:

- **Write-through.** A CPU write to `&8000-&BFFF` is latched into the
  slot-15 RAM directly, irrespective of and without affecting the
  currently paged ROM. Reads stay ROMSEL-gated, so the RAM only reads
  back when slot 15 is paged in via `&FE30`.
- **Write-protect.** A switch (the board's S6 link) inhibits writes to the
  slot-15 RAM. Its power-on position is set with the `write-protect` flag on
  the slot's `--sideways` spec (`--sideways slot=15:type=ram:write-protect`),
  and it can be toggled at runtime with `SidewaysService.SetSlotProtection`
  on the protection group `slot-15`, whose current state `GetSlotStatus`
  reports. The flag is accepted only on a RAM slot covered by a
  write-protect group.

BASIC defaults to slot 14 (the manual reserves slot 15 for RAM). Battery
backup is not modelled.

### Model B with Integra-B

Sixteen independent slots, no aliasing. Slots 0-3 (`Motherboard IC52` ...
`IC101`) are ROM or empty. Slots 4-7 (`Board RAM 4/5`, `Board RAM 6/7`) are
always RAM (`supports_rom=false, supports_empty=false`). Slots 8-15
(`Board socket 8` ... `15`) support ROM, RAM and empty, but the topology
lists each socket pair in `SlotTopology::ram_chips`: a 32K RAM spans both
slots of its pair, so RAM must be fitted to both or neither (`--sideways
slot=8:type=ram --sideways slot=9:type=ram`). No socket has a per-slot
write-protect switch: each RAM chip's switch protects both of its slots,
through the protection groups `slots-4-5`, `slots-6-7` and, when fitted,
`slots-8-9` ... `slots-14-15`. IBOS defaults to slot 15 and BASIC to slot 3.

## Startup validation

When the server parses `--sideways` arguments, it groups them by the
physical socket they target and rejects any of:

- a slot that does not exist on the configured topology
  (e.g. `--sideways slot=12:type=rom:image=foo.rom` on a Model B+ 64K);
- a type the socket does not support (`--sideways slot=14:type=ram` on a B+ -
  IC71 is ROM-only; `--sideways slot=12:type=rom:image=foo.rom` on a B+ 128K - SRAM W
  is RAM-only; etc.);
- two requests targeting the same socket with different types
  (e.g. `--sideways slot=0:type=rom:image=foo.rom --sideways slot=4:type=ram` on a Model B - both
  reach IC52);
- two requests targeting the same socket with different ROM image
  paths (a single chip can only hold one image);
- the same slot specified twice;
- RAM in only some slots of a RAM chip that spans several slots
  (`SlotTopology::ram_chips`, e.g. `--sideways slot=9:type=ram` alone on the
  Integra-B, whose 32K RAM in socket pair 8/9 decodes both slots);
- an image for a bank whose socket an extension brings
  (`SocketSpec::provided_by_point`, the Master's cartridge banks 0-3) with no
  extension at that point.

The same rules check a preset's `sideways_bank` entries and `--sideways`
arguments together, and the messages speak in the preset's terms: the bank,
the socket's label and the type asked for, never a command line, since a
configurator shows them to its user. One about a `--sideways` argument adds
the argument as typed. A lone problem is its sentence:

```
Error: /sideways_bank/slots/0: Bank 0 cannot be a ROM: it is the Rear Cartridge
Slot's, and has no socket until a cartridge is fitted there. Fit a cartridge at
the Rear Cartridge Slot under Peripherals.
```

Several are listed in one message naming the affected socket(s) and full
alias set, so they can all be fixed in one edit:

```
Error: The sideways banks cannot be configured as asked:
  * Socket IC52 (aliased to banks 0, 4, 8, 12) has conflicting type
    requests:
      - --sideways slot=0:type=ROM:image=bbc-basic_2.rom
      - --sideways slot=12:type=RAM
    A single physical socket cannot hold more than one type.
  * Socket IC101 (aliased to banks 3, 7, 11, 15) has conflicting ROM image
    requests:
      - --sideways slot=3:type=ROM:image=a.rom
      - --sideways slot=7:type=ROM:image=b.rom
    A single physical socket can only hold one ROM image.
```

The default-language and default-DFS ROMs are skipped automatically
when the user's `--sideways` already targets the same socket (so a
user `--sideways slot=0:type=rom:image=bas128.rom` under B+ S13=North is not silently
overwritten by the default BASIC at slot 15), and when the default
slot does not exist on the configured topology.

## Runtime reconfiguration

`SidewaysService.ConfigureSlot` mirrors the topology rules:

- the request is rejected if the slot does not exist;
- the request is rejected if the socket is not runtime-reconfigurable
  (the error names the socket label and points the user at
  `--sideways`);
- otherwise the live device is updated.

Clients should consult `SocketStatus.capabilities.runtime_configurable`
to decide whether to expose a "Convert to RAM" / "Replace ROM" UI
control for a given socket - graying it out on Model B and Model B+
saves the user a round-trip and a confusing error.

## gRPC API

`beebium.SidewaysService` (`src/service/proto/sideways.proto`) exposes:

- **`GetSlotStatus`** returns the live topology and link state:

  ```proto
  message GetSlotStatusResponse {
      bool has_aliasing = 1;
      uint32 num_physical_slots = 2;
      repeated SocketStatus sockets = 3;
      repeated MotherboardLink motherboard_links = 5;
      repeated SidewaysProtectionGroup protection_groups = 6;
      WriteSelectLatch write_select_latch = 7;
  }

  message SocketStatus {
      uint32 socket_index = 1;
      repeated uint32 aliased_slots = 2;
      SidewaysSlotType type = 3;
      bool populated = 4;
      string image_name = 5;
      string socket_label = 6;
      SocketCapabilities capabilities = 7;
      RomHeader rom_header = 8;
  }

  message SidewaysProtectionGroup {
      string id = 1;
      string label = 2;
      repeated uint32 slots = 3;
      bool supports_write_protect = 4;
      bool supports_hide = 5;
      bool write_protected = 6;
      bool hidden = 7;
  }

  message WriteSelectLatch {
      bool present = 1;
      uint32 socket = 2;
  }
  ```

  `type` is what is fitted in the socket (nothing, a ROM or RAM),
  whatever it holds. `populated` is whether it holds anything: a loaded
  ROM image, or RAM that has been loaded or written since it was fitted.
  Freshly fitted RAM reports `RAM`, unpopulated; a socket with nothing
  fitted reports `EMPTY`.

  Write protection is reported per board switch, not per socket. Each
  protection group is one switch covering a set of slots, which inhibits
  writes (`supports_write_protect`), hides the slots from reads
  (`supports_hide`), or both, with its current state alongside. The
  ATPL Sidewise has a one-slot write group (`slot-15`); the Watford
  board has a board-wide write group (`board`, S2) and a hide group
  over socket 14 (`slot-14`, S1); the Integra-B has one write group per
  RAM chip (`slots-4-5`, ...). Machines with no such switches report
  none. `write_select_latch` reports the Watford board's `&FF30`
  write-select latch, which routes writes to one socket independently of
  ROMSEL; it is read-only and absent (`present` false) on other
  machines.

- **`ConfigureSlot`** changes a runtime-configurable socket's type
  and/or loads an image. Subject to the rules above.

- **`SetSlotProtection`** engages or releases one protection group's
  switch, naming the group by `group_id` and the protection by `kind`
  (write-protect or hide). Rejected for an unknown group or a kind the
  group does not support. The response carries the switch state after
  the call, which `GetSlotStatus` also reports.

- **`ReadSlotData`** reads bytes from a slot for inspection.

- **`SubscribeEvents`** streams bank-selection and slot-configuration
  events.

- **`GetOsRom`** reports the OS ROM (the MOS) the machine was started
  with, so a memory view can show an OS section beside the slots:
  `image_uri`, the image file as resolved (an absolute path on the
  server); `rom_name`, the bare name when the ROM was found by name on
  the ROM search path (`acorn-mos_3_20`), empty when it was named by a
  path; `size_bytes`; and `title`, the OS ROM manifest's name for a known
  image (`Acorn MOS 3.20`, from `OsRomManifest.hpp`, keyed by SHA-1),
  else the file's name without its extension. Clients show what it
  reports rather than working it out from a preset.
  Before a machine is launched, `describe-rom <rom>` gives the same
  title from the same manifest: a known OS ROM image is `recognised`,
  with `kinds` `["os"]` and every sideways-header flag false (see
  [mos_image_uri](preset-schema.md#mos_image_uri)).

Clients are expected to display sockets, not slots, when they need to
show the user a hardware-faithful view. The `aliased_slots` and
`socket_label` fields together let a UI render "Socket IC52 (slots 0,
4, 8, 12)" without baking machine-specific assumptions into client
code. A label names the device and nothing else: "IC52", "IC35",
"IC27", "MegaROM", "Front cartridge", "Sideways RAM". It never carries
the bank or slot number, which `aliased_slots` gives and the UI shows in
its own column; so a 32K device that answers two banks (the B+'s IC35
at 2 and 3, the Master's MegaROM at 9 to 15) reads as one device across
its rows, and two sockets may share a label. Code identifies a socket by
`socket_index`, never by label.

## Future work

The following links are documented in the BBC manuals and would slot
into the existing `MotherboardLinks` mechanism if and when they
become useful to model:

### Model B

Links **S20**, **S21**, **S22** control ROM address-space mapping (see
issue [#31](https://github.com/rob-smallshire/beebium/issues/31) for a
summary). They affect how ROMSEL bits and address bits are combined
to select a socket, and whether the MOS and sideways areas are swapped
at the top of the address map.

References:

- *A Hardware Guide for the BBC Microcomputer*, chapter 4
  ([rk.nvg.ntnu.no](http://rk.nvg.ntnu.no/bbc/doc/A%20Hardware%20Guide%20for%20the%20BBC%20Microcomputer/bbc_hw_04.htm)).
- *Advanced User Guide*, Appendix I (in `docs/manuals_text/`).

### Model B+

Every B+ ROM socket has a device-size link selecting 16K mode (W,
default - one image aliased across the slot pair) or 32K mode (E -
two distinct halves at the two slot numbers): **S9** IC35, **S11**
IC44, **S12** IC57, **S15** IC62, **S18** IC68, **S19** IC71. Per
the Model B+ Service Manual sec. 5.4.1.

S19 is hardwired East at the factory because IC71 holds the 32K
MOS+BASIC system ROM; the other five ship in W and our emulator
matches that. Modelling 32K mode for user sockets requires a per-
socket "16K vs 32K" enum in `MotherboardLinks` and topology entries
that split the socket into two distinct logical entries when 32K
mode is selected. Niche enough that it's left as future work.

Earlier comments here described S18/S19 as speed links - they aren't;
that was confusion with the Model B's links of the same number.

### Master 128

Banks 0-3 are the two cartridge slots, which cartridge extensions provide
(see `runtime_configurable` above); banks 4-7 sideways RAM; bank 8 the IC27
ROM socket; banks 9-15 the MegaROM, locked: the 1 Mbit ROM in IC24 that holds the
MOS in its other half, so these banks follow the MOS. Links LK18 and
LK19 (`--motherboard-link lk18=east`, `lk19=east`) turn banks 4/5 and 6/7
from sideways RAM (West, as shipped) into the halves of a 32K ROM in IC41 and
IC37, filled with `--sideways`.
