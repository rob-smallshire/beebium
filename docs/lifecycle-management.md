# Lifecycle and Connection Management

Beebium is a multi-process system: each emulated machine is a separate
**server** process, and one or more **clients** (the macOS app, the Python and
TypeScript libraries) talk to it over gRPC. That architecture buys clean
separation and platform-native UIs, but it makes *lifetime* a first-class
concern rather than an afterthought:

- A client and its server are **separate OS processes** with independent
  lifetimes. Either can vanish without warning, and the network between them
  (for remote connections, which are supported) can fail silently.
- A client holds **several long-lived gRPC streams** (video, audio, status,
  indicators, …) plus unary calls, multiplexed over one channel.
- The macOS app is **multi-window / multi-machine**: each window owns its own
  client stack and connection.
- The UI framework (SwiftUI) **overrides the obvious hooks** (window delegates,
  `onDisappear`), so teardown has to be wired in non-obvious ways.

The result is a fair amount of deliberate complexity. This document explains the
model, the subtleties behind it, and the rules that keep it correct, so the
machinery is not accidentally "simplified" back into a bug.

> Related: [grpc-server.md](grpc-server.md) (service API),
> [pacing.md](pacing.md) (emulation-thread timing),
> [disc-subsystem.md](disc-subsystem.md) (data write-back, a *data* lifetime
> concern covered there).

---

## 1. Connection liveness model

The authority for "is the server still there?" is the **`SystemService.
WatchServerStatus` stream** — the status facility — and *only* that. The video
stream is kept single-purpose; it is never used to infer liveness (frame rate
varies with emulation speed, and a paused emulator stops sending frames while
remaining perfectly connected).

The macOS client models liveness as `SystemClient.Liveness`:

| State | Meaning | How it is detected |
|-------|---------|--------------------|
| `active` | Connected and healthy | Events (incl. heartbeats) arriving |
| `stopped` | Server shut down **on purpose** | A `SHUTTING_DOWN` event preceded the stream ending |
| `died` | Server process ended **unexpectedly** (crash/kill) | The stream ended *without* a shutdown announcement |
| `unreachable` | Server alive but **no longer reachable** (network partition, frozen process) | The heartbeat **watchdog timed out** while the stream was still open |

The crucial distinctions:

- **`stopped` vs `died`** is the difference between an orderly stop and an
  unceremonious death. They read differently in the UI and are both **terminal**
  (there is nothing to reconnect to), so each shows an explanatory overlay with a
  single **Close**.
- **`unreachable` is recoverable.** It is *not* terminal: any subsequent event
  returns liveness to `active`. The UI shows a spinner ("Connection lost — Trying
  to reconnect…") that **auto-clears** when traffic resumes, with a single button
  to abandon. If the connection instead truly dies, the stream ends and it
  escalates to `died`.

`liveness` is deliberately **sticky across `disconnect()`** so a non-`active`
value survives the client-teardown cascade long enough to be shown; it resets to
`active` on the next `connect()`.

### The heartbeat

A silently-unreachable peer is the hard case: no shutdown event arrives and the
socket is never reset, so the stream just goes quiet. To make that detectable,
the server emits a periodic liveness tick:

- **Server:** `SystemService::WatchServerStatus` writes a
  `SERVER_STATUS_HEARTBEAT` event every **500 ms** (the watch loop already wakes
  every 100 ms to check for cancellation, so the tick slots in cheaply).
- **Client:** `SystemClient` runs a **2 s watchdog**, reset on *every* inbound
  event. If it fires, liveness becomes `unreachable`. 2 s over a 0.5 s heartbeat
  tolerates jitter and a few missed beats (e.g. a momentarily busy main thread)
  while still reacting within ~2 s.

`SERVER_STATUS_HEARTBEAT` is a proto enum value, so adding it bumped the protocol
fingerprint (see §5).

---

## 2. Why detecting loss is subtle

Several non-obvious gRPC/transport behaviours shaped the design. They are easy to
get wrong and were each verified empirically.

- **A server-streaming call's status future *succeeds* with a non-OK code; it
  does not throw.** In gRPC-Swift, `try await call.status.get()` returns the
  `GRPCStatus` (even `unavailable`) rather than throwing, so detection keyed on a
  `catch` never fires on a mid-session drop. Detect via the *status code* / the
  stream *completing*, not via a thrown error.

- **A streaming call does not notice a silently-dead connection.** With no RST
  and no application traffic, the call waits indefinitely (TCP's own timeout is
  minutes-to-hours). This is exactly why the heartbeat exists — absence of
  heartbeats is the only timely signal for a partition or a frozen peer.

- **Local kill ≠ network loss.** A local `SIGKILL` makes the OS reset the
  loopback socket, so the stream fails promptly (`unavailable`) → `died`, no
  heartbeat needed. A network partition produces no RST → only the heartbeat
  timeout catches it → `unreachable`.

- **Graceful shutdown holds the socket open.** On `SIGTERM` the server announces
  `SHUTTING_DOWN` and then waits for client streams to close (see §4), so the
  socket lingers. The client must act on the *event*, not wait for the socket to
  drop.

- **gRPC keepalive is not usable here.** Client-side gRPC keepalive pings are
  rejected by the C++ server's default policy with `unavailable(14): Too many
  pings`, and could tear down healthy connections. The application-level
  heartbeat over the existing status stream avoids the ping-policy fight
  entirely and is the chosen mechanism.

- **Intentional vs unexpected disconnect** is told apart by the completion
  status code: a `cancelled` status means *we* cancelled the stream (window
  close / reconnect) and is ignored; any other completion is a real loss. This
  is captured at completion time so a later teardown `cancel()` cannot
  retroactively mask a genuine failure.

### Simulating each case locally

| Case | Command | Expected |
|------|---------|----------|
| Graceful stop (`stopped`) | `pkill -TERM -f beebium-model-b` | "Emulator stopped", Close |
| Crash/kill (`died`) | `pkill -9 -f beebium-model-b` | "Emulator stopped unexpectedly", Close |
| Unreachable (`unreachable`) | `kill -STOP $(pgrep -f beebium-model-b)` | spinner after ~2 s |
| …recovery | `kill -CONT $(pgrep -f beebium-model-b)` | spinner auto-clears |

`SIGSTOP` is the key trick: it freezes the server process with its **sockets
open and no RST**, which is a faithful stand-in for "alive but unreachable" — the
call *hangs* (it does **not** return the prompt `unavailable` a kill gives).
Always finish with `SIGCONT` or the server stays frozen.

---

## 3. Client teardown: one long-lived event loop group

`VideoClient` owns a **single, process-wide `MultiThreadedEventLoopGroup`**
(`static let sharedGroup`), reused across all clients and reconnects and **never
shut down** (it is reclaimed at process exit). The other clients share
`VideoClient`'s gRPC channel, so it is the only owner of the group.

This is deliberate and load-bearing. The previous design created a fresh event
loop group per connection and tore it down on every `disconnect()`. When the
server vanished mid-stream, `GRPCChannelPool.close()` did not reliably cancel
gRPC-Swift's pending reconnect timer, and the following `syncShutdownGracefully()`
destroyed an unresolved `EventLoopFuture` — tripping a SwiftNIO precondition and
**aborting the app** (`EXC_BREAKPOINT` on `EventLoopFuture.deinit`). Event loop
groups are meant to be long-lived; keeping one for the process lifetime sidesteps
the teardown race whether the server exits cleanly or crashes.

**Rule:** `disconnect()` closes the *channel* (best effort, off the main thread);
it never shuts the group down.

**Thread count (#152).** The group has several loops, not one -- one per core,
capped at 4 (`VideoClient.eventLoopThreadCount`). Every window's whole channel
(video, audio, all control streams) runs on this group, and gRPC-Swift pins a
connection to one loop at creation, so a single loop makes every open machine's
frame receive, HTTP/2 demux and protobuf decode share one core. Measured with a
harness that opens N real video streams on a chosen loop count: in a Debug build
one loop pins a core from three machines up and each window's frame latency rises
together; a few loops spread the windows across cores. In a Release build one loop
already copes with ten machines (about a fifth of a core), so the change is
transparent there and only lifts the ceiling for heavier use. The cap sits below
the core count on purpose -- the host also runs the emulator servers, so more
loops than a handful merely compete with them for cores. The group is still never
shut down, so more loops do not change the teardown rule above.

---

## 4. Orderly teardown and shutdown

### Closing a window

SwiftUI's `WindowGroup` manages its own `NSWindowDelegate`, so `windowShouldClose`
and `onDisappear` cannot be used for cleanup. Instead, `WindowCloseCoordinator`
**redirects the close button's target/action** to itself. All decision logic
lives in `MachineManager` (`windowCloseAction`); the coordinator only runs the
flow. The disconnection overlays' **Close** button routes through this same
close-button action so it gets the identical teardown — not a raw `window.close()`.

### Disconnect before SIGTERM

The server's graceful shutdown gives active streams a moment (500 ms) to close
and then **cancels** them; every stream handler, the core's and an extension's
alike, must notice the cancellation while idle and return, so an open stream
never holds the server up (#354: the SCSI bus-event stream once blocked on an
idle bus until the client killed the server; `tests/test_grpc_stream_shutdown.cpp`
now checks every core stream, and the SCSI stream has its own test). A client
still **disconnects its gRPC clients first** when it initiates a server shutdown,
so its own streams end cleanly rather than by cancellation. The order is encoded
in `ClientGroup` (`Disconnectable` protocol): non-video clients are dropped in
reverse registration order, then the video client. All `disconnect()`
implementations are idempotent.

### Server-side shutdown

- **`SIGTERM` (graceful):** the server emits `SHUTTING_DOWN`, coordinates
  subsystem shutdown, and flushes disc drives so saved data reaches the host
  image (see [disc-subsystem.md](disc-subsystem.md) for the write-back triggers).
- **`SIGKILL`:** immediate; the OS resets sockets. Clients detect `died`. No
  disc flush runs, which is one reason DFS write-back also flushes on the
  in-emulation paths (step-away, write-inactivity) rather than only at shutdown.

### A server can always be asked to stop

Shutdown must not depend on the emulation loop making progress. The states in
which a server is *not* cycling are exactly the states in which someone is most
likely to want it stopped: paused by the debugger, paused at the first
instruction by `--wait=api`, or still waiting for RETURN under `--wait=cli`.

The POSIX signal handler may only do async-signal-safe work, so it writes a byte
to a self-pipe and a **dedicated dispatch thread** runs the shutdown callback.
(The Windows console control handler already ran on its own thread; this gives
POSIX the same contract.) Dispatching from the emulation loop instead produces a
deadlock: `wait_if_paused()` exits only when the shutdown flag is set, the flag
is set only by the callback, and the callback would run only at the top of a
loop the wait is blocking.

Two consequences fall out of a callback that can fire at any moment:

- The callbacks capture the machine, the pacing clock and the gRPC server, all
  owned by the main thread's stack. `g_shutdown_callbacks_mutex` guards them, so
  clearing a callback waits out an invocation already running, and
  `remove_shutdown_handler()` joins the dispatch thread — after it returns, no
  callback is in flight and the captured objects may be destroyed.
- The machine's callback is registered **before** the wait-mode gate, not inside
  the emulation loop, so a machine that has never been asked to run can still be
  asked to stop.

Any future "wait for X before running" gate inherits this: it must be
interruptible, and it must be able to report that it was abandoned so the
emulation loop is skipped. This is the internal twin of the rule that no
external peer may stall the emulator — here it is an internal wait ignoring
termination.

### A server does not outlive its launcher unless released

A client that launches a server can end without its cleanup running: a tool's
timeout killing the process tree, a crash, or a script that leaves a launch
unclosed. Before #254 the server then sat in `--wait=api` indefinitely, with
nothing to stop it.

**The watch.** `--exit-with-parent` makes the server watch its stdin, a pipe
whose write end the launcher holds and nothing else does. When the launcher
ends, however it ends, the system closes that end. The server's read returns,
and it calls `platform::request_shutdown()`, which takes the signal's own path:
the SIGTERM handler body on POSIX, the console control handler on Windows. The
shutdown that follows is the signal's in every respect. The watch starts once
the shutdown handler is installed, so a launcher that died during start-up is
still seen. It is opt-in on each launch, never the server's default, and
refused with `--wait=cli`, which reads stdin too.

**The release.** A launcher may hand its server off to run on by itself, as the
macOS client's unlink does. `SystemService.ReleaseFromLauncher` stops the watch,
and points the server's stdout and stderr at the null device. Those are pipes
the launcher holds, with or without the flag. The server does not ignore
SIGPIPE, so once the launcher had gone, a released server would otherwise be
killed by its next write, or block on a full pipe on Windows. Only the client
whose instance UUID matches the launch provenance may release; anyone else gets
`PERMISSION_DENIED`, even a sole client, which may stop the server but not take
it over. Releasing twice changes nothing.

**The clients.** The Python and TypeScript clients' `launch()` pass the flag by
default (`exit_with_client` / `exitWithClient`) and hold the pipe for as long as
they manage the server. `detach()` releases the server, then stops managing it
without stopping it, so `close()` only disconnects and the process's exit
leaves it running. The Python client also stops every server it still manages
at a normal interpreter exit (`atexit`), and the TypeScript client does the same
from a process `exit` hook. `connect()` to a server someone else started is
unaffected. The macOS client launches without the flag.

### Recovery semantics

Two layers. **Passive**, for `unreachable`: while heartbeats have stopped but the
stream is still open, the client just waits for them to resume — covering a
frozen process (`SIGCONT`) and a network partition that heals while the TCP
connection survives.

**Active**, for a connection that truly dies (the stream ends — `error`/`died`):
`ReconnectCoordinator` runs a real reconnect loop — reconnect the channel-owning
video client (the rest cascade off `connected`), backing off 0.5s→8s over a
fixed number of attempts, then a terminal "couldn't reconnect" overlay the user
can retry. A **graceful shutdown (`stopped`) is never fought**, and a window
close cancels the loop first. Waking from a full system sleep forces an immediate
attempt (the accelerant) — see [frontend-sleep-wake.md](frontend-sleep-wake.md).
The `unreachable`/`error` spinner therefore now genuinely reconnects rather than
only waiting.

### Sidebars and cached server state

A front-end's side panels show state the server owns -- disc activity, sideways
slots, the mixer, the Econet link. When the connection is lost that cached state
must not keep reading as current, or a dead machine looks like a healthy one with
an empty network (the symptom reported in #154). The rule is derived from the
same liveness the emulator-area overlay uses (`died`, `stopped`, `unreachable`),
combined with any active reconnect, into one *availability* the whole window
shares, so a panel can never contradict the overlay beside it:

- **live** -- panels show current state and accept input.
- **not live** (died / stopped / unreachable / reconnecting / reconnect-failed)
  -- a panel that shows or drives server state announces why in a banner, dims
  its content as last-known, and disables its controls. A panel that only edits
  this app's own settings (display style, keyboard mapping) is unaffected.

Two finer rules keep a panel truthful even before the window-level verdict:

- A streamed status that is **lost** (its stream ended for a non-cancellation
  reason) is marked stale by its client: live gauges (for Econet, the link's
  connected flag, the speed-gate flag and the station-collision warning) are
  cleared, so nothing reads as a live link to a server that is gone, while stable
  configuration (station number, fitted-or-not) is kept as last-known for
  display. The Network sidebar shows the link as "Unknown", never "Connected",
  until a fresh snapshot arrives. A fresh snapshot on a new stream clears the staleness,
  and a superseded stream's late ending is ignored, so a reconnect is not
  poisoned by the old stream it replaced.
- A list that has **never loaded** -- e.g. the transports list, when its first
  request met a dead server -- says "unavailable" rather than rendering as empty,
  so a crash is not mistaken for a machine that simply has no such feature; a list
  that loaded and then failed keeps its last contents.
- An extension's control panel (`ExtensionUiService`, e.g. the AUN transport
  panel) keeps its last View when its stream is **lost**, drawn dimmed and
  disabled, rather than vanishing as though the machine had no such panel; it
  is dropped only when the stream **finishes** (closed by the server, cancelled,
  or no such extension).

An editor that would dispatch to the server is disabled, and any open editor
popover is dismissed, the moment availability leaves live, so the user cannot
send a command to a server that is not there.

---

## 5. The protocol fingerprint

Client and server evolve and release together; there is no backward-compatibility
shim. To make a mismatched pairing fail loudly at connect rather than mysteriously
mid-call, each client carries a compiled-in **protocol fingerprint** and checks it
against the server's (`GetSystemInfo`).

- The fingerprint is computed from the **canonical proto descriptor set without
  source info**, so it is invariant to comments, formatting, declaration order,
  file names, and imports — only structural changes move it.
- After any proto change, run `scripts/sync_protocol_fingerprint.py` to
  regenerate the constant for **all** languages (C++ server, Python, Swift,
  TypeScript). If they drift, clients refuse to connect.

Adding `SERVER_STATUS_HEARTBEAT` was a structural change and therefore moved the
fingerprint; all four constants were regenerated together.

---

## 6. Code map

| Concern | Location |
|---------|----------|
| Liveness states, heartbeat watchdog | `clients/macos/.../SystemClient.swift` (`Liveness`, `armHeartbeatWatchdog`) |
| Disconnection overlays | `clients/macos/.../ContentView.swift` (`statusOverlay`, `disconnectionOverlay`, `reconnectingOverlay`, `recoveryFailedOverlay`) |
| Active reconnect loop | `clients/macos/.../ReconnectCoordinator.swift` (+ `ReconnectCoordinatorTests`) |
| Sidebar availability and staleness | `clients/macos/.../ServerAvailability.swift` (`ServerAvailability`, `SidebarStalePresentation`, `NetworkSidebarPresentation`); stream-loss handling in `EconetClient`, `EconetTransportsClient`, `ExtensionUiClient` |
| Host sleep/wake abstraction | `clients/macos/.../SystemPowerMonitor.swift` (`SystemPowerMonitoring`, `MacSystemPowerMonitor`) |
| Shared event loop group, channel teardown | `clients/macos/.../VideoClient.swift` (`sharedGroup`, `disconnect`) |
| Window close flow | `clients/macos/.../ContentView.swift` (`WindowCloseCoordinator`), `MachineManager` |
| Bulk disconnect ordering | `clients/macos/.../Disconnectable.swift` (`ClientGroup`) |
| Heartbeat emit, status stream | `src/service/include/beebium/service/SystemService.hpp` (`WatchServerStatus`) |
| Status proto / heartbeat enum | `src/service/proto/system.proto` (`SERVER_STATUS_HEARTBEAT`) |
| Fingerprint generator | `scripts/sync_protocol_fingerprint.py`, `scripts/protocol_fingerprint.py` |
| Heartbeat cadence test | `clients/beebium-python-client/tests/test_heartbeat.py` |

---

## 7. Rules to preserve

1. **Liveness comes from `WatchServerStatus`, not the video stream.** Frame rate
   is not liveness.
2. **Never create/destroy an event loop group per connection.** One shared,
   long-lived group; `disconnect()` closes the channel only.
3. **Detect stream loss by the completion status code, not a thrown error.**
4. **Disconnect gRPC clients before asking the server to shut down.**
5. **Close windows via the close-button action** (`WindowCloseCoordinator`), not
   a raw `window.close()`.
6. **Keep `stopped`/`died` terminal and `unreachable` recoverable** — do not
   collapse the three into one "disconnected" state; they mean different things
   and the user needs to know which.
7. **Run `sync_protocol_fingerprint.py` after any proto change.**
8. **Never make shutdown conditional on the emulation loop running.** A blocking
   wait on the main thread must be interruptible, and its exit condition must
   never be something only code downstream of that wait can set.
9. **A launched server must not outlive its launcher unless released.** A
   launching client passes `--exit-with-parent` and holds the stdin pipe; it
   hands the server off only through `ReleaseFromLauncher`, never by simply
   dropping the pipe, which is a shutdown.
