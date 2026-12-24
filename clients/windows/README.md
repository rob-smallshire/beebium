# Beebium for Windows

The native Windows client: WinUI 3 in C#, on Windows 10 version 1809 or later,
x64 and Arm64. It is one of the clients built to `docs/client-specification.md`;
its design is `docs/discussion/windows-client-architecture.md`.

It finds the machines running on this computer and the network, connects to
one by choosing it or by address, shows its screen, sends it the keyboard, and
follows its server through stops, restarts and lost connections. It does not
start machines yet: run a server (`beebium-model-b start --advertise`) here or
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
macOS and Linux, where the two tests of Windows' own keyboard are skipped.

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

They are the table in `BeebiumCore/Application/WindowShortcuts.cs`, whose
rules the tests hold.

## Files

| Where | What |
|-------|------|
| `%APPDATA%\Beebium\clients\gui\settings.json` | The mapping in use and the recent addresses |
| `%APPDATA%\Beebium\clients\gui\keyboard-mappings\` | Your own mappings (`docs/keyboard-mapping-files.md`), read when the client starts |
| `%LOCALAPPDATA%\Beebium\clients\gui\logs\` | A log of each of the last ten runs |

`BEEBIUM_USER_DIRPATH` replaces `%APPDATA%\Beebium` and `%LOCALAPPDATA%\Beebium`.
