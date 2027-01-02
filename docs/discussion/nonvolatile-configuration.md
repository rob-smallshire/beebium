# Non-Volatile Configuration: the Master's CMOS, in Bytes and in Words

Status: designed and built, 1 January 2027; all four rounds are on master.
Issues #332 (a preset carries an initial CMOS configuration) and #308 (the
Master does not accept `--auto-boot`). Shipped in the release after v0.30.0.
Section 14 records where the build departs from the text above, which is
kept as the design that was argued for.

## 1. The problem

A Model B's start-up options are eight keyboard links, and Beebium gives them
three ways: `--auto-boot`, `--screen-mode` and `--links` on the command line,
and `startup` in a preset. The Master series has no links. Its start-up
options, and much else, live in non-volatile memory: on the Master 128 the
50 bytes of CMOS RAM in the MC146818 clock, on the Master Compact a 128- or
256-byte serial EEPROM, and on a Model B with the Integra-B board the CMOS RAM
of IBOS's own clock. The MOS reads that memory at every reset, and
`*CONFIGURE` writes it.

Today Beebium seeds the Master's CMOS from one fixed image, the Welcome
Guide's configuration (`Master128CmosSeed.hpp`), keeps it across Break, Save
and relaunch in the battery-backed unit `master-128-cmos`
(`nvram/master-128-cmos.bin`, `docs/machine-directory.md`), writes byte 0 for
`--station`, and refuses `--auto-boot`, `--screen-mode`, `--links` and a
preset's `startup` with a sentence (`docs/master-128.md`, "The keyboard").
So a Master preset cannot boot its disc, a test cannot start a Master booted,
and a preset's thumbnail shows the MOS prompt.

## 2. The principle: bytes underneath, words on top

The memory itself has no meaning. Somebody may run a Master with another
operating system that lays the bytes out differently, and a ROM may keep its
own settings in the bytes allocated to it. So the bottom layer is bytes, and
nothing in the emulation depends on what they mean.

Nearly every user, though, runs MOS 3.20 or 3.50 and thinks in
`*CONFIGURE`'s words: BOOT, LANG 12, FILE 13, MODE 7. So above the bytes is a
vocabulary: a named list of options, each a rule for reading and writing some
bits of some byte. A vocabulary belongs to a firmware, not to a machine. The
Master 128's two MOS releases share one; the Compact's MOS 5 shares most of it
with a different byte count; IBOS has its own. Beebium ships the vocabularies
it knows and applies a model's default one; the byte form is always there for
everything else.

Three consequences:

- A preset, the command line and the API may each speak either form, and the
  two compose: words are encoded to bytes, then bytes are laid over them.
- The emulation core changes not at all. The clock already holds a 64-byte
  register image and gives `poke_ram`; the vocabulary is a table in the server
  and the clients, never in `Master128Hardware`.
- The store's size and its seed are the model's; the vocabulary's table says
  which of those bytes it uses.

## 3. Concepts

**Store.** A machine's non-volatile configuration memory: a byte count, a
seed, and the battery-backed unit that persists it. The Master 128's store is
the 50 CMOS RAM bytes, addressed 0 to 49 as OSBYTE &A1 and &A2 address them
(clock register 14 + n); the clock's time and control registers are not part
of the store, they are the clock's. The Integra-B's store is IBOS's CMOS RAM
through the same chip. The Compact's, when modelled, is its EEPROM. A model
has at most one store.

**Seed.** What the store holds before anything has been written: the Welcome
Guide's configuration on the Master, IBOS's full-reset state on the
Integra-B. Unchanged by this design. A seed that depends on what is fitted
(the Integra-B's TUBE when a coprocessor is present) stays as it is.

**Vocabulary.** A named table of options over a store. Each option has a name
in the firmware's own words, a kind (flag, choice, number, pair of numbers),
the byte and bits it occupies, and its encoding. The Master 128's is
`acorn-mos-3` (section 5). A vocabulary also names the bytes it does not
define (reserved, a ROM's own, the user's), so that a client can show them as
bytes without pretending to understand them.

**Configuration.** A set of option values in a vocabulary, possibly partial.
**Bytes.** A sparse set of byte values, possibly partial. A preset's,
the command line's and the API's input is one or both of these; the output is
a full store image laid over the seed.

## 4. Where the configuration is applied

The same rule #332 states and the machine directory already follows for
battery-backed state: the seed, then the preset, then the command line, is
what a store holds **until it has saved anything**. So:

- every start of a transient machine applies seed, preset, command line;
- the first start of a saved machine does the same, and from then on the
  machine's own `nvram/<unit>.bin` wins, exactly as today;
- `reset-battery` and `SystemService.ResetBattery` return to seed plus preset
  plus command line, not to the bare seed, since that is what "as new" means
  for a machine made from that preset;
- `capture-screenshot` applies it too, so a preset's thumbnail shows the
  booted game;
- `--station` keeps writing byte 0; it is an option of the vocabulary too
  (STATION is not a `*CONFIGURE` word, but byte 0 is the station), and the
  econet key stays the one place a preset gives it.

Order within a start: seed; the preset's `configure` words; the preset's
`bytes`; the command line's words; the command line's bytes. A later layer
that touches bits an earlier one set wins, and `resolve-preset` reports each
such overlap as a note, since a preset author who writes both `"boot": true`
and byte 16 probably meant one of them.

## 5. The Master 128 vocabulary, `acorn-mos-3`

From the New Advanced User Guide, 19.5, with the encodings settled against
MOS 3.20's `*STATUS` (`docs/master-128.md`, "The seed"). Byte addresses are
OSBYTE &A1 addresses. `*CONFIGURE` words are given as the preset writes them,
lower case, with paired words (BOOT/NOBOOT) as one key.

| Key | `*CONFIGURE` | Kind | Byte, bits | Encoding |
|-----|--------------|------|------------|----------|
| `station` | (none) | 0-254 | 0 | as is; the econet key's `station` |
| `fs` | FS net.stn (ANFS's) | 0-254, 0-254 | 2, 1 | network in byte 2, station in byte 1, as is |
| `ps` | PS net.stn (ANFS's) | 0-254, 0-254 | 4, 3 | network in byte 4, station in byte 3, as is |
| `file` | FILE n | 0-15 | 5, d0-3 | n |
| `lang` | LANG n | 0-15 | 5, d4-7 | n |
| `unplug` | INSERT n, UNPLUG n | list of 0-15 | 6 (ROMs 0-7), 7 (ROMs 8-15) | bit clear = unplugged; the list is the whole state, `[]` every ROM inserted |
| `mode` | MODE n | 0-7 or 128-135 | 10, d0-2 and d3 | d0-2 = n mod 8; d3 = 1 for a shadow mode (MOS 3.50 writes MODE 128+n) |
| `tv` | TV x,y | -4..3, 0/1 | 10, d5-7 and d4 | d5-7 = x in three-bit two's complement; d4 = y, the interlace (1 = off) |
| `fdrive` | FDRIVE n | 0-7 | 11, d0-2 | n |
| `caps` | CAPS / NOCAPS / SHCAPS | `lock` / `none` / `shift` | 11, d3-5 | d5 = CAPS, d4 = NOCAPS, d3 = SHCAPS, one set |
| `dir` | DIR / NODIR | bool | 11, d6 | 0 = load DIR, 1 = no |
| `drive` | HARD / FLOPPY | `hard` / `floppy` | 11, d7 | 1 = FLOPPY |
| `delay` | DELAY n | 0-255 | 12 | n |
| `repeat` | REPEAT n | 0-255 | 13 | n |
| `ignore` | IGNORE n / NOIGNORE | 0-255 or `none` | 14, and 15 d1 | 15 d1 = 1 for NOIGNORE |
| `tube` | TUBE / NOTUBE | bool | 15, d0 | 1 = TUBE |
| `baud` | BAUD n | 1-8 | 15, d2-4 | n - 1 |
| `print` | PRINT n | 0-4 | 15, d5-7 | n |
| `loud` | LOUD / QUIET | bool | 16, d1 | 1 = LOUD |
| `tube_location` | INTUBE / EXTUBE | `internal` / `external` | 16, d2 | 1 = EXTUBE |
| `scroll` | SCROLL / NOSCROLL | bool | 16, d3 | 0 = SCROLL |
| `boot` | BOOT / NOBOOT | bool | 16, d4 | 1 = BOOT |
| `data` | DATA n | 0-7 | 16, d5-7 | n |

Bytes the vocabulary does not define, which a preset reaches only as bytes:
8 (Edit's), 9 (telecommunications), 17 (ANFS), 18 (the Compact's joystick), 19
to 29 (reserved), 30 to 45 (one per sideways ROM), 46 to 49 (the user's).

The keys are named for what a user types, not for the bits: `boot`, not
`autoboot`, because `*CONFIGURE BOOT` is the word, and `drive` rather than
`hard` because the pair is a choice. `tube_location` is the one invented
name, because INTUBE/EXTUBE has no noun (`tube_socket` is taken: in the code
it is the external socket beside `internal_tube_socket`).

Every bit belongs to exactly one key, so decoding has one answer and an
overlap can only be words against bytes, or preset against command line.
That is why there is no `interlace` key (it is `tv`'s y) and why the ROM
bits are one key, `unplug`, whose list is the whole state rather than a
pair of `insert` and `unplug` lists that could both name bank 4. On the
command line INSERT n and UNPLUG n stay as the MOS has them, each changing
one bank's bit, so `--configure "UNPLUG 5"` over a preset's `[4]` gives 4
and 5.

The developer encodes the vocabulary once, as data in the server (a table
of options), and the same table drives encoding, decoding, `resolve-preset`'s
display, `describe-preset-schema` and the error messages. The clients read
the table from `describe-preset-schema`; they do not copy it.

## 6. Preset form

A new top-level key, `nvram`, on any model with a store:

```json
"nvram": {
  "configure": { "boot": true, "drive": "hard", "file": 13, "mode": 7, "tv": [0, 1] },
  "bytes": { "30": 1, "46": 255 }
}
```

- `configure` is a configuration in the model's vocabulary; unknown keys and
  out-of-range values stop the launch with a sentence naming the key and the
  words it accepts.
- `bytes` is a sparse map of byte address to value 0-255, addresses as strings
  because JSON keys are; an address beyond the store's size stops the launch.
- Either may be absent. Options and bytes left out keep the seed's values.
- On a model without a store, `nvram` is refused as `startup` is on the
  Master: "this model keeps no non-volatile configuration".
- `startup` stays refused on the Master. It is the links, and the Master has
  none; `--auto-boot` (section 7) is how the shared meaning is carried.

`resolve-preset` writes the key with the seed's defaults filled in as it does
for `startup`, in the vocabulary's key order, `bytes` sorted by address and
holding only the bytes the vocabulary does not define (a byte the words cover
is written as words). A preset made `create-preset --from` a saved machine
carries the machine's store decoded the same way: its words, and the bytes
the words do not cover that differ from the seed. The clock's time offset is
not configuration and is not carried.

`describe-preset-schema` gains a section `nvram`: `size`, `vocabulary` (its
name), `options` (each key with its `configure` word or words, kind, range or
choices, default from the seed, byte and bits, and a one-sentence
description), and `undefined_bytes` (ranges, each with a label: "Edit",
"Sideways ROM n", "User"). That is what the clients build a configurator
section from.

## 7. Command line

- `--auto-boot` is accepted on every model. On a machine with links it sets
  the link, as now; on a machine with a store it sets the vocabulary's `boot`.
  Likewise `--screen-mode n` sets `mode`. They are the same affordances on
  every model, which is what #308 asks for. `--links` stays a links-only
  option and is refused on the Master as now.
- `--configure "<words>"` takes `*CONFIGURE`'s own argument text, one option
  per occurrence or several comma-separated: `--configure "BOOT, FILE 13,
  HARD"`. The server parses it with the vocabulary's words exactly as the MOS
  spells them, case-insensitively. This is the form a user who knows the
  Master already knows, and the form a script pastes from the README.
- `--nvram-byte <address>=<value>` sets one byte, repeatable.
- Numbers on the command line, in `--configure` and `--nvram-byte` alike, are
  read as the MOS reads them: a token of digits is decimal, a token with a
  hex letter in it is hex, and a `&` or `0x` prefix is allowed but never
  needed. So `UNPLUG 10` and `UNPLUG A` name the same bank, and `16=12`,
  `16=&C` and `16=0xC` are the same byte. A token that fits neither
  (`UNPLUG 1G`) stops the launch with a sentence. In a preset, JSON numbers
  are decimal and nothing else; the words are the preset's hex.
- Precedence follows section 4: the command line lays over the preset per
  option and per byte. `--auto-boot` and `--configure BOOT` are the same
  option; the last given wins, without an error.
- `create-preset` accepts the same three and writes them into `nvram`.

## 8. Running machine

The store is readable and writable on a running machine through a small new
service, `NonvolatileService` (`nvram.proto`):

- `GetStore`: `present`, `size`, `vocabulary`, `bytes` (the whole store as a
  read would return it), plus `configuration` decoded as a map of key to
  value text, so a client need not decode.
- `SetBytes`: a sparse map; applied through `poke_ram` under the emulation
  pause, as `EconetService` writes byte 0 today.
- `SetConfiguration`: a map of key to value text in the vocabulary; encoded by
  the server and applied the same way. Unknown key or bad value:
  INVALID_ARGUMENT with a sentence.
- A machine without a store: `present` false, and the setters return
  FAILED_PRECONDITION.

A write takes effect when the MOS next reads the store. Measured on the
Master and the Integra-B: BOOT, MODE and FILE are read only at Ctrl-Break,
while a plain Break re-reads DELAY and CAPS. The response therefore says
"The change takes effect at the next Ctrl-Break", and the macOS client's
sidebar can say the same.
Writing byte 0 by either setter also updates Econet's station, through the
existing `adopt_cmos_station` path, so the two never disagree.

`DeviceInspection`'s `GetRealTimeClockState` already gives the whole chip for
the debugger; it stays as it is.

## 9. The clients

For this release the server, the presets, the CLI and the Python client
carry the feature; the Python client gets `get_nvram`, `set_nvram_bytes` and
`configure` on the machine object, and `beebium-console` needs nothing. The
macOS New Machine configurator gains a "Configuration" section for a model
whose `describe-preset-schema` has `nvram`, built from the section's
`options`: flags as switches, choices as pop-ups, numbers as fields, in the
schema's order, with the seed's defaults shown; `bytes` is not edited in the
GUI this round. It takes the place the "Keyboard links" section has on the
Model B. The Linux and Windows clients have the same section from the same
schema (#404, #405; 2 January 2027). The sidebar shows nothing new this round; a running machine's
configuration is the guest's `*STATUS`. The section as built, and the rule
that makes the seed rather than the resolved document its baseline, are
specified in `docs/client-specification.md`, section 5.11.

## 10. Other stores

**Integra-B.** IBOS keeps its configuration in the same chip's CMOS RAM from
byte 0, with its own layout, and its seed already carries TUBE when a
coprocessor is fitted (`IntegraBBatterySeed.hpp`). Its store is larger than
the chip, though: the user guide (section 1, "RTC Memory", and the
`*FX162,127,X` command of section 9-4) says the fifty clock bytes "in
conjunction with seventy-eight bytes in the Private Ram" hold the
configuration, and OSBYTE &A1/&A2 address all 128 of them, the upper 78 in
the board's battery-backed private RAM (unit `integra-b-board-ram`). So the
Integra-B's store is 128 bytes spanning two units, and the store seam must
allow that: a store is a byte count and a mapping of each address to a unit
and offset, not a unit. Byte 127 is the sideways RAM fitted mask the start-up
banner reads.

IBOS 1.20's `*CONFIGURE` vocabulary, from the guide's section 3-1, is the
`integra-b-ibos` table. Parameter options: ALARM 0-63 (the alarm's period,
pitch and volume as `%vpptta`), BAUD 1-8, DATA 0-7, DELAY 0-255, FDRIVE 0-3,
FILE 0-15 with an optional D or N for the DNFS, IGNORE 0-255, LANG 0-15,
MODE 0-7 or 128-135, OSMODE 0-5 (the operating system it presents: B, B with
shadow, B+ 128, Master 128, B+, Compact), PRINTER 0-4, REPEAT 0-255, TV
0-255,0-1. Text options: BOOT/NOBOOT, CAPS/NOCAPS/SHCAPS, SHX/NOSHX (the
main-to-shadow memory exchange on a mode change), TUBE/NOTUBE. IBOS 1.26,
the bundled ROM, is the community rebuild of 1.20 and adds no option the
guide lacks that we know of. The guide gives no byte layout: it comes from
the IBOS source, which is public, checked as the TUBE bit was (`*CONFIGURE`
then read the registers back through `DeviceInspection`). Until the table
exists the Integra-B has the store and the `bytes` form, and `--auto-boot`
is refused there with a sentence. The keys follow the Master table's where
the words are shared (`boot`, `caps`, `tube`, `file`, `lang`, `mode`, `tv`,
`baud`, `data`, `delay`, `repeat`, `ignore`, `fdrive`) and add `alarm`,
`osmode`, `printer` (IBOS's word for the Master's PRINT) and `shx`.

**Master Compact.** Not modelled. When it is, its store is the EEPROM, 128 or
256 bytes, and the vocabulary `acorn-mos-5` is this table with byte 18's
joystick settings and whatever else MOS 5 adds; OSBYTE &A1 with X=255 reports
the size, which the store's `size` answers. Nothing here has to change.

## 11. Tests

- The vocabulary table: every option encodes into the bits the table says
  and decodes back; the seed decodes to the `*STATUS` text in
  `docs/master-128.md`, word for word, which pins the encodings.
- Presets: a Master preset with `"boot": true` starts booted (the existing
  `test_boot_*` pattern: a disc whose `!BOOT` writes the screen, read with the
  screen text library); words then bytes overlap yields the note; an unknown
  word and a byte out of range stop the launch with the sentence; `nvram` on
  a Model B is refused; `resolve-preset` round-trips a preset with both forms;
  `create-preset --from` a saved Master whose CMOS was changed by `*CONFIGURE`
  writes the change as words.
- The saved-machine rule: a saved machine's `nvram/` beats the preset on its
  second start; `reset-battery` returns to seed plus preset.
- CLI: `--auto-boot` on the Master boots; `--configure "BOOT, FILE 13"`
  equals the preset form; `--nvram-byte 16=0x12` lays over `--configure`.
- Service: Get after Set returns the bytes; Set of byte 0 changes Econet's
  station; FAILED_PRECONDITION on a Model B.
- Python client: the three calls, against a transient Master.

No test types `*CONFIGURE` through the keyboard.

## 12. Rounds

1. **Store and vocabulary in the server.** The store seam over the existing
   unit, the `acorn-mos-3` table, encode and decode, the seed's `*STATUS`
   test. The preset key, `resolve-preset`, `describe-preset-schema`,
   `create-preset`, the command line, and the apply-order rule including
   `reset-battery` and `capture-screenshot`. Docs: `preset-schema.md`
   (the key, the schema section, "Which models accept what", the CLI table),
   `master-128.md` ("The keyboard" paragraph and a new "Configuration"
   paragraph), `machine-directory.md` (the reset rule), `deployment.md` if
   the CLI table lives there. Closes #332 and #308.
2. **The service and the Python client.** `nvram.proto`, the three calls, the
   Python methods, `grpc-server.md`.
3. **The macOS configurator section.** From the schema; the spec 7.x
   paragraph for New Machine gains the section as platform-latitude in form.
4. **Shipped presets.** Any Master preset that carries a bootable disc gains
   `"boot": true` and the filing system it needs, and its thumbnail is
   recaptured.

All four rounds are built. Round 4 needed no change: no shipped Master or
Integra-B preset carries a bootable disc.

## 13. Open questions

- Whether a vocabulary may be chosen by a preset (`"vocabulary": "none"`) for
  a machine running another operating system, so that `resolve-preset` shows
  bytes only and `configure` is refused. Cheap, and honest; not needed for
  the release.

## 14. As built

All four rounds landed on master on 1 January 2027. Where the build differs
from the sections above, the build is right and this records it:

- **The Integra-B table exists**, measured against IBOS 1.26 by typing each
  `*CONFIGURE` and comparing the store, not read from the source. Addresses
  0-49 are the clock; 50-127 are private RAM at &8380+n, confirmed with
  `*FX162` at seven addresses. OSMODE is byte 50 bits 0-2, SHX byte 50 bit 3,
  ALARM byte 51 bits 0-5. FILE's D/N letter is its own key, `dnfs`, byte 16
  bit 0, and `FILE 3N` works in `--configure`. `lang` takes one number or
  two (without a coprocessor, and with one); one number sets both. FDRIVE
  takes 0-7 where the guide says 0-3; OSMODE takes 0-5 as the guide says,
  though IBOS 1.26's own help says 0-4. `--auto-boot` works on the Integra-B;
  before, it set the keyboard link, which IBOS ignores. `--nvram-byte 127=31`
  gives the 160K banner.
- **Keys.** `acorn-mos-3`: station, fs, ps, file, lang, unplug, mode, tv_position, tv_interlace,
  fdrive, caps, dir, drive, delay, repeat, ignore, tube, baud, print, loud,
  tube_location, scroll, boot, data. `integra-b-ibos`: file, dnfs, lang,
  unplug, mode, tv_position, tv_interlace, fdrive, caps, delay, repeat, ignore, tube, baud, printer,
  boot, data, osmode, shx, alarm.
- **Schema.** Each option also carries `label`, `occupies` (the bytes and
  bits), `preset_key` where another key owns it (station: `econet.station`,
  and `station` is refused under `nvram.configure`), `ranges` or `numbers`
  for the kinds with several, and `one_for_all` for `lang`. Each choice of
  a `choice` option carries a `label` a user reads ("Hard disc", "Floppy
  disc"; "Shift reverses Caps Lock"; "Internal Tube"), and `ignore`'s `none`
  is labelled "None"; the configurators show the label and write the value.
  The section's `label` is "Configuration".
- **FS and PS are ANFS's words, not the MOS's** (2 January 2027): the MOS
  offers a word it does not know to the ROMs, by service calls &28 and &29,
  and ANFS answers these. They are in `acorn-mos-3` all the same, because the
  Reference Manual reserves bytes 1 to 4 for them and the vocabulary is the
  map of the Master's CMOS, not the MOS's list of words; `station` is there on
  the same footing. ANFS has no servers of its own to fall back on: it takes
  the four bytes as they are when it starts. Each option is `numbers` named
  `network` and `station`, and its `separator` is ".", because ANFS takes and
  prints `FS 3.200`. The dot belongs to `--configure`'s text and to the error
  sentences; a preset, `resolve-preset` and the schema's `default` have the
  array `[3, 200]`, and NonvolatileService its text form, `3,200`.
- **A station alone keeps the network in force.** `--configure "FS 42"`, and a
  preset's `"fs": 42`, set the station's byte alone, over whatever an earlier
  word, the preset or the seed gave for the network; `resolve-preset` writes
  the pair that results. This is what ANFS's `*FS 42` does with the server in
  use, by its disassembly, and not what its `*CONFIGURE FS 42` does, which has
  a fault: it reads the network there is, then writes a byte of workspace that
  only a number before a dot sets. Typed at ANFS 4.26 with network 3 or 0
  configured, it stored 155, or 7 after `*CONFIGURE PS 7.9`, or 0 after
  `*HELP`. Given both numbers ANFS stores both, so type both there.
- **TV is two options** (2 January 2027), not the pair of section 5:
  `tv_position`, a number from -4 to 3, and `tv_interlace`, a flag that is
  true when the bit is clear. The pair was the firmware's argument list, and
  its second number, 1 for off, needed the manual. There is no `tv` key.
  `--configure "TV x,y"` still takes the MOS's text and sets both. Given one
  number, MOS 3.20 takes the second as 0, so interlace goes on whatever it
  was, and IBOS 1.26 refuses the command; both were measured by typing it,
  and `--configure` does the same on each model.
- **Numbers with names.** A `number` option whose every value means something
  a user can read carries `values`, each a `value` and a `label`, covering
  its ranges in order: `baud`, `data`, `print` (the Integra-B's `printer`),
  `tv_position` and the Integra-B's `osmode`. The numbers are the technical originals and stay what a
  preset, the command line and the service hold; but a user should not need
  the manual to set the printer, so a client offers the labels as a pop-up,
  and the descriptions no longer explain the numbering. The directions of
  `tv_position` were checked on MOS 3.20: `*TV 255` takes one from the
  6845's vertical sync position, which lowers the picture a line, as the
  user guides say.
- **`fdrive` has no such names**, because its numbers mean different things to
  different filing systems, read from the ROMs. DFS 2.24 (MOS 3.20's) looks
  at bit 1 alone: clear gives the 1770 step rate code 0 (6 ms), set code 3
  (30 ms). DFS 2.45 (MOS 3.50's) gives bits 0 and 1 to the 1770 as the code,
  so 1 is 12 ms and 2 is 20 ms. ADFS 1.50 reads bit 1 as DFS 2.24 does, and
  bit 0 turns write precompensation off. One vocabulary serves both MOS
  releases, and the Integra-B may hold any DFS, so a label would be wrong
  somewhere.
- **`resolve-preset`'s `bytes`** holds only bytes that were given, or that
  no word can express, not every undefined byte.
- **Overlap** between words and bytes is a warning, and only when they
  disagree.
- **A saved machine** warns when it ignores command-line configuration, as
  section 4 says it must.
- **`create-preset` and `create-machine` from a saved machine** no longer
  copy its `machine.json`, `nvram/` or `extensions/`.
- **`SetConfiguration` accepts `station`.** Byte 0 goes through
  `set_station_id` as `EconetService` does, so the guest keeps its old
  number until Break.
- **Python client:** `get_nvram`, `set_nvram_bytes` and `configure` are
  methods of `Beebium`; refusals raise `NvramError`. The TypeScript client
  has the generated stubs only.
- **`--links` and a preset's `startup` are refused** on the Integra-B as on
  the Master, with a sentence naming `--auto-boot`, `--screen-mode`,
  `--configure` and `nvram` instead: the Integra-B's memory no longer
  satisfies `HasStartupLinks`, since IBOS ignores the keyboard links.
- **The macOS Configuration section** (round 3) is built from the schema:
  flags as switches, choices as pop-ups showing the labels, numbers as
  fields checked against `ranges`, `numbers` as one field per number, and
  `banks` as sixteen check boxes in two rows of eight, ticked meaning
  unplugged. Its baseline is the seed, not the resolved document: the client
  resolves the draft once more without its `nvram` to learn the seed of the
  machine being built (the Integra-B's seed turns TUBE on only with a
  coprocessor fitted), shows that as each default, and writes into
  `nvram.configure` only what differs, re-learning the seed when the
  extensions change. Keyboard links and Configuration share one sidebar
  mode, since a machine has one or the other. `station` is not shown (it
  belongs to the Econet section) and `bytes` passes through unedited.
- **The Linux and Windows clients** have the Configuration section too
  (#404, #405): a check box for a flag, a combo box for a choice, the banks
  as two rows of eight, the description as caption and tooltip; the seed
  learned by resolving the draft without its `nvram` and again when the
  extensions change, a user-set option kept when the seed comes round to it
  (specification 5.11 as amended). The TypeScript client has the generated
  stubs only.

