# Beebium for Windows

The native Windows client: WinUI 3 in C#, on Windows 10 version 1809 or later,
x64 and Arm64. It is one of the clients built to `docs/client-specification.md`;
its design is `docs/discussion/windows-client-architecture.md`.

It finds the machines running on this computer and the network, connects to
one by choosing it or by address, shows its screen, plays its sound, sends it
the keyboard, and follows its server through stops, restarts and lost
connections. A sidebar holds its storage (the cassette deck, the floppy drives
and the peripherals' discs) and its sound mixer, and the status bar its LEDs.
It does not start machines yet: run a server (`beebium-model-b start --advertise`) here or
on another computer.

## Projects

| Project | What it is |
|---------|------------|
| `BeebiumProtocol` | The gRPC client and server stubs, generated at build time from `src/service/proto` |
| `BeebiumCore` | Everything that is not a window: connection, liveness, keyboard, picture layout, discovery, settings, log |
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

Either architecture builds on the other. Warnings are errors. To run the
application the computer also needs the .NET 10 runtime and the Windows App
Runtime 2.7, of its own architecture:

```powershell
Beebium\bin\x64\Release\net10.0-windows10.0.26100.0\win-x64\Beebium.exe
```

`Beebium.exe "beebium://connect?host=HOST&port=PORT"` opens a machine at once.

`BeebiumProtocol`, `BeebiumCore` and `Beebium.Tests` also build and run on
macOS and Linux, where the three tests that need Windows' own keyboard or a sound
device are skipped.

## Keys

The keyboard is the BBC Micro's while its screen has the focus; the status bar
says so. Break is Pause or Alt+F12 and Shift Lock is Alt+F11, as the built-in
mappings have them. The application's own shortcuts all carry Alt, so none is
taken from the machine:

| Shortcut | Does |
|----------|------|
| Alt+H | Show the list of machines |
| Alt+O | Connect by address |
| Alt+W | Close the window |
| Alt+Enter | Full screen, and back |
| Alt+B | Show or hide the sidebar |

They are the table in `BeebiumCore/Application/WindowShortcuts.cs`, whose
rules the tests hold.

## Files

| Where | What |
|-------|------|
| `%APPDATA%\Beebium\clients\gui\settings.json` | The mapping in use, the recent addresses, discs and tapes, the mixer's volumes, the sidebar, and the folder each file dialog was last in |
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
