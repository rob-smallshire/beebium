# The Library Manifest

The schema of the sidecar manifests for #321, settled on 2026-11-27. The
server's `LibraryLoader` reads floppy disc sidecars from the first slice
on; tape and ROM sidecars follow when their kinds are served. The design
around the schema is `docs/discussion/library-design.md`.

## What the library is

The library is the curated set of images Beebium ships for a user to pick
from: ROM images (the MOS, sideways ROMs, and later PHROMs), floppy disc
images, and tape images, with other kinds (video discs) to follow. Every
item is a payload file with a sidecar manifest beside it, named for the
same stem:

```
roms/acorn-adfs_1_30.rom
roms/acorn-adfs_1_30.json
discs/library/hybrid-music-5000-system-4.ssd
discs/library/hybrid-music-5000-system-4.json
tapes/library/acorn-welcome-cassette.uef
tapes/library/acorn-welcome-cassette.json
```

The manifest says what the item is, where it came from, what it needs from
a machine, and which machines it is offered on. The server reads the
manifests, compares them with the running or proposed machine, and lists
the items a client may offer. Nothing about an image's contents is learned
from the image; only the manifest speaks.

The blank disc and tape templates in `discs/blank/` and `tapes/blank/` are
not library items and carry no manifest. A blank is something a disc is
created from; a library item is something that is inserted or fitted.

An image without a manifest is not a library item and is ignored by the
listing: not an error, not a warning, just absent. This is deliberate, so
that the library is built out progressively, one sidecar at a time, while
the files it does not yet describe stay where they are. ROMs are the
exception: every ROM the server ships has a sidecar, whether or not it is
offered anywhere, so that its title, hash, provenance and licence are
recorded in one place and the hard-coded ROM manifests can retire. Whether
a described ROM is offered to a particular machine is not the sidecar's
business: the server drops a ROM the machine already has (see "What the
machine already has" below), so the BASIC ROMs, the Master's built-in
ADFS and the Terminal ROMs are described like any other and simply never
appear on a machine whose preset fitted them. Such a file may
still be named on the command line, by bare name for a ROM
or SCSI master as today and by path for anything, but it is not listed and
not offered.

## The item's name

An item is referred to by its stem, the file name without its extension:
`acorn-adfs_1_30`, `hybrid-music-5000-system-4`. The stem is the item's id.
It appears on the command line and in a saved machine, so it
never changes once shipped; a corrected or different image is a new item
with a new id (`l3fs-v1_26c`, not a changed `l3fs-v1_26b`). A bare name,
one with no directory component, is a library reference; a path is the
user's own file.

Stems are lower-case ASCII letters, digits, `-` and `_`, by the convention
the ROM directory already follows: publisher, hyphen, product, underscore,
version with `_` for the point.

A ROM delivered as several sideways ROMs that must be fitted together
(Acornsoft's Logo and ISO Pascal each fill two) is one item with one id
and one sidecar. Its parts carry the id plus a part number in a dotted
segment of their own, so it cannot be mistaken for a version component:
`acornsoft-logo_1_0e.1.rom`, `acornsoft-logo_1_0e.2.rom`, described by
`acornsoft-logo_1_0e.json`. Part 1 is the ROM the publisher labelled
first. The user chooses the item once and the machine fits every part;
two rows in a picker, one per half, would put the ordering back on the
user, which is the confusion curation exists to remove.

## The schema

One JSON object per file. Field order is as below by convention.

| Field | Kind | Required | Meaning |
|---|---|---|---|
| `schema` | all | yes | `1`. Bumped only when a field changes meaning. |
| `kind` | all | yes | `rom`, `floppy-disc` or `tape`. Must agree with the directory the file is in. |
| `filename` | all | yes, unless `parts` | The payload's file name, so a manifest is readable on its own. Must be the stem plus the payload's extension. |
| `sha1` | all | yes, unless `parts` | Forty lower-case hex digits of the payload. Binds the manifest to one image; CI checks it, and the server reports a mismatch rather than listing the item. The existing ROM manifests already identify a ROM this way. |
| `parts` | `rom` | no | For a ROM delivered as several sideways ROMs fitted together: an ordered list of `{ "filename", "sha1" }`, one per part, part 1 first, replacing the flat `filename` and `sha1`, which a set does not carry. Each filename is the stem, a dot, the part number from 1 without gaps, and the extension. See "ROM sets" below. |
| `title` | all | yes | What a user sees: "Acorn ADFS 1.30", "Hybrid Music 5000 System Disc 4". Includes the version, because two versions sit side by side in a menu. |
| `publisher` | all | yes | "Acorn", "Acornsoft", "Hybrid Technology", "Computech". |
| `version` | all | no | "1.30". Omitted where the item has none. |
| `date` | all | no | ISO prefix, as precise as is known: "1985", "1986-08", "1986-08-14". Presets already use this form for their release date. Never read out of the image; a curator copies it in. |
| `description` | all | yes | One or two sentences, for a tooltip or a detail pane. What it is, what it is for, anything a user must know ("needs the Music 5000 fitted"). |
| `keywords` | all | no | Words a search should match that the title does not contain, as plugin manifests have. |
| `source` | all | yes | Where the image came from, as a sentence: the archive, the person, the dump. Never a private host or path. |
| `licence` | all | yes | Whose copyright it is, and no more: "Copyright Acorn Computers". |
| `requires` | all | yes (may be `{}`) | What the item needs from the machine, in the owning subsystem's vocabulary; see below. The server evaluates it and reports a reason when it fails. |
| `provides` | `rom` | no | What the ROM offers to the machine, the mirror of `requires`; see below. Today one key, `filing_system`, which lets a floppy's `requires.filing_system` be matched against the fitted ROMs. |
| `models` | all | `rom`: yes, non-empty; others: no | Model ids the item is for: the machines a curator would offer it on, drawn from where it works and where it is useful. Not a compatibility claim in either direction; ADFS 1.30 would run on a Master and is listed for the B and B+ only, because the Master has its own. Decisive for ROMs: a ROM is offered only on the models listed, whatever `requires` says, and only when the machine does not already have it. For discs and tapes a restriction on top of `requires`, for the case where readable is not sensible; absent means any model whose hardware passes `requires`. A model left out gives the reason "Not offered on the BBC Master 128." |
| `notes` | all | no | Curator's notes, not shown to users: why a model is excluded, what was tested, what is unknown. |
| `pointers` | `rom`, `floppy-disc` | no | Where the software keeps its pointer position, for the pointing-device loop (`docs/pointing-devices.md`): a list of descriptors, one per program on the image that keeps a position, each a driver ROM's own pair (the AMX Super ROM's OSWORD 64 coordinates) or an application's copy. See "The pointer descriptors" below. Metadata, so that no address is baked into Beebium. |
| `palprom` | `rom` | no | For a ROM on a PALPROM carrier: a 32K, 64K or 128K image in one sideways socket whose 16K window a PAL switches between banks on reads. The block says how: a `window` and an ordered list of `triggers`. The image is the single `filename`; a block and `parts` are never given together. See "PALPROM ROMs" below. |

Model ids are the server's own: `model-b`, `model-b-plus`,
`model-b-plus-128k`, `model-b-romram`, `model-b-atpl-sidewise`,
`model-b-watford-rom-ram`, `model-b-integra-b`, `master-128`. CI rejects
any other string, so a misspelt model cannot silently hide an item.

Writability is not declared. The server knows which formats it can write
(a floppy image and a plain UEF; not a ROM, a CSW, a WAV, or a UEF whose
base frequency changes) and reports it in the listing; the clients offer
Save a Copy and Restore Original only for a writable item.

### `requires` keys common to every kind

| Key | Values | Meaning |
|---|---|---|
| `extension` | a plugin's manifest `name`, or a list of them | The item needs that extension attached: the Music 5000 system disc and the AMPLE ROM both need `hybrid-music-5000`. Fails with "needs the Hybrid Music 5000 fitted", using the plugin's display name. |
| `rom` | a library ROM id, or a list of them | The item needs that ROM fitted, in any sideways slot or the MOS socket as its own `socket` says: the Music 5000 system disc needs `hybrid-ample_1_00`. Matched by the ROM's SHA-1, so a renamed image still counts. Fails with "needs the Hybrid AMPLE 1.00 ROM", using the ROM's title. A client may offer to fit it. |
| `econet` | `true` | The item needs the Econet interface enabled, with whichever transport is attached: the Econet utilities disc, the L3FS discs. Fails with "needs Econet enabled". The interface is built in and only the transport is a plugin, so this is a machine key, not an `extension`. |
| `coprocessor_family` | a CPU family as the coprocessor's `CpuDescriptor` names it: `6502`, `arm1`, `ns32016` | The item needs a Tube coprocessor of that CPU family attached, whichever plugin provides it: Hi-BASIC needs `6502`, which the 65C02 and the 65C102 coprocessors both are. Fails with "needs a 6502 second processor fitted". This is the "any one of" case for coprocessors: the family is what the software needs, not a list of plugins. |

A list means all of them. There is no way to say "any one of these"; a disc
that works with any DFS says `filing_system`, below, not a list of DFS ids,
and a disc that needs Econet says `econet`, not a list of transports. When a
new "any of" case appears, the answer is a new key naming what the item
actually needs, in the machine's vocabulary.

Coprocessor software is the plain `extension` case: the ARM Evaluation
System discs require `acorn-aes-coprocessor`. Offering them on a
machine without the coprocessor would be pointless, so they are hidden
there. Software that runs in any coprocessor of one CPU family, as
Hi-BASIC runs in the 65C02 and the 65C102 alike, says
`coprocessor_family` instead, since two plugins in `extension` would mean
both. The Panos discs say `ns32016`: they run on the 32016 Co-Processor and
the Cambridge Workstation's board alike, and fail with "needs a 32016
second processor fitted".

### `requires` for a ROM

| Key | Values | Meaning |
|---|---|---|
| `socket` | `mos`, `sideways`, `phrom`, `cartridge` | Which socket the image is for. Decides which picker offers it: the MOS field never shows a sideways ROM and a slot never shows a MOS. Required. |
| `fdc_chip` | `8271`, `WD1770` | For a disc filing system: the controller it drives, as `DiscControllerInterface::fdc_chip()` names it. Replaces `DfsRomManifest`. A machine with the other controller, or none, fails with "needs the WD1770 disc controller; this machine has the 8271". |
| `mos` | a MOS ROM id | For a ROM tied to one MOS release, as the two Terminal ROMs are. Fails unless that MOS is fitted. |

The two existing manifests fold in: `OsRomManifest` becomes the MOS
entries' `sha1` and `title`; `DfsRomManifest` becomes the DFS entries'
`fdc_chip`.

### `provides` for a ROM

| Key | Values | Meaning |
|---|---|---|
| `filing_system` | `dfs`, `adfs` | The disc filing system this ROM provides: every DFS and DNFS says `dfs`, every ADFS says `adfs`, ANFS says nothing. A floppy's `requires.filing_system` passes when a fitted ROM provides it. A ROM with no sidecar is matched by a short list of known SHA-1s until its sidecar is written. |

`fdc_chip` cannot serve this purpose because DFS 2.26 and ADFS 1.30 both
drive the WD1770. `provides` is where any later "what this item offers" key
goes, so the schema does not grow bare fields one at a time.

### `requires` for a floppy disc

| Key | Values | Meaning |
|---|---|---|
| `recording` | `fm`, `mfm` | Single or double density. An 8271 machine fails `mfm` with "needs a double-density controller". |
| `filing_system` | `dfs`, `adfs` | The filing system ROM that must be fitted to read it. Fails with "needs an ADFS ROM; this machine has none". |

Sides and track count are not declared; they are in the image format, which
the disc subsystem already reads.

### `requires` for a tape

No keys today. Whether a machine can take a tape at all is the machine's
property, not any tape's: a machine with no cassette interface (the Master
Compact, when it comes) has no deck, so there is nothing to insert into and
the tape listing is empty for it, as a machine with no disc controller has
no drives. The block is present and empty so that every manifest has the
same shape, and so that a key can be added when tapes start to differ in
what they need.


### The pointer descriptors

`pointers` is a list of descriptor objects saying where the software keeps
the position of its pointer, so the server can observe the guest's pointer
and drive the emulated mouse to where the host's is (the correspondence loop
of `docs/pointing-devices.md`). A ROM carries its own pair; an application
disc carries one entry for each program on it that keeps a position with its
own clamping. A disc may hold several programs with several mechanisms (the
Softball disc's menus turn the ball into cursor keys and keep no position at
all, while its Paintball keeps a clamped pair), and the server cannot tell
which program is running, since the BBC has no notion of a process, so it
tries every entry on every attempt, before its per-user discovery cache and
before searching memory, and validates each against the counts it emits
before the loop trusts it. A stale entry costs a moment and nothing more. A
known entry that stops following is kept and tried again the moment the loop
loses what it was tracking, so a program started later is found at once.

| Key | Values | Meaning |
|---|---|---|
| `program` | text | Which program on the image this entry belongs to, for the reader only: the server cannot know which program is running and uses the name for nothing. Omitted for a ROM, whose entry is its own. |
| `x`, `y` | `{ "address": "&0DA6", "width": 2 }` | The variable's address, as `&` hex, and its width in bytes (1 or 2, little-endian). |
| `address_space` | `main`, `shadow`, `sideways:<slot>` | Where the addresses are read; `main` when absent. |
| `gain` | a number | Units the variable moves per mouse count: 4 for the AMX ROM at its default `*SENSITIVITY 2`. |
| `units` | `graphics`, `pixels` | `graphics` is the BBC graphics space, 0 to 1279 by 0 to 1023, origin bottom left, and `ranges` is what the software clamps to. `pixels` is a grid of the software's own, mapped linearly onto the display by `ranges`. |
| `ranges` | `{ "x": [0, 1279], "y": [0, 1023] }` | For `graphics`, what the software clamps the variable to. For `pixels`, the variable's values at the display's left and right edges, then at its top and bottom edges, in that order; either pair may descend, so a grid whose origin is bottom left is `{ "x": [0, 635], "y": [507, 0] }` (Paintball's) and an ordinary top-left grid `{ "x": [0, 639], "y": [0, 255] }`. |
| `notes` | text | How the descriptor was established: the search, the ROM version, what was confirmed in the code. |

A curator establishes the values by running the server's search once with
the ROM or disc in use and confirming them against the code; the values are
curated data and are reviewed as such.

### What the machine already has

Two checks are the server's, not the sidecar's, because they rest on the
machine rather than the model. A ROM is not offered to a machine that
already has it: the same image fitted in any socket, matched by SHA-1,
gives "Already fitted."; and a ROM that `provides` something the machine
already has, today a filing system, gives "This machine already has a
DFS." So a Model B preset's BASIC II, a Master's BASIC IV, ADFS 1.50, DFS
2.24 and Terminal ROM never appear on the machine that fitted them, and a
second DFS is not offered beside a built-in one, while on a machine built
without BASIC or without a DFS the same ROMs are offered. The curator
writes nothing for this. An expert who wants to swap one DFS for another
on a machine that has one does so by path or the sideways option, as
today.

### The verdict

The listing (`list-library`, and `LibraryService.ListLibrary`) carries the
server's verdict on each item for the machine described, beside the
manifest's fields:

| Field | Meaning |
|---|---|
| `usable` | The machine can use the item as it stands. |
| `reason` | Why it cannot: the first requirement it fails, as a sentence; empty when usable. |
| `could_fit` | The item is unusable only for want of something the machine being built could still gain: an `extension`, a `coprocessor_family`, a disc controller or its `fdc_chip`, a `filing_system` or other required `rom`, a `mos`, or `econet`. False when usable. |

`could_fit` separates an item withheld by hardware from one ruled out by the
machine itself. A model left out of `models`, a ROM already fitted or a
filing system already present, and a lack of free sideways sockets are all
false, since gaining hardware does not change them. A client decides which
items to count as withheld from `could_fit` alone and shows `reason`; it
never parses the sentence.

### ROM sets

A ROM with `parts` is fitted as a whole or not at all. It needs as many
free sideways sockets as it has parts. Part 1 goes into the bank named for
the set and each later part into the nearest free bank, the one below for
preference and the one above otherwise, so a pair sits together where it
can and apart where it must. Adjacency is Beebium's preference, not a
demand of the ROMs: Acornsoft's Logo fitting guide lets its two ROMs sit in
either order, and ISO Pascal's halves find each other through the MOS.
Free is judged by socket, as [preset-schema.md](preset-schema.md) sets out,
and a set that runs out of banks is refused with "<title>, fitted from
sideways bank N, has no free sideways bank left for its part K." Fewer
free sockets fails with "Needs two free sideways sockets;
this machine has one." The same check applies to a single sideways ROM
on a machine with every ROM-capable socket taken: "Needs a free sideways
socket; this machine has none." Free sockets are the empty ROM-capable
ones in the topology at launch; a cartridge socket counts only when an
extension is placed there. On a default Master 128 only IC27 is free, so
a two-ROM set needs the LK18 or LK19 link set to make IC41 or IC37 a ROM
socket. `requires.socket`
is `sideways` for every part, and `requires.rom` elsewhere names the set
by its id. "Already fitted." holds when every part is present; a machine
with only one half is offered the whole set, since half a language is no
use. Fitting a set is the machine's business, in the configurator before
the machine starts, as fitting any ROM is.

### PALPROM ROMs

A PALPROM is a larger EPROM in one sideways socket, with a PAL that
watches the addresses the CPU reads in the ROM's window, &8000-&BFFF, and
switches which part of the EPROM the window shows. Computer Concepts,
Acornsoft, PRES, Watford Electronics and Beebug shipped software this way
(#335). The carrier occupies one socket and one bank number, as on the real
board, and `SidewaysService` reports it as a ROM, titled from the header in
its bank 0.

The `palprom` block is the PAL's equations as data. Nothing in Beebium
knows a scheme by name: the block is compiled when the ROM is fitted into a
table of what a read of each offset does, and every sidecar carries its own
block, so two ROMs on the same carrier repeat the same few lines. A notes
line names the carrier type for the reader ("CCI Inter-Word type carrier,
as BeebEm and MAME model it"); nothing resolves the name.

| Key | Meaning |
|---|---|
| `window` | `"16k"`: the whole window is the selected 16K bank. `"upper-8k"` (the Watford carriers): the lower 8K of the window is always the image's first 8K, and the upper 8K is the selected 8K bank, so bank 0's upper half shows the same bytes as the lower half. |
| `triggers` | A list of one or more triggers, tried in order; the first that matches acts, and a read that matches none leaves the bank as it is. |

A trigger:

| Key | Meaning |
|---|---|
| `mask` | The offset bits it tests, `&`-prefixed hex within &0000-&3FFF. Offsets are in the window (address - &8000), what the PAL's address lines see. |
| `match` | The value those bits must have; it may set no bit `mask` does not. |
| `bank` | The bank selected: a number below the image's bank count, or `"address-bits:N"`, the low N bits of the offset read (2^N no more than the bank count). |
| `when_bank` | Optional: the trigger acts only while this bank is selected. |

All switching is on reads; a write to the window does nothing. The switch
takes effect on the read that triggers it, and that read is served from
the bank it selects. The bank count is the image's size over the window's
bank size (16K, or 8K for `upper-8k`); an image must be two or more whole
banks and at most 128K. The bank register is 0 at power-on and Break leaves
it, because the PALs have no reset line; that is unverified against
hardware. The equations are reconstructed from behaviour (by Nigel Barnes
for MAME, followed by BeebEm's `PALRom.cpp`), not read from fuse maps.

A PALPROM is fitted by its library id, on `--sideways
slot=N:type=rom:image=<id>`, in a preset's `sideways_bank`, or from a
client's ROM picker. An image larger than 16K fitted by its path is
refused: "<name> is 32K; a PALPROM is fitted from the library, whose
sidecar says how it switches banks." A user with a PALPROM of their own
puts it in their own library's `roms/` with a sidecar carrying its block.

The Inter-Word block, a worked example: reads at &BFC0-&BFDF or &8060-&807F
select the lower 16K, and at &BFA0-&BFBF, &BFE0-&BFFF or &8040-&805F the
upper.

```json
"palprom": {
  "window": "16k",
  "triggers": [
    { "mask": "&3FE0", "match": "&0060", "bank": 0 },
    { "mask": "&3FE0", "match": "&3FC0", "bank": 0 },
    { "mask": "&3FE0", "match": "&0040", "bank": 1 },
    { "mask": "&3FE0", "match": "&3FA0", "bank": 1 },
    { "mask": "&3FE0", "match": "&3FE0", "bank": 1 }
  ]
}
```

The carriers BeebEm and MAME model, as blocks (mask &3FE0 unless stated).
The table is for the reader: each sidecar carries its own block, and a new
carrier is a new block in a sidecar, not a new row in Beebium. Not every
32K image is a PALPROM: the Beebug Master ROM 1.05, for one, is two
independent 16K ROMs for a pair of the Master's sockets, each with its own
header, paging through ROMSEL, and belongs in the library as a set, not on
a carrier.

| Carrier | Window | Size | Triggers |
|---|---|---|---|
| CCI Inter-Word type (Inter-Word, AMX Design) | 16k | 32K | &0060->0, &3FC0->0, &0040->1, &3FA0->1, &3FE0->1 |
| CCI Inter-Base | 16k | 64K | &3F80->0, &3FA0->1, &3FC0->2, &3FE0->3 |
| CCI SpellMaster type (SpellMaster, Mega ROM) | 16k | 128K | mask &3FFF, &3FE0->0; then, `when_bank` 0: &3FC0->1, &3FA0->2, &3F80->3, &3F60->4, &3F40->5, &3F20->6, &3F00->7 |
| Acornsoft View trilogy | 16k | 64K | mask &3FF8, &3FF8->`address-bits:2` |
| PRES Advanced BASIC Editor | 16k | 32K | mask &3FFC, &3FF8->1, &3FFC->0 |
| PRES Advanced BASIC Editor Plus | 16k | 32K | mask &3FFC, &3FF8->0, &3FFC->1 |
| Watford Quest (Quest Paint, ConQuest) | upper-8k | 32K | &0820->2, &11E0->1, &12C0->3, &1340->0 |
| Watford Wapping Editor | upper-8k | 64K | &1F00->0, &1F20->1, ... &1FE0->7 |
| Watford TED | upper-8k | 32K | &1F80->0, &1FA0->1, &1FC0->2, &1FE0->3 |
| Wordwise Plus II type (Wordwise Plus 2.04) | 16k | 32K | &3F80->0, &3FA0->1 |

## Examples

A MOS ROM, converted from `OsRomManifest`:

```json
{
  "schema": 1,
  "kind": "rom",
  "filename": "acorn-mos_1_20.rom",
  "sha1": "0d9bcaf6a393c9ce2359ed700ddb53c232c2c45d",
  "title": "Acorn MOS 1.20",
  "publisher": "Acorn",
  "version": "1.20",
  "date": "1983",
  "description": "The operating system of the production Model B. The MOS every Model B preset uses.",
  "source": "To be written during curation.",
  "licence": "Copyright Acorn Computers",
  "requires": { "socket": "mos" },
  "models": [
    "model-b", "model-b-romram", "model-b-atpl-sidewise",
    "model-b-watford-rom-ram", "model-b-integra-b"
  ]
}
```

A disc filing system, converted from `DfsRomManifest`:

```json
{
  "schema": 1,
  "kind": "rom",
  "filename": "acorn-dfs_2_26.rom",
  "sha1": "cf2ebc422a8d24ec6f1a0320520c38a0e704109a",
  "title": "Acorn DFS 2.26",
  "publisher": "Acorn",
  "version": "2.26",
  "description": "Acorn's disc filing system for the WD1770 controller. Runs on any machine with a 1770, from the Model B to the Master.",
  "source": "To be written during curation.",
  "licence": "Copyright Acorn Computers",
  "requires": { "socket": "sideways", "fdc_chip": "WD1770" },
  "provides": { "filing_system": "dfs" },
  "models": [
    "model-b", "model-b-romram", "model-b-atpl-sidewise",
    "model-b-watford-rom-ram", "model-b-integra-b",
    "model-b-plus", "model-b-plus-128k", "master-128"
  ],
  "notes": "WD1770 only; works across the machine range."
}
```

A floppy disc. The model list here is illustrative; curation decides it:

```json
{
  "schema": 1,
  "kind": "floppy-disc",
  "filename": "hybrid-music-5000-system-4.ssd",
  "sha1": "(the image's digest)",
  "title": "Hybrid Music 5000 System Disc 4",
  "publisher": "Hybrid Technology",
  "version": "4",
  "description": "The AMPLE Nucleus system disc for the Music 5000.",
  "keywords": ["AMPLE", "Music 5000", "Music 3000"],
  "source": "To be written during curation.",
  "licence": "Copyright Hybrid Technology",
  "requires": {
    "recording": "fm",
    "filing_system": "dfs",
    "extension": "hybrid-music-5000",
    "rom": "hybrid-ample_1_00"
  }
}
```

A tape:

```json
{
  "schema": 1,
  "kind": "tape",
  "filename": "acorn-welcome-cassette.uef",
  "sha1": "(the image's digest)",
  "title": "Acorn Welcome Cassette",
  "publisher": "Acorn",
  "date": "1982",
  "description": "The Welcome programs supplied with the Model B, as a tape.",
  "source": "To be written during curation.",
  "licence": "Copyright Acorn Computers",
  "requires": {}
}
```

## Where manifests live

| Kind | Payload and manifest | Installed |
|---|---|---|
| `rom` | `roms/` | `share/beebium/roms/` |
| `floppy-disc` | `discs/library/` | `share/beebium/discs/library/` |
| `tape` | `tapes/library/` | `share/beebium/tapes/library/` |
| any, from a plugin | `src/extensions/<plugin>/roms/`, `.../library/` | beside the plugin |
| any, a preset's own | `discs/preset-libraries/<preset id>/` | `library/` inside the preset's archive, then `library/` in each machine made from it |

A plugin's `manifest.json` already has a `roms` array naming the firmware
the plugin itself loads (the AES Executive). That is not the library: a
user does not pick firmware. A ROM a user chooses, a PHROM for a speech
plugin, is a library item with a sidecar, beside the plugin, merged into the
one listing. Note that a plugin manifest's `library` key already means the
plugin's shared library; the library directory is a directory, not a key,
so the two do not collide.

Images are committed plain beside their sidecars, so the source tree is a
library in the shipped form and an image opens in `oaknut-disc` as it is.
The build scripts under `packaging/discs/` regenerate the bundled images
from their originals reproducibly ([deployment.md](deployment.md#bundled-discs-and-machine-directories)).

## What CI checks

For every manifest: it parses; `schema` is 1; `kind` matches the directory;
`filename` is the stem plus a known extension for the kind and the file
exists; `sha1` matches the file; a ROM with `parts` carries neither flat
field, its part filenames are the stem, a dot and the part numbers 1, 2,
... in order with the kind's extension, each file exists and each hash
matches; every required field is present and
non-empty; `models` holds only known model ids and, for a ROM, is
non-empty; `requires`
holds only the keys allowed for the kind, with
allowed values, as does `provides`; no key outside the field table above
is present (a misspelt or retired key is a fault, not ignored); a ROM's
`palprom` block has a known `window`, a single image of two or more whole
banks of it up to 128K, and triggers whose offsets lie within &0000-&3FFF,
whose match sets no bit outside the mask, and whose banks the image has;
`source`
and `licence` name no private host or path. A disc or tape without a manifest is not checked and not reported:
the library is built out progressively, and a file that has no sidecar yet
is simply not in it. CI does print the count of files in each library
directory that have no sidecar, and the matrix of models against the ROMs
each is offered, so the remaining curation is visible without being a
failure. A ROM without a sidecar, in `roms/` or a plugin's `roms/`, is a
failure: the ROM set is described completely.

The checker is `tools/library/validate_sidecars.py`, standard library only,
reading the source tree (the images are committed plain, so it runs before
anything is built). CI's preflight job runs it. Run it locally while
curating; with `--review` it prints every sidecar as one Markdown table (id,
kind, title, models, requires, provides, date, licence) for reading by eye.

## Open questions

All settled on 2026-11-27, before the first sidecars are written; the
rulings are kept here as the record of why.

1. **`models` governs ROMs.** Settled. A ROM that loads may still be the
   wrong one, and only the curator knows which is right: some ANFS
   releases are for the Model B and B+ and others for the Master, and
   nothing in the version number says which; today you just have to know.
   `requires` still states the hardware need and supplies the reason, but
   a ROM is offered only on the models its manifest names. The cost is
   that a new model variant offers no ROMs until its sidecars are
   curated, which is the honest state; so that the gap is seen and not
   silent, CI prints a matrix of models against the ROMs each offers.
2. **A disc that needs a particular ROM or extension says so.** Settled:
   the common `requires.rom` and `requires.extension` keys, above, so the
   server can say "needs the Hybrid AMPLE 1.00 ROM" and a client may offer
   to fit it. A client hides the disc, as it hides every item the machine
   cannot use; it does not offer to fit the ROM. Combinations of parts
   that work together are the province of presets, which supply known
   compatible sets, so the library needs no dependency resolution.
3. **Items that belong together.** Settled: no sets. The Music 5000
   system disc and the two ROMs taken from it are used together, and nothing
   in the manifest says so; a preset that names all three is the existing way
   to say "these together", for the same reason as question 2.
4. **`date` for ROMs with a build date in the image.** Settled: `date` is
   optional and is never read out of the image. Nothing inspects an item's
   content to fill a field; if a curator wants the build date a ROM carries
   in the sidecar, copying it there is a deliberate act. Give it when a
   source gives it; never guess. The MOS 1.20 example says "1983" because
   that is the release year.
5. **Does the id need to be in the file?** Settled: no. It is the stem;
   CI enforces `filename` = stem + extension. Writing it twice invites the
   two to disagree.
6. **Vocabulary for `fdc_chip`.** Settled: chip names. The DFS manifest
   uses `8271` and `WD1770`, the registry's chip names; the CLI uses
   `acorn-8271` and `acorn-1770`, which are socket fittings. The chip name
   is right here, because the B+ family's built-in 1770 is not a fitting
   but is a WD1770.
7. **Several machines' worth of `description`.** Settled: one string for
   every model. If a disc needs a different sentence on a Master than on a
   Model B, that is a sign it should be two items or that the sentence
   belongs in `notes`.
8. **Files without a sidecar.** Settled: ignored for discs and tapes. The
   library is curated progressively; an image that has no manifest yet is
   not an item, not an error and not a warning. Everything that works by
   bare name or by path today keeps working, so nothing has to be
   described before the feature ships, and the curation can proceed at its
   own pace. Amended 2026-11-28 for ROMs: every shipped ROM has a sidecar,
   because a ROM set described in part is messy and the sidecar is also
   the ROM's record of provenance and licence. Whether a ROM is offered is
   decided per machine by the server, which drops what the machine already
   has; a static mark in the sidecar was tried twice the same day (an
   empty `models` list, then an `offered` flag) and rejected both times,
   because "pointless on the Master" is true only while the Master has a
   DFS built in, and a Master Compact or a user's own machine differs. CI
   fails on a ROM
   without a sidecar.
