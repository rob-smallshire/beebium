# Beebium for Windows

The native Windows client: WinUI 3 in C#, on Windows 10 version 1809 or later,
x64 and Arm64. It is one of the clients built to `docs/client-specification.md`;
its design is `docs/discussion/windows-client-architecture.md`.

Its home window starts a machine from a preset with a click on its card, opens a
saved one, and lists those running on this computer and the network. New
Machine... opens a window to choose a preset and change it before it starts. A machine's window shows its screen, plays its sound, sends it the
keyboard, and follows its server through stops, restarts and lost connections.
A machine can be saved, renamed and moved while it runs, and the status bar
shows its LEDs. The link in the status bar of a machine the client started says
whether closing the window shuts the machine down; click it to leave the machine
running instead.

A sidebar has eight modes: Storage (the cassette deck, the floppy drives and the
peripherals' discs), Memory (the ROM and RAM sockets), Peripherals, Video, Sound,
Keyboard, Processor and Network. Text can be selected on the screen and copied,
and pasted as typing. The mouse works a machine's pointing device, and gamepads
its joysticks.

## Installing

The client needs Windows 10 version 1809 or later, or on Arm64 Windows 11, and
the Beebium server, which runs its machines. It carries the .NET and Windows App
runtimes, so neither has to be installed. Their licences, and those of the other
libraries it uses, are in `THIRD-PARTY-NOTICES.txt` beside `Beebium.exe`.

The simplest is the release's installer, `Beebium-<version>-windows-x64-setup.exe`,
or `-arm64-setup.exe`. It holds the client and the server, installs them for your
account only, and needs no administrator. To remove them, use Installed apps in
Windows' Settings; your machines and settings stay.

With [Scoop](https://scoop.sh), which installs the server too:

```powershell
scoop bucket add beebium https://github.com/rob-smallshire/scoop-beebium
scoop install beebium-gui
```

From the release's `.zip` files:

1. Extract `Beebium-<version>-windows-x64.zip`, or `-arm64.zip`, to a folder of
   its own, and run `Beebium.exe` there.
2. Extract `beebium-server-<version>-windows-x64.zip`, or `-arm64.zip`, to a
   folder named `server` in that one. Or put it elsewhere, and choose that folder
   in the client with File, Settings..., or have its `bin` on the `PATH`.

Neither the client nor the installer is signed, so Windows may warn before it
first runs a downloaded copy: choose More info, then Run anyway. Scoop's copies give no warning.

A machine is listed on the network, by this client and others, only if its server
can advertise it. On a Windows computer without Apple's Bonjour that needs the
server's next patch release. Machines the client starts itself need no
advertising.

### Links and saved machines

Each time it starts, the client tells Windows, for your account only, that it
opens `beebium://` links and `.beebium-machine` documents; if you move or update
it, start it once. A saved machine is a folder, and its document is the file of
the same name inside it. Before you delete a copy that came from a `.zip`, undo
that with:

```powershell
.\Beebium.exe --unregister
```

Scoop does so when it uninstalls. `--register` registers without opening a window.

## Projects

| Project | What it is |
|---------|------------|
| `BeebiumProtocol` | The gRPC client and server stubs, generated at build time from `src/service/proto` |
| `BeebiumCore` | Everything that is not a window: connection, liveness, keyboard, picture layout, discovery, presets and drafts, saved machines, settings, log |
| `Beebium` | The application, `Beebium.exe`: its windows, menus and drawing |
| `Beebium.Tests` | The tests (xUnit), against `BeebiumCore` and an in-process server |

Logic goes in `BeebiumCore`, where it is tested; `Beebium` only wires it to
controls. The tests do not reference `Beebium`: an unpackaged application loads
the Windows App Runtime from a module initialiser, so a test that touches one
hangs on a computer without that runtime.

`BeebiumCore/ProtocolFingerprint.cs` is generated: run
`scripts/sync_protocol_fingerprint.py` after changing a `.proto`. The built-in
keyboard mappings are embedded from `tests/assets/keyboard-mappings`, the
corpus every client shares.

## Building

You need the .NET SDK, 10 or later. Visual Studio is not needed. From this
folder:

```powershell
dotnet build Beebium -c Release -r win-x64 -p:Platform=x64
dotnet build Beebium -c Release -r win-arm64 -p:Platform=ARM64
dotnet test Beebium.Tests -c Release
```

Either architecture builds on the other. Warnings are errors. What is built
carries its runtimes, as what is shipped does:

```powershell
Beebium\bin\x64\Release\net10.0-windows10.0.26100.0\win-x64\Beebium.exe
```

From the repository's root, the release's `.zip` files and the check that CI runs
on each, which opens the client's window for a few seconds:

```powershell
.\packaging\windows\make-client-zip.ps1 -Arch x64 -OutDir _artifacts
.\packaging\windows\smoke-client-zip.ps1 -Zip _artifacts\Beebium-<version>-windows-x64.zip
.\packaging\windows\make-installer.ps1 -ClientZip _artifacts\Beebium-<version>-windows-x64.zip -ServerZip _artifacts\beebium-server-<version>-windows-x64.zip -OutDir _artifacts
```

## Running

Machines run in the Beebium server, which is installed separately
(see Installing). The client uses the one on the `PATH`, Scoop's shim
included; for one elsewhere, choose its folder with File, Settings...

With no arguments the client opens its home window. Given one of these it opens
that machine's window and nothing else:

| Argument | Opens |
|----------|-------|
| `"beebium://connect?host=HOST&port=PORT"` | A running machine |
| `"C:\path\to\Name.beebium-machine"` | A saved machine |
| `model-b-disc` | A new machine, from the preset with that id |

One client runs at a time for each user. Started again, it hands what it was given
to the one running, which opens it and comes to the front.

`BeebiumProtocol`, `BeebiumCore` and `Beebium.Tests` also build and run on
macOS and Linux, where the tests that need Windows' own keyboard or a sound
device are skipped.

## Keys

The keyboard is the BBC Micro's while its screen has the focus; the status bar
says so. Break is Pause or Alt+F12 and Shift Lock is Alt+F11, as the built-in
mappings have them. The application's own shortcuts all carry Alt, so none is
taken from the machine:

| Shortcut | Does |
|----------|------|
| Alt+H | Show the home window |
| Alt+N | Configure a new machine (home window) |
| Alt+O | Open a saved machine (home window) |
| Alt+Shift+O | Connect by address (home window) |
| Alt+S | Save the machine |
| Alt+Shift+S | Save it as another |
| Alt+W | Close the window |
| Alt+Q | Quit |
| Alt+Enter | Full screen, and back |
| Alt+B | Show or hide the sidebar |
| Alt+1 to Alt+8 | Show the sidebar in that mode, or hide it if it is showing it |
| Alt+V | Paste, as typing |
| Alt+C | Copy the selected text |
| Ctrl+Alt+C | Copy it as columns |
| Alt+Shift+C | Copy it as text found anywhere, graphics included |
| Alt+T | Select screen text with a plain drag, until Escape |
| Alt+K | Switch between the Logical keyboard mapping and the one used before it |

They are the table in `BeebiumCore/Application/WindowShortcuts.cs`, whose
rules the tests hold.

Dragging over the screen with Alt selects rows of text, with Ctrl+Alt columns,
and with Alt+Shift text anywhere, graphics included. After Alt+T a plain drag
selects rows, Alt columns and Shift anywhere.

## Files

| Where | What |
|-------|------|
| `%APPDATA%\Beebium\clients\gui\settings.json` | The mapping in use, the recent addresses, machines, discs and tapes, the server's folder if one was chosen, the mixer's volumes, the video settings for new windows, the sidebar and status bar, how Mode 7 text is copied, when the host's pointer shows, and the folder each file dialog was last in |
| `%APPDATA%\Beebium\clients\gui\keyboard-mappings\` | Your own mappings (`docs/keyboard-mapping-files.md`), read when the client starts |
| `%LOCALAPPDATA%\Beebium\clients\gui\logs\` | A log of each of the last ten runs |

`BEEBIUM_USER_DIRPATH` replaces `%APPDATA%\Beebium` and `%LOCALAPPDATA%\Beebium`.

## Conformance notes

Notes against `docs/client-specification.md`, by its section numbers.

**What needs the server's own computer (3.2).** The client compares the host
fingerprint in `SystemInfo` with its own. A path means the same thing to both
only when they match, so what exchanges a path is disabled when they do not,
with the reason shown:

| Gated | Not gated, and why |
|-------|--------------------|
| Browse, for a disc or a tape | Library: a bare id crosses, and the server lends its own file |
| Recent discs and tapes | Input Device: captured here and streamed |
| New Blank Disc and New Blank Tape | Copy Path: it only reports the server's path |
| A file dropped on a row or on the window | Restore Original: no path crosses |
| Save a Copy | Eject, Cancel, Force Eject and the deck's keys |
| Show in Folder, for a disc, a tape or a hard disc | |
| Save, Save As and Move | Rename a machine not yet saved: it has no folder |

**Choices the specification leaves open.**

- Sound is played by WASAPI in shared mode on the default device, and follows
  it when it changes (8.3).
- Browse for a disc shows all files: a running server does not list the formats
  it takes, and it is the server that judges the file (9.1).
- Of a stereo live input the deck takes the left channel. The input is captured
  raw where its driver offers that, without gain control, noise suppression or
  echo cancellation (9.0).
- The tape's position is dragged with the pointer; it has no keyboard operation
  yet (9.0).
- An unchanged draft is launched as its preset, by id; an edited one from a
  temporary file, deleted once the machine has started (5.2).
- A name that cannot be a folder's in Windows is adapted when a machine is first
  saved: "ROM/RAM" is offered as "ROM-RAM" (5.4).
- The Configuration section has each option's description under it, and the
  banks as two columns of eight boxes. An option changed from the preset is not
  marked, only the section (5.11).
- A question whose yes loses something is answered Cancel by Return (4.5, 5.1).
- One renderer, `Beebium/ControlView.cs`, draws the server's parameter forms, and
  the views extensions supply (12.1, 12.2).
- The mapping is chosen in the Keyboard mode, not from a menu. Its switches for
  Escape, Break and Caps Lock synchronisation last until the window closes or
  another mapping is chosen (7.4).
- Rows are selected with Alt, since Windows keeps Win chords for itself (6.5).
- A preset is not renamed, as the server has no such command: duplicate it under
  the new name and delete the first (5.1).
- Gamepads are those XInput knows, up to four. Which one works which stick is
  not remembered, and the dead zone is fixed at a fifth of the travel (14).
- The sidebar does not take the keyboard from the machine, except in a box that
  is typed in (13.1).
