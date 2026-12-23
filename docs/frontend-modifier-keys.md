# Handling modifier keys in a Beebium front-end

This document captures how to correctly translate host keyboard input -- and
in particular the modifier keys SHIFT and CTRL -- into BBC key events, so that
each new platform front-end does not have to rediscover the same failure modes.
Every rule here was learned by fixing a real "stuck SHIFT" bug.

The macOS front-end is the reference implementation. The hard-won rules are
platform-independent; the AppKit specifics are called out separately.

The overriding goal: **the emulated keyboard must never be left with a key or
modifier stuck down.** A missing key press is a minor annoyance the user fixes
by pressing again; a stuck modifier corrupts everything they type next and looks
like the emulator is broken.


## 1. The model: derive BBC SHIFT/CTRL, do not pass them through

A front-end does **not** forward the host SHIFT key straight to a BBC SHIFT key.
The BBC SHIFT/CTRL state is *derived* from the whole set of currently-held host
keys, because host and BBC keyboard layouts differ:

- A host key resolves, via the server's key mappings, to a BBC key. That BBC key
  may itself be a *shifted face* -- e.g. on a US host `'` maps to the BBC `7`
  key's shifted face, so producing `'` requires BBC SHIFT even though the user
  did not hold host SHIFT.
- Conversely, a host `Shift+;` producing `:` may map to an *unshifted* BBC key,
  so BBC SHIFT must be *released* even though the user is holding host SHIFT.

So the front-end must:

1. **Resolve each host key at press time** to a BBC key, and capture immutable
   *facts* about that press:
   - `needsSyntheticShift` -- BBC SHIFT must be held while this key is down,
     regardless of physical SHIFT.
   - `forbidsShift` -- BBC SHIFT must be released while this key is down,
     regardless of physical SHIFT.
   - the same pair for CTRL.
   These are decided **once, at the moment of press, and frozen** for the
   lifetime of that press. Freezing them is what makes the model resilient to
   the user releasing physical SHIFT while a character key is still held.

2. **Track the set of held keys**, keyed by their physical identity (host
   keyCode / scancode), each carrying its captured facts.

3. **Derive the desired BBC SHIFT/CTRL** from that set, with this precedence
   (per modifier):
   1. any held key `forbids` the modifier -> modifier **off**;
   2. else any held key `needsSynthetic` -> modifier **on**;
   3. else the modifier follows the *physical* state (the user directly holding
      the mapped SHIFT/CTRL key).

4. **Send synthetic BBC SHIFT/CTRL down/up** to reconcile the derived state with
   what was last sent.

In the reference implementation these live in `BBCModifierState.desiredShift /
desiredCtrl` (pure functions over the held-key facts) and `KeyboardClient`
(which owns the held-key set and emits the synthetic modifier transitions).


## 2. Platform-independent rules

**R1 -- Track held keys as a set keyed by physical identity; derive, never
toggle.** The modifier state is a *function of the held set*, recomputed on
every change. Do not maintain a "SHIFT is down" boolean you flip on each event;
that desynchronises the moment any single event is missed or duplicated.

**R2 -- Decide each key's down/up from the event's absolute state, not by
toggling your own.** An event carries the current state; use it. Absolute
decisions are self-correcting: a spurious or missed event does not accumulate
error. (The server also de-dups -- see R8 -- but do not rely on that to paper
over a wrong set.)

**R3 -- Modifier identity is per-physical-key (left vs right).** Never decide a
specific SHIFT key's up/down from a coalesced "SHIFT is down somewhere" flag.
If the user holds both SHIFTs and releases one, the coalesced flag stays set, so
the released side is misread as still-down and its release is lost -> stuck.
Use the physical left/right identity of the key that changed. The same applies
to CTRL, Option/ALT and Command.

**R4 -- Release everything on focus loss.** When the machine view (or the app)
loses input focus, the OS delivers the pending key-*up* to whoever gains focus,
not to you. Any key or modifier held at that instant would stay down forever.
So on focus loss, release **all** held keys and modifiers on the emulated
matrix, and reset your local tracking. This is the single most important rule:
it is the classic mid-game "stuck SHIFT after Cmd-Tab / a notification / an
alert", and it needs no Copy/Paste or special feature to trigger.

Do the release **synchronously**, in the focus-loss callback itself. Posting it
to a queue, a later run-loop turn, or an async task puts it behind the events
that accompany focus loss -- which is precisely the race this rule exists to
win. If a concurrency checker objects to the callback touching UI-thread state,
assert the isolation you already have rather than introduce a hop: on macOS,
`MainActor.assumeIsolated` inside an observer that already asked for the main
queue, never `Task { @MainActor in ... }`.

**R5 -- When a host interaction takes over input, release everything; do not
selectively suppress.** Front-ends legitimately withhold some keys from the
emulator -- a menu shortcut, a drag-to-select gesture, an overlay. The trap is
suppressing a modifier's *down* but not its *up* (or vice versa), which strands
it. Depending on the order the user releases keys -- which you cannot control --
either edge can be the one you swallow. The safe rule is all-or-nothing: the
moment a host interaction takes ownership, release every emulated key; let the
user re-press afterwards. (A host-only modifier such as Command, which has no
BBC equivalent, is a clean signal that "this is a host action, not machine
input".)

**R6 -- On regaining focus, resync tracking but do not fabricate presses.**
Reconcile your local tracking to the real current modifier state, but do not
synthesise `down` events for keys the user "might still be holding". Require a
fresh press. A missing key is recoverable; a fabricated stuck key is not. Prefer
the release-and-repress direction every time.

Not every input takeover trips a focus-loss callback (R4). A system overlay --
the macOS Cmd-Shift-4 screenshot tool is the example -- can grab the keyboard
without the window ever resigning key, so the modifier up is delivered to the
overlay and no release fires. The first event you see after input returns -- the
next modifier change or key press, each carrying the host's current modifier
state -- is your first chance to notice. On it, reconcile the modifiers you hold
against that state and release any the host no longer reports down. This is the
same reconcile-not-fabricate direction, applied to a takeover you were never
told about.

**R7 -- Ignore host auto-repeat.** The MOS runs its own key auto-repeat. Forward
only genuine down/up transitions; drop repeat events.

**R8 -- Guard key-up dispatch by your held-set.** Only send an `up` for a key
you actually recorded as `down`. An up for a key that is not held becomes a
no-op. This keeps an accidental unbalanced up (e.g. left over from a suppression
path) from disturbing the emulated matrix.

**R10 -- One held-key set, for every way keys can be pressed.** A front-end
usually grows more than one input path: the physical keyboard, an on-screen or
Touch Bar keyboard, a macro or scripting hook. Route them all through the same
held-key set and the same send queue, keyed by a physical identity broad enough
to tell them apart (the host key code for one, the BBC key name for another).
A path that sends straight to the wire is invisible to R4 and R8 -- releasing
everything will not release its keys, and its own down and up can reach the
machine out of order. Note that a key without a matrix position, such as BREAK,
needs its own release message; releasing it as if it were a matrix key leaves
it asserted.

**R9 -- CTRL is not a character-generating modifier; never resolve a key
through it.** SHIFT and ALT select *which character* a key produces -- `Shift+3`
is how a UK host types `£` -- so resolving those from the host's
modifier-applied character is correct. CTRL is different: a host reports
`Ctrl+M` as `"\r"`, which names a control code rather than the key that was
pressed, and the BBC performs that same folding itself in hardware and the MOS.
Resolving on it applies CTRL twice and presses a *different physical key*
(`Ctrl+M` -> RETURN, `Ctrl+I` -> TAB, `Ctrl+H` -> backspace, `Ctrl+[` ->
ESCAPE).

The character usually comes out the same either way, which is why this hides
easily -- but guest software that scans the keyboard matrix sees the wrong key.
Commstar's viewdata mode is a real example: it takes character 13, then calls
OSBYTE 122 to ask which key is held, and substitutes the viewdata `#` only for
RETURN. With CTRL mis-resolved, `Ctrl+M` became indistinguishable from RETURN
and no AT command could be typed.

So: resolve the base key from the *unmodified* character (or the physical key
code) whenever CTRL is held, and let CTRL reach the BBC independently. It
follows that a character-mapped key must never *forbid* CTRL either -- unlike
SHIFT, which legitimately suppresses a physically-held modifier when the
resolved character is the unshifted face.

**R11 -- A modifier pressed into a host-shortcut chord is not machine input.**
The platform has a shortcut modifier with no BBC equivalent -- Command on macOS,
Super/Meta elsewhere. A SHIFT or CTRL that goes *down* while that modifier is
already held is part of a host chord (the screenshot tool, a menu shortcut), not
something the user is typing at the Beeb, so do not send it. This matters
because the chord often hands input to a system overlay that never trips a
focus-loss callback, so the modifier's *up* is delivered elsewhere and the BBC
modifier would stick (R4 cannot save it; R6's resync then has to). Suppress only
a *fresh* down under the shortcut modifier: a modifier already down when the
shortcut modifier arrives keeps its state and gets its own up as usual, and the
suppressed down's later up is harmless -- the held-set guard (R8) drops it. This
is R5 (a host interaction owns this input) narrowed to the one edge a chord
actually produces.

**R12 -- The application's own chords carry the host's shortcut modifier; none
is a bare key, none is on SHIFT or CTRL alone.** The BBC Micro has SHIFT and
CTRL and nothing else, so every key, and every SHIFT, CTRL or SHIFT+CTRL chord,
may be the machine's: `Ctrl+F1` to `Ctrl+F10` select the soft-key ranges,
`Ctrl+Break` resets without booting, `F11` is Copy in the Logical mapping. An
application shortcut on any of them shadows a key the user has every right to
expect (#373 was Full Screen on F11). Put application chords on the modifiers
the Beeb lacks: Command on macOS; on Linux, Meta or Alt, each action answering
to a Meta form and a Ctrl+Alt form because desktops take Meta chords
unpredictably; on Windows, Win and Alt, remembering that Ctrl+Alt is AltGr on
most European layouts and cannot play the Linux role. Keep the chords in one
declarative table with the invariant asserted, so the rule cannot erode one
menu item at a time.

**R13 -- Know, as sourced data, which chords the host desktop reserves, and
check the table against them and against the mapping files.** A desktop
environment takes chords before any application sees them, and a Wayland
compositor cannot be told otherwise except by inhibition (R14); which chords
differs by desktop and version (Plasma takes `Ctrl+F1` to `F4` for its virtual
desktops and `Ctrl+F12`, Ctrl-Break, for Show Desktop; GNOME takes Meta with a
digit; Xfce takes `Ctrl+F1` to `F12` for workspaces and `Alt+F11` for its own
full screen, which is Logical's Shift Lock). Keep a table per desktop family of
the chords its shipped defaults bind, each entry carrying its source (package,
version, file or setting), read from the packages rather than recalled, and
leave out what cannot be sourced. Three checks run as tests: no application
form is on a key a shipped mapping binds with the host's shortcut modifier
(the mapping then owns the whole key); every application action keeps at least
one form no family reserves; and, as a report rather than a failure, the chords
each family takes from the machine, so that what a Beeb user loses on each
desktop is a table in the test output and not a surprise in a bug report. The
only failure in the third is a family that takes every Break chord. At
start-up, say once which of the active mapping's chords the current desktop
takes and what it does with them, so a report arrives with its explanation.
Never discover the user's live bindings at runtime: formats differ, Wayland
offers no API, and both forms of every action are bound regardless, so a
wrong table entry costs only which form a menu shows. The Linux client's
`WindowShortcuts`, `HostDesktop` and `test_shortcut_consistency` are this
rule as built (#376).

**R14 -- Where the platform offers it, inhibit the desktop's shortcuts while
the display has keyboard focus, and only while neither Alt nor Meta is down.**
Wayland's `keyboard-shortcuts-inhibit` protocol, which KWin, Mutter and most
wlroots compositors implement and labwc does not, routes every key to one
surface while it has focus: the way a virtual machine viewer gets `Ctrl+F1`
past the desktop. Request it for the emulator display when it gains keyboard
focus with a live machine and release it when focus leaves, the window
deactivates, the machine disconnects or the window closes; the home window,
dialogs and the sidebar never inhibit. Because the BBC Micro has neither Alt
nor Meta, the window never needs a chord with either: release the inhibitor
the moment Alt or Meta goes down and request it again once both are up, so
`Alt+Tab` and the desktop's Meta chords work as they always did and only the
bare, SHIFT, CTRL and SHIFT+CTRL chords, the machine's, stay inhibited. No
control for it; it follows focus. (#377.)


## 3. The server contract

- You send key **down/up by matrix position** (or internal key number). BBC
  SHIFT and CTRL are ordinary matrix cells -- SHIFT at (row 0, col 0), CTRL at
  (row 0, col 1) -- but you send them **synthetically**, as the *derived* state
  from section 1, not as a passthrough of host SHIFT/CTRL.
- The server **de-dups**: a `down` for an already-down key, or an `up` for a
  key that is not down, is ignored. Lean on this for robustness (R2, R8), but it
  cannot rescue a genuinely wrong held-set.
- **Order matters on the wire.** Serialise sends so the machine sees modifier
  and key transitions in generation order; a keyDown whose synthetic SHIFT is
  computed after a following keyUp has already run its bookkeeping will drop the
  modifier. (The reference client chains each send behind the previous one.)
- **Boot-time SHIFT/CTRL is the ROM's job, not yours.** SHIFT-Break auto-boot,
  CTRL-Break, and the keyboard startup links are decided by OS 1.20 from the key
  state you deliver at reset. You only have to deliver *correct* key state; the
  ROM applies `boot = (SHIFT AND NOT CTRL) XOR autoboot-link` (which is why
  CTRL-Break is "reset without booting"). See `clients/beebium-python-client/
  tests/test_autoboot.py` for the full, verified behaviour.


## 4. macOS (AppKit) specifics

- **Events.** Regular keys arrive via `keyDown(with:)` / `keyUp(with:)`.
  Modifier keys arrive via `flagsChanged(with:)`, whose `event.keyCode`
  identifies *which* physical modifier changed.
- **Left vs right (R3).** `NSEvent.ModifierFlags` (`.shift`, `.control`, ...) is
  coalesced and cannot tell left from right. Read the **device-dependent bits**
  from `event.modifierFlags.rawValue` instead:

  | key | left mask | right mask |
  |-----|-----------|------------|
  | Shift   | `0x0002` | `0x0004` |
  | Control | `0x0001` | `0x2000` |
  | Option  | `0x0020` | `0x0040` |
  | Command | `0x0008` | `0x0010` |

  Decide "is *this* keyCode down" from its own bit; fall back to the coalesced
  flag only when neither device bit is present (some synthetic events). See
  `KeyboardMTKView.modifierKeyIsDown(keyCode:rawFlags:)`.
- **Command combinations** are returned to the menu system via
  `performKeyEquivalent(with:)`; `keyDown` early-returns while Command is held.
  A modifier change under Command is handled in `flagsChanged`:
  `KeyboardMTKView.shouldForwardModifierDown(keyCode:commandHeld:)` withholds a
  SHIFT/CTRL/Option *down* while Command is held (R11), so Cmd-Shift-4 never
  presses BBC SHIFT in the first place.
- **Focus (R4).** Observe `NSWindow.didResignKeyNotification` -> release all
  keys (`KeyboardMTKView.releaseHeldKeysOnFocusLoss()`, which calls
  `KeyboardClient.releaseAllKeys()`); observe `didBecomeKeyNotification` ->
  reset modifier tracking. There is *no* `onDisappear`/lifecycle callback you
  can rely on for a `WindowGroup` window, so use these notifications. Both
  observers take `queue: .main` and run their body synchronously, the resign
  one through `MainActor.assumeIsolated`; `FocusLossKeyReleaseTests` fails if
  the release is deferred instead.
- **Silent takeover resync (R6).** The screenshot overlay takes input without
  the window resigning key, so R4 does not fire. `keyDown(with:)` and
  `flagsChanged(with:)` therefore call `KeyboardClient.resyncHeldModifiers`
  first, passing `KeyboardMTKView.modifierKeyIsDown` over the event's
  `modifierFlags.rawValue`: the held host modifiers the host no longer reports
  down are released. The raw-bit decoding stays with the NSEvent; the held-set
  reconciliation stays in the client.
- **Selection / host takeover (R5).** When a Cmd-drag selection begins, release
  all held keys before it starts swallowing qualifier `flagsChanged`.
- **Caps Lock** is a toggle, not a held key -- handle it via its own
  (rate-limited) sync path, never as a normal down/up.
- **Auto-repeat (R7):** drop events where `event.isARepeat`.
- **Touch Bar (R10).** The Touch Bar pictures BBC keys, so it names them
  directly (`KeyboardClient.touchBarKeyDown(bbcKeyName:ikNumber:)`) instead of
  resolving a host key code through the active mapping. It shares the one
  held-key set, keyed by `PressedKeyID.touchBar(name)` against the physical
  keyboard's `.host(keyCode)`, so R4 and R8 cover it too. BREAK is identified
  by name and released with `breakUp`, not a matrix `KeyUp`.

Reference files: `KeyboardMTKView.swift` (event handling, `modifierKeyIsDown`,
focus/selection release), `KeyboardClient.swift` (held-key set, `releaseAllKeys`,
serialised send, synthetic modifiers), `BBCModifierState.swift` (the pure derive
functions).


## 5. Checklist for a new front-end

- [ ] Resolve each host key to a BBC key at press time and freeze its
      shift/ctrl facts (R1, section 1).
- [ ] Maintain a held-key set keyed by physical identity; derive BBC SHIFT/CTRL
      from it (R1).
- [ ] Decide each modifier's down/up from the event's absolute, per-physical-key
      state -- never a coalesced flag, never a toggled boolean (R2, R3).
- [ ] Release *all* held keys on focus loss; reset tracking; require re-press on
      return (R4, R6).
- [ ] Release all held keys when a host interaction (shortcut, selection,
      overlay) takes over input -- do not selectively suppress edges (R5).
- [ ] Drop auto-repeat (R7); guard ups by the held-set (R8); serialise sends in
      generation order (section 3).
- [ ] Route every input path -- physical keyboard, on-screen keys, scripting --
      through that one held-key set, and give a non-matrix key such as BREAK
      its own release message (R10).
- [ ] Resolve by the unmodified character (or key code) while CTRL is held, and
      never let a character suppress CTRL (R9).
- [ ] Treat Caps Lock as a toggle with its own sync, not a key.
- [ ] Deliver correct key state at reset and let the ROM decide booting
      (section 3); do not special-case SHIFT/CTRL-Break in the front-end.
- [ ] Put every application chord on a modifier the Beeb lacks, in one table
      with the invariant asserted: no bare key, nothing on SHIFT or CTRL alone
      (R12).
- [ ] Keep a sourced table of the chords each host desktop reserves; test the
      shortcut table against it and against the mapping files; report what each
      desktop takes from the machine, at test time and once at start-up (R13).
- [ ] Inhibit the desktop's shortcuts while the display has focus where the
      platform allows, suspended while Alt or Meta is down (R14).


## 6. Testing

Make the decisions *pure* so they can be unit-tested exhaustively, and cover the
integration behaviours manually or with the emulator in the loop:

- **Pure, unit-tested:** the per-key modifier-down decision
  (`ModifierKeyStateTests` over `modifierKeyIsDown`, including "release one SHIFT
  while the other is held"), and the derive functions
  (`BBCModifierStateTests` over `desiredShift`/`desiredCtrl`).
- **Integration / manual:** hold SHIFT in a game and Cmd-Tab away and back
  (focus-loss release); hold both SHIFT keys and release one, then the other;
  hold SHIFT, start and end a Cmd-drag selection.


## See also

- `docs/keyboard.md` -- the keyboard matrix and input handling in the core.
- `clients/beebium-python-client/tests/test_autoboot.py` -- the verified OS 1.20
  SHIFT/CTRL/link behaviour at reset (SHIFT-Break, CTRL-Break, the auto-boot
  link, and why CTRL suppresses the SHIFT auto-boot).
