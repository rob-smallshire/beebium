# The Library: Design

The consolidated design for #321, drawn from the discussion on that issue
and settled on 2026-11-27. The manifest schema it rests on is in
`docs/library-manifest.md`; this document is the feature around it: what the
library is, how the server lists and serves it, how each client surfaces
it, and what is in the first round. Nothing here is built yet.

## The problem

Beebium ships images a user wants to reach for: the Welcome discs, the
Welcome cassette, the Econet utilities, the Music 5000 system disc, the
L3FS discs, and thirty-odd ROM images including several versions of the
MOS, DFS, ADFS and ANFS. Today they sit in the server's share directory,
inside an application bundle on macOS, where a user has no business
looking and should not be expected to. Two of them (the L3FS and Music
5000 discs) are reachable only through a preset. The ROMs are reachable by
bare name, if you know the name, and nothing tells you which of several
versions is the one that works on the machine you are building: which ADFS
for a B+, which ANFS for a Master.

The shipped images must stay read-only, so that a user cannot corrupt the
only copy, and the set is curated, not exhaustive: there are other
resources for completeness.

## Vocabulary

The curated set is the **library**. Where "library" alone would be
ambiguous beside the clients' preset library, say "disc library", "tape
library" or "ROM library". The blank disc and tape templates are not in
the library and stay apart from it: a blank is something a disc is created
from; a library item is something that is inserted or fitted.

An item is **borrowed** when it is inserted from the library, as opposed to
a **file-backed** item the user opened by path.

## The model

**An item** is a payload file with a sidecar manifest beside it, `<id>.json`
next to `<id>.<ext>`, in a library directory under the server's share
directory, installed read-only. Kinds in the first round: `rom`,
`floppy-disc`, `tape`. Video discs follow when there is a player; PHROMs
when there is speech. The mechanism knows a kind only by its directory,
its manifest and whether its payload is writable. What "insert" or "fit"
means belongs to the owning subsystem: DiscService, CassetteService,
machine assembly for ROMs.

**The id is the file stem** and never changes once shipped. A corrected
image is a new item with a new id. A **bare name is a library reference**;
a **path is the user's own file**. This is already the rule for ROMs and
SCSI masters on the command line, and it extends to floppies and tapes
with no new syntax: `--disc0 acorn-welcome-disc_1_22`, `InsertDisc` with
that name, a saved machine carrying it.

**Presets create machines and do not borrow.** A preset that ships with a
disc names the disc file with its extension and carries it, so every
machine made from the preset gets its own fresh copy in its machine
directory, as the SCSI masters work. A preset's disc is therefore
file-backed, not borrowed, and never shares state with another machine
made from the same preset. Someone who wants to carry state across
sessions saves the machine and resumes from that; a preset is a starting
point, not a thing with state.

**The manifest speaks; the image does not.** Nothing is learned from an
image's contents. Title, version, requirements, the models it is offered
on, provenance and licence all come from the sidecar. The server
compares the manifest with the running or proposed machine and reports
whether the item is usable and, if not, why.

**A file without a sidecar is not an item.** It is ignored by the listing,
not an error and not a warning, so the library is built out progressively
one sidecar at a time while undescribed files stay where they are and keep
working by bare name or path. CI prints a count of undescribed files per
library directory so the remaining curation is visible without blocking.
ROMs are the exception: every ROM the server ships has a sidecar, since the
sidecar is also the ROM's record of title, hash, provenance and licence
and what lets the hard-coded ROM manifests retire. Whether a described
ROM is offered to a machine is the server's judgement from the machine's
contents, below, not a mark in the sidecar. CI fails on a ROM without a
sidecar.

**A language sold as two ROMs is one item.** Acornsoft's Logo and ISO
Pascal each fill two sideways sockets and are useless apart, so one
sidecar lists them as `parts` (`acornsoft-logo_1_0e.1.rom` and `.2.rom`
under `acornsoft-logo_1_0e.json`), the picker shows one row, and the
machine fits part 1 in the chosen bank and part 2 in the nearest free
bank, below for preference and above otherwise. Adjacency is a preference,
not a rule: nothing in the ROMs asks for it (Logo's fitting guide allows
either order, and ISO Pascal's halves find each other through the MOS), and
a rule that demanded the bank below left slot 0, and every slot above a
taken one, unable to offer a set (Rob, 2026-11-30). Two chained single-ROM
items would have made the user fit two things to get one.

**Writability is a property of the item, not the kind**, and the server
knows it without the manifest saying so. A floppy image and a plain UEF are
writable. A ROM, a CSW, a WAV, a UEF whose base frequency changes, and a
video disc are read-only. Writable items get a working copy and the two
actions below; read-only items are used in place and get nothing.

**No sets, no dependency resolution.** A disc that needs a ROM or an
extension says so and is hidden where they are missing; the client does not
offer to fit the ROM, and the manifest has no way to group items that go
together. Known-compatible combinations are the province of presets, which
is what presets are for. The library stays a flat list of things that
either work on this machine or are not shown.

## Usability: filtering, not grouping

The server decides. Its listing carries every item with a `usable` flag
and, when it is false, a reason in a sentence: "needs a double-density
controller", "needs an ADFS ROM; this machine has none", "needs the Hybrid
Music 5000 fitted", "needs Econet enabled". The CLI prints both, and a
saved machine opened on a host whose library lacks the item gets the same
sentence. The GUI clients simply drop the unusable items.

Unusable items are **hidden, not disabled**, so nobody asks how to enable
one. An empty result shows one greyed line, "No library discs for this
machine" or "No library tapes for this machine", as Recent shows "No Recent
Discs". There is no grouping by machine: the filter has already done that
work, and the list is flat, sorted by title, a dozen entries. If it ever
outgrows a menu it is promoted to a sheet then.

The two halves of the manifest that drive this are `requires`, in the
owning subsystem's vocabulary (recording format and filing system for a
disc; socket, controller chip and MOS for a ROM; extension, ROM and Econet
for anything), and `models`, a positive list of the models the item is
for. The list is the curator's judgement of where the item would be
useful, drawn from where it works, not a compatibility claim: ADFS 1.30
runs on a Master and is not listed for it, because the point of curation
is to present the useful choices and spare the confusing ones. The reason
for a model left out is therefore the neutral "Not offered on the BBC
Master 128." For discs and tapes `models` is an optional restriction
on top of `requires`, for the case where readable is not sensible. For ROMs
`models` is decisive: a ROM is offered only on the models its manifest
names, whatever `requires` says, because a ROM that loads may still be the
wrong one, as the Model B and Master ANFS releases show.

**The library offers what the machine lacks.** Two checks rest on the
machine rather than the model, so they are the server's and no sidecar
field carries them: a ROM already fitted anywhere, matched by SHA-1, is
not offered ("Already fitted."), and a ROM providing something the
machine already has, today a filing system, is not offered ("This
machine already has a DFS."). This is what makes DFS 2.45 noise on a
Master 128, which has DFS 2.24 built in, and welcome on a Master Compact,
which has none, with one sidecar listing both; and what hides a preset's
BASIC, ADFS and Terminal ROMs on the machine that fitted them while still
offering BASIC to a machine built without one. A static mark in the
sidecar (an empty `models` list, then an `offered` flag) was tried and
rejected on 2026-11-28 for exactly the Master Compact case. A new model
variant therefore offers no ROMs until its sidecars are curated, which is
the honest state; CI prints a matrix of models against the ROMs each
offers so the gap is seen. The details and the settled questions are in
`docs/library-manifest.md`.

## Borrowing a writable item: the working copy

Inserting a writable library item resolves to **this user's persistent
working copy**, created from the read-only master on first use, on the
model the SCSI masters established: the copy lives in the per-user Beebium
state directory, under `library/<kind>/`, is made writable, and persists
across eject, relaunch and reboot, so saved games on the Welcome Disc
survive. (A disc a preset names is copied into the machine's own
directory instead, see above; the library's copy is per user, not per
machine, because the same borrowed disc is expected in many machines.) The
master
is never opened for writing. A saved machine records the bare library name
and reopens on any host with that user's own copy there. The same library
id in both drives is refused, since both would be the one working copy;
nothing refuses the same file-backed image twice today, and that is left
alone. Library inserts are not added to Recent, which is for the user's
own files.

Two actions appear on the occupied row's chevron menu for a borrowed,
writable item and nowhere else:

- **Save a Copy...** flushes the working copy and writes it, as it now
  stands, to a path from a Save panel. The user gets a file of their own;
  the drive keeps the working copy. This is `CreateDisc`'s machinery
  pointed at the working copy instead of a blank template, with the same
  extension rule.
- **Restore Original** discards the working copy and reinserts a fresh
  copy of the master, after a confirmation that names the item.

A pristine file is therefore Restore Original, then Save a Copy. A
file-backed item gains nothing: the user owns that file and the Finder
duplicates it. A read-only borrowed item has nothing of the user's to save
or restore, so neither action appears; `copy-from-library` on the CLI
covers the rare person who wants a file of one.

## Floppy discs in the clients

On an empty drive the chevron menu becomes:

```
Browse...
Recent            >
New Blank Disc    >
Library           >
```

Under Library: one item per usable disc, titled from its manifest ("Acorn
Welcome Disc 1.22"), flat, sorted by title. Choosing one inserts it.
Nothing else lives in this menu.

The occupied row shows the manifest title with a small **Library** badge
where a file-backed disc shows its path, so a borrowed disc is
distinguishable from the user's own, and gains Save a Copy... and Restore
Original as above.

Filtering for discs rests on the recording format (an 8271 machine never
reads MFM), the filing system ROM that must be fitted (ADFS for a Master
Welcome Disc), and the common keys: the Music 5000 system disc requires the
`hybrid-music-5000` extension and the AMPLE ROM; the Econet utilities and
the L3FS discs require Econet; the ARM Evaluation System discs require
`acorn-aes-coprocessor`.

## Tapes in the clients

The disc model carries over to the cassette deck unchanged. The empty
deck's chevron menu gains Library beside Browse..., Recent and New Blank
Tape, with the same flat filtered list and the same empty line. The
occupied deck row shows the title with the Library badge.

Writability decides the rest. A plain UEF is writable and gets the working
copy, Save a Copy... and Restore Original. A CSW, a WAV or a UEF whose base
frequency changes is read-only: the server inserts the master directly, as
it already treats those formats as read-only, and the row shows nothing
extra.

A tape manifest's `requires` has no keys. Whether a machine can take a tape
at all is the machine's property, not any tape's: a machine with no
cassette interface (the Master Compact, when it is modelled) has no deck,
so the tape listing is empty for it, as a machine with no disc controller
has no drives. The earlier statement on the issue that every machine has
the cassette interface was wrong for that reason.

## ROMs in the clients

ROMs are in the first round because the metadata answers the questions the
documentation makes hard: on a B+, the library offers only the ADFS known
to work there.

ROMs do not surface on a chevron menu, since a ROM is fitted when a machine
is made and a running machine's hardware never changes. They surface as
**pickers over the filtered listing**:

- The New Machine configurator's **MOS field** gains a picker beside
  Browse... and Use Default. On a Model B it shows MOS 1.20 and 2.00, on a
  Master 3.20 and 3.50. It never shows a sideways ROM.
- Each **sideways slot field** in the configurator gains the same picker,
  showing the sideways ROMs known good on the model being built, never a
  MOS or a PHROM.
- The **Memory sidebar** of a stopped machine offers the picker on an
  unoccupied slot, which answers #77 within the no-hot-swap rule.

The `socket` key (`mos`, `sideways`, `phrom`, `cartridge`) decides which
picker offers an item. The two existing ROM manifests fold into the
sidecars: `OsRomManifest` becomes the MOS entries' `sha1` and `title`;
`DfsRomManifest` becomes the DFS entries' `fdc_chip`.

## The server

**LibraryService** with one RPC, `ListLibrary`, filtered by kind, returning
for each item its manifest fields plus `usable`, `reason` and `writable`,
evaluated against the running machine. The clients build every Library
menu and picker from it and know no formats and no file names. For the
configurator, which has no running machine yet, the listing is evaluated
against the proposed model; the shape of that call is for the core brief
to settle (a model id on the request is the obvious form).

**Insert and fit by bare name.** `InsertDisc`, `InsertTape`, `--disc0`,
`--tape`, the MOS and sideways options and saved machines all accept a
library id where they accept a path today. The server resolves a writable
item to the working copy and a read-only one to the master. A preset
names its disc file with its extension and carries it, as above.

**Save a Copy and Restore Original** need a way to copy the working copy
out and a way to reset it. The first is `CreateDisc` and `CreateTape`
generalised to take the drive or deck as the source; the second is a
small new RPC. Exact names are the core brief's.

**CLI**: `list-library [kind]` in the three output formats, showing title,
id, usable, reason and writable; `copy-from-library <id> <dest>` for every
kind, which is where a ROM file or a read-only tape comes out for a user
who wants one.

**Plugins contribute items.** A plugin already ships the firmware it loads
itself in `roms/`; that is not the library, since a user does not pick
firmware. A plugin may also ship library items beside it (the speech plugin
its PHROMs, a coprocessor plugin its language discs), and the server merges
them into the one listing.

**Where things live** is in the schema document: `roms/`, `discs/library/`
(renamed from `discs/bundled/`), `tapes/library/`, and the plugin
directories, and `discs/preset-libraries/<preset id>/` for a preset's own.
Images are committed plain beside their sidecars (the `.tar.xz` masters
were retired on 2026-11-29: they saved little over git's own compression
and made the presets awkward to work with by hand); the build copies each
image that has a sidecar into the library directory beside the server, and
that directory is installed. The L3FS image is a SCSI hard disc, not a
floppy, and waits for a hard-disc kind.

**Protocol.** New service and new fields, so the fingerprint changes and
this is a minor-release item. #319 (remove `InstallDiscController`) rode
the same bump, before 0.24.0.

## CI

For every manifest: it parses, `schema` is 1, `kind` matches its
directory, `filename` is the stem plus a known extension and the file
exists, `sha1` matches, required fields are present, `models` holds only
known model ids and is non-empty for a ROM, `requires` holds only the keys
and values allowed for the kind, and `source` and `licence` name no
private host or path. A payload without a manifest is not checked and not
a failure; its count is printed. A ROM without a manifest is a failure.
The model-against-ROM matrix is printed so an empty column is seen.

The checker is `tools/library/validate_sidecars.py`; with `--review` it
renders the sidecars as one review table for the curator, so thirty JSON
files can be checked by eye in one page.

## Curation

Curation is the point of the feature and is done by hand, deliberately:
nothing is read out of an image to fill a field, and `date` in particular
is copied in by a person when a source gives it. The first curated set,
to be agreed as the sidecars are written: the Welcome discs for the Model
B, B+ and Master 128, the Welcome cassette, the Econet utilities, and the
discs and ROMs already shipped (L3FS, Music 5000, the thirty-odd ROMs).
Complete coverage is somebody else's job.

## A preset's own library

A preset is already Beebium's unit for distributing a software system: a
machine and the discs it carries, copied into the machine's directory at
creation. A system that comes on six discs, though, can start with only two
of them in the drives, and the other four were unreachable once the machine
ran. The answer is not to let a preset edit the built-in library but to let
it carry a library of its own.

**The preset carries a `library/` directory** in exactly the built-in
library's form: `<id>.ssd` beside `<id>.json`, the same sidecar schema, the
same kinds, checked by the same validator. The server treats it as a second
library root for machines made from that preset. A preset author curates
sidecars as the built-in library's curator does; nothing new to learn.

**The machine borrows only from its own library.** At creation the preset's
library masters and sidecars are copied into the machine's directory, under
`library/`, beside the discs the preset mounts. Inserting one makes a
per-machine working copy in `library/working-copies/`, so Save a Copy... and
Restore Original work unchanged, a saved machine
is self-contained, and two machines made from one preset never share state.
The per-user working copy remains the built-in library's rule, where the same
disc is expected in many machines; a preset's disc belongs to one system.
This replaces "presets never borrow": the discs a preset mounts at launch may
now be named by their bare id from the preset's own library, so disc 1 in
drive 0 is the same item the Library menu shows, badge and all.

**A preset item shadows a built-in item of the same id**, with a one-line
notice at load, as a per-user ROM takes the place of a system ROM of the same
name. Built-in ids carry versions, so a clash is rare and deliberate.

**The preset may hide the built-in library, one kind at a time.** A focused
environment wants nothing else offered: a B+ with a 32016 coprocessor whose
preset carries the Panos discs and no 6502 software, a Z80 preset carrying
CP/M discs only, even though every disc in the built-in library is notionally
compatible with the machine. The preset says

```json
"library": { "hide_builtin": ["floppy-disc", "tape"] }
```

and machines made from it see only the preset's items of those kinds. Hiding
is a matter of listings: a hidden built-in item can still be named by id. The
preset's own items always show. Hiding `rom` also hides the built-in ROMs
from the configurator pickers when a draft starts from that preset. The
default hides nothing: a preset that carries a library and says nothing
supplements the built-in one.

**Presentation.** A Library menu lists the machine's own items first, a
separator, then the built-in items; no section headers. `LibraryItem` gains
an `origin` (`builtin` or `preset`) and the jsonl row an `origin` column; the
clients sort on it and otherwise change nothing. The Storage sidebar's
Library badge covers both. `create-preset` from a running machine bundles
the machine's library into the archive, so a saved environment can be handed
on as a preset.

A multi-disc title in the built-in library has the same reachability problem
with no preset involved; a `collection` key grouping items into a submenu
would address it and is deferred until a title needs it.

## Scope and sequencing

First round: floppy discs, tapes and ROMs (MOS and sideways), the schema,
LibraryService and the CLI, the chevron Library menus and the badge on
macOS and Linux, the configurator and Memory sidebar pickers, CI, and the
review script. Subsumes #297 (a ROM listing) and answers #77 (fit a ROM in
an empty slot of a stopped machine). PHROMs and video discs when their
subsystems exist.

Order of work: the schema is settled and the sidecars can be written now;
core builds the listing and bare-name resolution behind it; the clients
follow the listing. Shipped in the next minor release with #319.

## Decisions, in one place

| Question | Ruling |
|---|---|
| Name | Library; disc/tape/ROM library where ambiguous; blanks apart |
| Organisation | Flat, sorted by title; filtered by the server, hidden not disabled |
| Who decides usability | The server, with a reason sentence |
| Insert | Persistent per-user working copy for writable items; master in place for read-only |
| Actions | Save a Copy... and Restore Original, on the occupied row, borrowed writable items only |
| Recent | Library inserts are not added |
| ROMs | In the first round; `models` governs which are offered; pickers in the configurator and Memory sidebar |
| Missing ROM or extension | Hide; no offer to fit; presets carry combinations |
| Sets | None |
| Dates | Optional, from a source, never read from the image |
| Id | The file stem; not repeated in the manifest |
| `fdc_chip` vocabulary | Chip names, `8271` and `WD1770` |
| Description | One per item; two sentences means two items or `notes` |
| Files without a sidecar | Discs and tapes: ignored, built out progressively. ROMs: every shipped ROM has one |
| A ROM the machine already has | Not offered: same SHA-1 fitted, or the same filing system provided. The server's check, not a sidecar field |
| A ROM delivered as several sideways ROMs | One item, one sidecar with `parts`; files `<id>.1.rom`, `<id>.2.rom`; fitted whole, part 1 in the chosen bank and each later part in the nearest free bank, below first; adjacency preferred, never required |
| Any-of requirements | Not expressible; a new key names what is really needed |
| Presets | Create machines; may carry a `library/` of their own, copied into the machine's directory, borrowed per machine; borrow nothing from the built-in library |
| A preset hiding the built-in library | Per kind, `library.hide_builtin`; the preset's own items always show; default hides nothing |
| Library menu sections | The preset's items, a separator, the built-in items; `origin` on the wire |
| Release | Minor, with #319 |
