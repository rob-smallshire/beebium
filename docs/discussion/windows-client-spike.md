# Windows client spike: brief for a developer session

Goal: decide in a few days whether a WinUI 3 / C# client for Beebium is worth
building, by proving the three things a Windows client cannot do without.
This is a spike. Nothing in it is committed to the Beebium repository unless it
is kept, and it is written to be thrown away.

## Where it runs

A Windows 11 ARM64 Pro virtual machine on the Mac (VMware Fusion, bridged
networking, so mDNS crosses to the host network). The Beebium server runs on
the Mac host, started by hand:

    beebium-model-b start --name Spike

The VM needs: VMware Tools, Windows Update to current, Developer Mode (Settings
> System > For developers), Visual Studio 2026 Community with the "WinUI
application development" workload (this brings the Windows App SDK and the
Windows 11 SDK), and git. Nothing else.

## The three proofs, in order

1. Discovery. List Beebium servers on the network with the native
   DnsServiceBrowse API (Windows.Networking or the dnsapi P/Invoke; Bonjour is
   not to be assumed installed), service type as the server advertises it (see
   src/discovery in the repository for the type string and TXT records), and
   resolve one to host and port. Show the list in a WinUI ListView. Success:
   the server started on the Mac appears within two seconds and disappears
   when stopped.

2. Connection. Generate C# stubs from src/service/proto with Grpc.Tools
   (Google.Protobuf, Grpc.Net.Client). Connect to the chosen server, call
   SystemService for its SystemInfo and show the model name and version.
   Success: the handshake fields the other clients check
   (docs/versioning-and-compatibility.md) are read and shown.

3. Frames. Subscribe to VideoService.SubscribeFrames and draw each Frame's
   BGRA32 pixels at frame rate. Two stages: first a WriteableBitmap in an
   Image element (simple, proves the stream); then a Win2D CanvasSwapChain on a
   SwapChainPanel with nearest-neighbour scaling to the frame's
   display_width by display_height, which is what a real client needs. Send
   keys with KeyboardService.KeyDown/KeyUp using the W3C code of the pressed
   key (the mapping files in tests/assets/keyboard-mappings key on W3C codes;
   a fixed table from Windows virtual-key and scan codes is needed, as the
   Linux client's EvdevCodes.cpp is for evdev) so BASIC can be typed at.
   Break is BreakDown/BreakUp. Success: MODE 7 and MODE 0 both display
   correctly at 50 frames a second with the VM's 3D acceleration on, and
   typing works.

## Measurements to bring back

- CPU of the client process at idle with a running machine, MODE 7 and MODE 2.
- Frame-to-glass latency estimate (count the frames between a key press and
  the character appearing; the Python client's screen text can time the
  server side).
- Whether the Windows 11 look (Mica, rounded corners, the title bar) is
  obtained for free in the VM, and what it falls back to on Windows 10.
- Build time and app start time in the VM.

## Rules that already apply

- The client's per-user files go in %APPDATA%\Beebium\clients\gui (#374);
  the server's own files stay at the root of %APPDATA%\Beebium.
- Application shortcuts carry Win or Alt, never Ctrl or Shift alone and never
  a bare key (frontend-modifier-keys.md R12). Ctrl+Alt is AltGr on most
  European layouts, so the Linux Ctrl+Alt form does not carry over.
- Modifier handling follows frontend-modifier-keys.md R1 to R11.
- The client specification (docs/client-specification.md) is the target for
  the real client; the spike proves feasibility, not conformance.

## Out of scope for the spike

Audio, discs, the sidebar modes, presets, settings, packaging (MSIX later),
and anything on Windows 10. The x86-64 build is for the Windows build machine
afterwards, not the spike.

## Decision at the end

Keep going if all three proofs pass and frame drawing is smooth in the VM.
Stop, and reconsider Qt on Windows, if the Windows App SDK toolchain or Win2D
costs more than a day of fighting, or if frame drawing cannot hold 50 Hz.
