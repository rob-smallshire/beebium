# Keyboard mapping conformance corpus

The shared test corpus of `docs/keyboard-mapping-files.md` (section 6). It is
client-neutral: every Beebium client's tests load these files and must resolve
them identically. Nothing here names a Linux evdev code or any other native
code, except where a case exercises a platform entry (section 3.4).

| File | What it is |
|------|------------|
| `rules.json` | Every resolution rule of section 4, the key-name rules of 3.3, the platform entries of 3.4 and the conditional entries of 3.5, as mappings plus host events with the expected BBC key, SHIFT, CTRL, Break, or "ignored". It carries the slice of the server's key catalogue its cases use, a Model B's (`catalogue`), and under `catalogues` other machines' catalogues as that slice plus the rows they add (`master-128`: the keypad); a case that names one in its `catalogue` field resolves under it (3.6). |
| `Arcadians.json`, `Boffin.json`, `Planetoid.json`, `Snapper.json`, `Thrust.json` | The built-in game mappings in version 2, converted from the macOS client's version 1 files (`clients/macos/Beebium/Beebium/Resources/KeyboardMappings/`) by the rules of section 7, with their present ids. |
| `Logical.json` | The Logical built-in (id `...0001`): the mapping every client treats as the default and active one, with character mapping and Caps Lock synchronisation on. The physical entries cover the keys whose position matters (cursor keys, function keys, Escape, Shift, Ctrl, Delete, Copy on F11, Break on Alt+F12 on macOS and Windows and on plain F12 on Linux, and the host's numeric keypad on the Master 128's keypad keys, which a machine without them passes over, 3.6); everything else comes through character mapping so any host layout types correctly. |
| `macos-keycodes.json` | macOS virtual key codes (`NSEvent.keyCode`) to W3C `code` values, the table section 7's conversion uses. Keys with no `code` value (the Fn key, Touch Bar keys) are absent on purpose: they stay platform entries. |
