# Econet and AUN Networking Support

This document covers the design, research, and implementation of Econet and AUN (Acorn Universal Networking) support in Beebium. The core networking implementation (MC68B54 ADLC emulation, EconetSocket, FourWayHandshake) is complete, with the wire-side transport pluggable through the `EconetTransportExtension` extension point: AUN ships as a built-in extension, Piconet as a discoverable plugin, and `TestBackend` as the in-process test double. The architecture has been validated end-to-end with a real BBC Microcomputer talking via real Econet to a Beebium-emulated Level 3 File Server. How Econet is reached from presets, gRPC and the clients is described under [Econet Across the Stack](#econet-across-the-stack).

## Overview

Econet is Acorn's local area networking system, introduced in 1981. It connects BBC Micros (and later Acorn machines) allowing shared access to file servers, printers, and inter-machine communication. The hardware is based on the Motorola MC68B54 Advanced Data Link Controller (ADLC).

AUN (Acorn Universal Networking) encapsulates Econet protocols over TCP/IP, originally developed for RISC OS but now used to bridge vintage Econet hardware with modern networks.

[Piconet](https://github.com/jprayner/piconet) is a USB device that exposes a genuine MC68B54 ADLC connected to a real Econet socket, controlled via a text protocol over USB-CDC. Beebium's `PiconetBackend` lets an emulated BBC participate in a physical Econet network, indistinguishable at the protocol level from a real Acorn machine.

### Goals for Beebium

1. **Emulate the MC68B54 ADLC** at the hardware level — **Done.** Cycle-accurate on the E-clock domain, with PSE, stored/present status, and full register semantics. See `Mc6854.hpp`.
2. **Support AUN protocol** for network connectivity — **Done.** `AunBackend` handles UDP transport; `FourWayHandshake` bridges AUN's two-way protocol to the four-way handshake that NFS ROMs expect.
3. **Enable connectivity with real Econet hardware** via the Piconet USB device — **Done.** `PiconetBackend` drives a real Piconet over its USB serial port (e.g. `/dev/tty.usbmodem*` on macOS, `COMn` on Windows). Validated against a PiEconetBridge-hosted fileserver over a real Econet wire, and end-to-end against a real BBC Microcomputer talking to a Beebium-hosted Level 3 File Server. See `docs/discussion/piconet-feasibility.md` for the design and `docs/discussion/piconet-upstream-issues.md` for upstream-side findings.
4. **Support NFS/ANFS ROMs** for file server access — **Done.** NFS 3.34 and ANFS 4.18 work correctly, including boot messages, `*I AM`, `*CAT`, `*DATE`, and file operations against a real Acorn Level 3 Fileserver, and more than one client logs on to one file server at once — the retransmission memory is keyed per sender `(net, station, handle)`, so a second station's first request is not mistaken for a duplicate of the first's (#149).

## Network Transport Backends

Beebium decouples the emulated ADLC from the underlying transport via the `NetworkBackend` abstraction (`src/core/include/beebium/econet/NetworkBackend.hpp`). Concrete backends are produced by `EconetTransportExtension` instances (`src/core/include/beebium/extension/EconetTransportExtension.hpp`) — see "Econet Transport Extensions" below for the extension-point design.

| Backend | CLI flag | Transport | Use case |
|---|---|---|---|
| `AunBackend` (built-in `aun` extension) | `--aun [port=<n>\|none][:net=<n>][:map=<net.stn@host@port>]...[:map-file=<path>\|none][:subnet=<net@a.b.c.0/24>]...[:discovery=on\|announce\|browse\|off]` (defaults `port=32768`, `net=0`, `discovery=on`; see "The `--aun` parameters") | UDP/IP, AUN-encapsulated | Talk to other Beebium instances, BeebEm, PiEconetBridge, or any AUN-speaking peer over IP. Discovers other `_aun._udp` peers on the LAN, so `map=` is not needed between Beebium instances on the same network. |
| `PiconetBackend` (`piconet` plugin extension) | `--piconet [device_path=<path>\|auto]` (omitted or `auto`: find a connected Piconet by its USB vendor id and a STATUS probe) | USB-CDC serial to a Piconet board | Talk to real BBCs / Acorn fileservers / printers over a real Econet wire (macOS, Linux and Windows) |
| `TestBackend` | selected automatically by `--aun port=none`, by a transport that fails to start (e.g. the UDP port is in use), or by passing `--station <n>` with no transport flag | In-process; no I/O | Hardware fitted, no transport — NFS ROM sees "No Clock". Also the test double for unit tests. |

**One transport per machine.** `--piconet` and `--aun` cannot both be given (the launch fails with "BBC machines support at most one Econet transport"). The transport is chosen at server startup; runtime swapping is not supported. (The transport registry is intentionally non-singleton so a future machine type like the Acorn Econet Bridge — two memory-mapped ADLCs — could hold two; per-machine cardinality is enforced at machine-setup time.)

### Routing a transport's typed RPCs (ExtensionRpc)

A transport's typed RPCs — `AunService` for AUN, `PiconetService` for Piconet — are served over the core's generic `ExtensionRpc` channel by the extension's hand-written dispatcher (`Extension::rpc_dispatchers()`), and routed by the `extension_id` on `ExtensionRpc.Invoke`. That id is the per-instance id `EconetTransportService` reports (`ListTransports`), the same id `ExtensionUiService` uses for SubscribeView/Dispatch, so one id addresses a transport instance across all three services. An empty `extension_id` routes by service name alone, which the core accepts only while exactly one loaded instance offers that service; once more than one does — the two-ADLC Econet Bridge shape — an empty id is a `FAILED_PRECONDITION` whose message names the candidate ids, and the caller must pick one. This matches how peripheral extensions already route (`PeripheralExtensionService` id → ExtensionRpc). The clients pass the id they already receive from the transport listing: the Python client binds `info.id` on `bbc.transport[Aun]`, and the TypeScript client discovers it lazily for `bbc.aun` / `bbc.piconet` (with `bbc.aunInstance(id)` / `bbc.piconetInstance(id)` to address one explicitly). `aun.proto` and the Piconet service proto travel inside `ExtensionRpc` payloads and are not part of the fingerprinted service protocol.

**Configuration via preset JSON** mirrors the CLI through a single `econet.transport` object that names the transport extension and carries its parameters:

```json
"econet": {
  "station": 32,
  "transport": {
    "name": "aun",
    "parameters": { "port": "32768", "map": "0.254@127.0.0.1@32769" }
  }
}
```

`name` selects the extension (`aun` or `piconet`); `parameters` is a flat key/value map (strings, integers or booleans; a list parameter such as `map` or `subnet` may also be a JSON array — see below). `station` is a number 1..254, or `"auto"` / `"auto:<lo>-<hi>"` to choose one at launch (see "Choosing a free station number at launch"). The older preset keys `econet.aun_port` and `econet.piconet` are rejected with a message pointing at the `transport` shape; `econet.aun_map` is no longer read (it is ignored like any unknown key).

**A preset's transport and a command-line one.** A `--aun` or `--piconet` on the command line overrides the preset's `econet.transport` rather than counting as a second transport (#150). The same transport name merges parameters, the command line winning per key; a different name replaces the preset's transport outright. Only the keys you actually type override the preset — keys you omit keep the preset's value, even though the parser fills them with manifest defaults internally (#166). So `--preset …aun-auto --aun discovery=off` keeps the preset's `port=0` and changes only `discovery`.

### The `--aun` parameters

`describe-extension aun` lists the schema. Each parameter is also accepted as a key of a preset's `econet.transport.parameters`.

| Key | Default | Meaning |
|---|---|---|
| `port` | `32768` | UDP port to bind. `0` binds an ephemeral port (the bundled AUN presets use this; the real port is what is announced over mDNS). `none` disables the transport (a disconnected `TestBackend` is fitted). A malformed value falls back to 32768 with a warning. |
| `net` | `0` | This station's Econet net number, 0..255. See "Local Econet net number". |
| `map` | — | A launch peer `[net.]stn@host@port` (repeatable). `host` is an IPv4 literal or a DNS name, resolved as a map-file peer's is: bounded (3 s), off the emulation thread, when the transport starts; a name that does not resolve leaves the peer shown as unreachable rather than routed. The port is required. A bare station means net 0. The net must be 0..255, the station 1..254 and the port 1..65535; an entry out of range, or not in this form, is refused when the configuration is read (exit 64 on the command line, 78 from a preset). |
| `map-file` | per-user `aun-map.json` | Path of the map file, or `none` to disable it. See "The AUN map file". |
| `subnet` | — | A launch subnet rule `net@a.b.c.0/24` (repeatable). The net must be 1..255: net 0 is this machine's own; that and the form are refused when the configuration is read. Only an IPv4 `/24` is supported: another address is skipped at launch with a warning on stderr. See "The AUN map file". |
| `discovery` | `on` | `on`, `announce`, `browse` or `off`. See "Discovery mode". An invalid value is a launch error. |

### Inner separators in `--aun map=`

The extension argument parser tokenises `--<extension> a:b:c` on `:`, which conflicts with the obvious `0.254:127.0.0.1:32768` peer-map format. AUN's `map=` parameter therefore uses `@` as the inner separator: `map=0.254@127.0.0.1@32768`. Repeated `map=` tokens accumulate (the `is_list` schema flag) so multiple peers can be specified on one CLI invocation:

```
--aun port=32768:map=0.254@127.0.0.1@32769:map=0.253@127.0.0.1@32770
```

`@` is chosen because it is shell-safe across bash, zsh, fish, cmd.exe, and PowerShell -- no quoting is required -- and collides with neither `.` (used inside `net.stn` and IPv4 addresses) nor `:` (the top-level argument separator). The `is_list` parser plumbing preserves repeated tokens as an opaque vector, so each extension is free to pick whatever inner separator reads best for its data; `@` is a convention for AUN, not a framework rule.

One embedded colon is rejoined automatically: a Windows drive letter in a value, such as `map-file=C:\Users\me\aun-map.json` (or with forward slashes). The parser tears it at the drive colon and then puts it back when a `key=value`'s value is a single letter and the next token begins with `\` or `/` -- so a map file path on Windows needs no quoting. Any *other* value that must contain a `:` (a URL, say) still has to be double-quoted, e.g. `key="scheme://host:port"`; a `//` continuation is treated as a split URL, not a drive path.

In preset files, `map` and `subnet` are JSON arrays whose items are objects of the entry's parts, the form the Configurator writes, or the strings the command line takes:

```json
"parameters": {
  "port": "32768",
  "map": [
    {"net": 0, "station": 254, "host": "127.0.0.1", "port": 32769},
    {"station": 253, "host": "127.0.0.1", "port": 32770},
    "0.252@127.0.0.1@32771"
  ],
  "subnet": [{"net": 128, "address": "192.168.5.0/24"}]
}
```

A peer's parts are `net` (optional, net 0 when absent), `station`, `host` and `port`; a subnet rule's are `net` and `address`. The manifest declares them (`fields`, with the `item_format` `{net}.{station}@{host}@{port}` or `{net}@{address}`; see [peripheral-extension-framework.md](peripheral-extension-framework.md#extension-manifest)), so the Configurator edits a peer the way the Network sidebar does, in the same words: the sidebar's editors and the manifest's fields take their labels and descriptions from one place (`AunTerms.hpp`). The extension receives every item as its string form. A single string (`"map": "0.254@127.0.0.1@32769"`) is normalised to a one-element list at load time. `resolve-preset` writes each item back in the form given, and locates a bad field of an object item at the field, e.g. `/econet/transport/parameters/map/1/station`.

### Local Econet net number (`--aun net=N`)

The `net` parameter (default `0`, valid range `0..255`, the full Econet net byte) declares which Econet net number this station belongs to. AUN does not enforce a flat-net topology — each station's per-station peer table *is* its routing table, and there's no central authority assigning nets — so a station that wants to participate in a multi-net deployment must self-declare which net it's on.

```
--aun port=32768:net=3
```

The whole 0..255 range is addressable: a guest can address any net, and the RISC OS AUNMap convention uses high net numbers (128 and above) for IP-mapped subnets. Beebium does no bit-7 offset translation (unlike BeebEm's `MASSAGENETS`); a guest addressing net 128 goes out as net 128. An out-of-range or malformed value is refused when the configuration is read (exit 64 on the command line, 78 from a preset); passing nothing is equivalent to `net=0`.

**Net 0 semantics.** BBC software addresses local-segment peers with `dest_net=0` ("this segment, don't route") on the wire, regardless of what net number the segment actually carries. `AunBackend` translates `dest_net=0` to the configured `local_net` before consulting the peer table, and on the receive side translates `src_net == local_net` back to `0` so the BBC sees frames in the form it expects. Cross-net frames (different absolute nets) pass through both translations unchanged. This means:

- `--aun net=0` is the default and is fully wire-compatible with any AUN peer that uses the flat-cloud convention.
- `--aun net=N` (non-zero) is useful for testing multi-net scenarios locally and for participating in deployments where a bridge has assigned a non-zero net to this segment (see "Connecting to a PiEconetBridge").
- Map entries (whether operator-configured via `map=`, the map file, or auto-discovered via mDNS) can use any net 0..255; only the `dest_net=0` BBC convention triggers the translation.

### AUN peer discovery via mDNS

Beebium publishes a `_aun._udp` DNS-SD announcement when its AUN transport binds, and subscribes to the same service type on the LAN (both are governed by `discovery=`; see "Discovery mode"). Discovered peers are added to the routing table automatically as `Discovered` entries; operator sources always take precedence — a discovered announcement that claims an `(net, stn)` an operator source already holds is recorded but shadowed, not routed.

The announcement's instance name is `Beebium <net>.<station>` (the platform may append " (2)" on a name clash), and its TXT record carries `version=1`, `net`, `station`, `port`, `impl=beebium`, `impl-version`, `impl-identity` (the machine's UUID, the same one its `_beebium._tcp` announcement carries) and `since` (the Unix time, in seconds, at which this machine claimed its number, used to order a collision; see "Station-number collisions"). The schema, the rationale for the vendor-neutral service type, and the choice of `net=` as a mandatory field are documented in [`docs/discussion/aun-mdns-peer-discovery.md`](discussion/aun-mdns-peer-discovery.md). Other AUN implementations (BeebEm, PiEconetBridge, real Acorn hardware) are explicitly invited to adopt the same schema; nothing in it is Beebium-specific.

This means **Beebium-to-Beebium AUN works with no `map=` configuration on the same LAN**: launch two servers with `--aun port=32768 --station 1` and `--aun port=32769 --station 254` (or `port=0` for both) and they'll find each other within a couple of seconds (`mDNS resolve + getaddrinfo` round-trip).

**Platform support:**

- macOS — Bonjour (`dns_sd.h`): both advertises and browses.
- Linux — `AvahiAdvertiser` and `AvahiBrowser` (libavahi-client, loaded at runtime with `dlopen`), so a Linux server both publishes and discovers `_aun._udp` peers. Requires a running `avahi-daemon`; where Avahi is absent the advertiser publishes nothing (and says why, below) and the browser is unavailable.
- Windows — publishes and discovers, with a provider chosen at run time:
  - **Apple Bonjour** (`dnssd.dll`) when it is installed (iTunes, Adobe apps, etc. bundle it). Bonjour takes over the mDNS responder (UDP 5353), so where present it is preferred; it exposes the same `dns_sd.h` API the macOS advertiser/browser use, resolved at run time via `GetProcAddress` (no Bonjour SDK needed to build).
  - **Native `windns.h`** (`DnsServiceRegister` / `DnsServiceBrowse` / `DnsServiceResolve`) otherwise. Requires Windows 10 1903+; always present, so there is always a provider.

  Note: on a machine with Bonjour installed the native path may be unable to register (Bonjour owns 5353), which is exactly why the Bonjour provider is preferred when available.

**What the advertiser says.** Every announcement, the AUN transport's `_aun._udp` and the machine's own `_beebium._tcp` (with `--advertise`), reports on the server's stderr, one line per event: `mdns: advertising "Beebium 0.254" as _aun._udp on port 32768` when the registration completes, under the name the responder registered (after any rename on a clash, the line then ending `, in place of "<old name>"`, as it also does on a re-announce under a new station number); `mdns: no longer advertising "Beebium 0.254" as _aun._udp` when it is withdrawn; and `mdns: cannot advertise "Beebium 0.254" as _aun._udp: <reason>` when it cannot be made, the reason naming what is missing (`avahi client library not found`, `avahi-daemon not running`, `bonjour not available`) or the responder's error. The transport keeps working for mapped peers either way. `BEEBIUM_MDNS_TRACE=1` still traces the Windows native provider's state machine in more detail.

**Implementation rule — shutting down a DNS-SD event thread (`DNSServiceRef` lifetime).** The Bonjour advertiser and browser each run a background thread that drives `DNSServiceProcessResult` on a `DNSServiceRef`, waiting in `select()` on `DNSServiceRefSockFD` with a short timeout and a `running_` flag. A `DNSServiceRef` must **never** be passed to `DNSServiceRefDeallocate` while another thread is inside a DNS-SD call on it: dnssd forbids it, and on recent macOS (26 Tahoe) libdispatch turns the violation into an immediate process abort — `EXC_BREAKPOINT` with `"API MISUSE: Resurrection of an object"` — whereas macOS 14 tolerated the same race. So the advertiser's `withdraw()` and the browser's `stop()` always **clear `running_`, join the event thread, and only then call `DNSServiceRefDeallocate`** (`BonjourAdvertiser.cpp`, `BonjourBrowser.cpp`). The select-with-timeout loop makes the join prompt. This matters because `start()` restarts by withdrawing the running registration first, so every re-announce — notably the AUN re-publish on a runtime station change (see "Changing the station number at runtime" below) — exercises this teardown on a running advertiser. The Avahi provider gets the same guarantee for free (`avahi_threaded_poll_stop` joins its poll thread before any object it uses is freed); the Windows native provider has no such owned thread (teardown waits on completion callbacks instead). Regression cover: the `[advertiser][stress]` and `[browser][stress]` cases hammer the restart path and are clean under TSan (they abort under TSan with the deallocate-before-join ordering) — see issue #155.

**Responder saturation under many simultaneous processes (issue #164).** The system mDNS responder (`mDNSResponder` on macOS, `avahi-daemon` on Linux, Bonjour or the native stack on Windows) is a shared, finite resource. When many processes browse and register at once — several emulators launched together, or a machine running the real-responder test binaries in parallel — it can saturate: discovery events are then delayed by up to a minute, after which it recovers on its own with no intervention. For users this means launching many machines in quick succession can leave them slow to see one another for a short while; they find each other once the burst settles. The real-responder tests guard against this directly — a cross-process serial lock (`tests/mdns_serial_guard.hpp`, the same `flock`/`LockFileEx` primitive as `platform::with_locked_file`) makes their `[.mdns]`, `[.mdns-bench]`, `[advertiser][stress]` and `[browser][stress]` cases queue rather than stampede, so running several of those binaries at once no longer produces spurious discovery-timeout failures. The symptom that led here was uniform, timeout-shaped discovery failures across unrelated paths that escalated with concurrent load and cleared after an idle pause — the signature of responder exhaustion, not a race in Beebium's code. The heaviest churner — the 50-peer auto-station benchmark — is not in the ordinary `[.mdns]` batch; it carries its own opt-in `[.mdns-bench]` tag and is run deliberately, so the regression batch runs only the lighter 10-peer case.

**Future improvements:**

- A future DSCP (Discovery Service Coordination Protocol, name TBD) layer on top of mDNS could let peers negotiate richer capability information — e.g. supported AUN extensions, machine model, fileserver hosting status — without requiring every consumer to talk gRPC. mDNS shipped first because it's independently useful; DSCP is the natural next step if richer per-peer metadata is wanted (see `docs/discussion/dynamic-station-config-protocol.md`).
- Bridge-as-bridge announcements via a separate `_acorn-bridge._udp` service type, once Beebium grows a machine type with two ADLCs (the Acorn Econet Bridge). This is reserved but not implemented; only `_aun._udp` is published today.

### Peer provenance and precedence

The peer table lives in the AUN transport extension (`AunPeerSet`, not the backend), which keeps a single entry per source for each `(net, stn)` and resolves one winner by a fixed precedence, highest first:

| Provenance | Source | Sidebar caption |
|------------|--------|-----------------|
| `Api` | `AunService.AddPeer` at runtime (`bbc.transport[Aun].add_peer`, `Aun.addPeer`) | `API` |
| `Launch` | `--aun map=` / `subnet=` on the command line, or the preset's equivalents | `launch` |
| `MapFile` | the per-user `aun-map.json` | `map file` |
| `Discovered` | an `_aun._udp` mDNS announcement | `mDNS` |
| `Subnet` | derived from a `subnets` rule (an inbound identification or an outbound guess) | `subnet` |

An explicit instruction for this process beats one for this launch, which beats the standing map file, which beats what the network discovered, which beats a subnet convention. `Discovered` outranks `Subnet` on purpose: a Beebium at `192.168.1.40` advertising station 40 on port 40001 must not be sent packets at the convention's port 32768. Because each source keeps its own entry, removing the winner falls back to the next source still present rather than dropping the station — removing an `Api` peer for an `(net, stn)` a discovered announcement also names reveals the discovered one. Peer edits (`AddPeer`/`RemovePeer`/`SetConnected`) apply whether or not the socket is up yet; entries added before the transport binds survive until it does, and the `Api` layer persists across the backend being re-created (`EconetService.DisableEconet` / `EnableEconet`).

A discovered announcement for an `(net, stn)` the map file pins to a *different* endpoint is a conflict worth seeing: the file wins the routing, and the disagreement is surfaced through the station-collision report (the sidebar line, `aun_station_collision_count`) as *"station N.S is pinned by the map file; ignored a discovered advertisement at `<ip:port>`"*. It clears when that announcement withdraws or when the file is edited to agree.

### The AUN map file (`aun-map.json`)

The machines that do not announce themselves — a RISC OS box, a PiEconetBridge, a BeebEm instance, real Acorn hardware — go in a per-user JSON file that every Beebium instance on the host reads. It is the standing part of the AUN world; `map=`, `AddPeer` and discovery cover the rest.

**Location and overrides.** `<per-user Beebium directory>/aun-map.json` (macOS `~/Library/Application Support/Beebium/`, Windows `%APPDATA%\Beebium\`, Linux `$XDG_CONFIG_HOME/beebium/` or `~/.config/beebium/`) — the per-user directory that also holds the `presets/` directory ([deployment.md](deployment.md)). The path is chosen in this order: `--aun map-file=<path>` for one launch, then `BEEBIUM_AUN_MAP_FILEPATH=<path>` from the environment, then the per-user default; `--aun map-file=none` disables the file (hermetic runs and tests use this). `report-aun-map-filepath` prints the path in effect. A missing file is not an error — it is an empty map.

**Format.** A JSON object with two optional arrays:

```json
{
  "peers": [
    {"net": 0, "station": 254, "host": "192.168.1.10", "port": 32768,
     "label": "PiEconetBridge file server"},
    {"net": 0, "station": 41, "host": "risc-pc.local", "port": 32768}
  ],
  "subnets": [
    {"net": 128, "subnet": "192.168.5.0/24", "label": "RISC OS convention"}
  ]
}
```

- `peers[]`: `net` (0..255), `station` (1..254), `host` (an IPv4 literal or a DNS name), `port` (1..65535), optional `label`. One entry per `(net, station)`; a duplicate is a load error naming both. A host is resolved when the file is loaded and on every reload; a name that does not resolve keeps its entry, shown as unreachable rather than routed. Resolution never runs on the emulation thread, and a name that takes too long (3 s) is treated as unresolved for that pass and retried on the next reload.
- `subnets[]`: `net` (0..255), `subnet` (`a.b.c.0/24`), optional `label`; one entry per net. This is the RISC OS `AUNMap` convention — "net N is this /24, the station is the last octet, the port is 32768". Both halves follow from one entry, with no switch to take one without the other: **inbound**, a datagram from an unknown sender inside the `/24` on port 32768 is accepted as net N station x (instead of being dropped); **outbound**, a frame for N.x with no explicit peer is sent to the `/24`'s x:32768. A guessed route is recorded as a `Subnet` peer (so it shows in the sidebar and resolves directly afterwards) and logged as a guess under `BEEBIUM_AUN_TRACE`. Only `/24` is supported — it is the one net-level mapping with a unique endpoint per station. A subnet rule can also be given for one launch with `--aun subnet=net@a.b.c.0/24`.

Unknown keys are ignored (so a newer Beebium's file is not damaged by an older one), and a malformed file is reported with a position (a byte offset for bad JSON, the `peers[i]`/`subnets[i]` entry for a bad field) while the transport still comes up, keeping the previous entries.

**Reload.** Each instance polls the file's modification time on its own timer (every 2.5 s, off the emulation thread) whenever a map file is in force — independent of the discovery mode, so `discovery=off` and `announce` reload too (#165), which is where the map file matters most — and reloads on change, replacing only the `MapFile` and `Subnet` state — `Api`, `Launch` and `Discovered` are untouched — so a hand, subcommand or GUI edit reaches every running instance within a few seconds with no restart and no Break. `AunService.ReloadMap` forces a reload; `AunService.GetStatus` reports the file path on the server's host (`map_file_path`), its entry count (`map_file_entry_count`) and the last load error (`map_file_error`). The full design is in [`docs/discussion/aun-peer-map-file.md`](discussion/aun-peer-map-file.md).

**Command-line subcommands.** Every server binary edits the map file without starting a machine; each takes `--map-file <path>` to name a file other than the one `report-aun-map-filepath` reports:

| Subcommand | Effect |
|---|---|
| `report-aun-map-filepath` | Print the path in effect (after `--map-file` and `BEEBIUM_AUN_MAP_FILEPATH`). |
| `create-aun-map` | Write a template with one example peer and one example subnet; refuses to overwrite an existing file. |
| `show-aun-map` | List the peers and subnets with labels and host resolution (honours the global `--format`). |
| `add-aun-peer <net.stn> <host> <port> [--label <text>]` | Add or replace the `peers[]` entry for `net.stn`. |
| `remove-aun-peer <net.stn>` | Remove a peer. |
| `add-aun-subnet <net> <a.b.c.0/24> [--label <text>]` | Add or replace the subnet rule for `net`. |
| `remove-aun-subnet <net>` | Remove a subnet rule. |

```bash
beebium-model-b add-aun-peer 1.254 192.168.1.10 32768 --label "PiEconetBridge file server"
beebium-model-b show-aun-map
```

A running instance picks the change up on its next reload. To bring a BeebEm `Econet.cfg` / `AUNMap` setup across once, see "Address Mapping (BeebEm Style)" below.

#### Editing the map from the Network sidebar

The Network sidebar edits the map file directly, so a GUI with no JSON gives the same standing world as a hand-edited `aun-map.json`. The panel is a **Peers** list, a **Subnet rules** list, and a line for the map file itself.

The **Peers** list shows one row per station: `net.stn  ip:port` as the primary line, the provenance (`map file`, `launch`, `API`, `mDNS` or `subnet`) as a right-aligned caption, and, for a `map file` entry, its label beneath; an unreachable map-file or launch peer (a host that did not resolve) is flagged. The list title carries the row count — "Peers (3)" — and an information affordance explains what the list is. The list's own add control opens a form for a new peer. Only `map file` rows are editable and removable in place; editing opens a prefilled editor, with the `net.station` fixed because it identifies the entry. Rows of the other provenances are read-only, but each offers a **Save to map file** action that opens the *same* form as add, prefilled with that row's endpoint, so the user can adjust it and confirm; on an mDNS-discovered Beebium peer the ephemeral-port warning sits on the port field of that form, where it matters, rather than on the row. The **Subnet rules** list works the same way, with add/edit/remove over the file's `subnets`.

Every form field is written for a newcomer — "Econet net", "Econet station", "AUN host (IP address or name)", "AUN UDP port", "Remark" — and carries an information affordance explaining it (that net 0 means this machine's own network, that the station is 1–254, that a host name is resolved on the server's host, that 32768 is the AUN convention). An empty net is net 0. The subnet form reads the same way. The net, station, host and port fields, and the subnet form's net and subnet, take their words from `AunTerms.hpp`, as the transport's `map` and `subnet` fields do, so the Configurator and the sidebar say the same.

The map file is shown as a file reference named **Shared AUN map** (the one file every instance on the host reads; its actual path is in the tooltip and in Reveal/Copy Path), with a state on its own line beneath — "loaded", "not found" (the file does not exist yet, or the map is disabled), or the load error — and a **Reload** action; the renderer adds its own "Reveal in Finder" (only when the server shares this host's filesystem; see [`docs/frontend-local-server-gating.md`](frontend-local-server-gating.md)) and "Copy Path". A failed edit is reported by a single error indicator naming the offending field.

Every edit writes the file atomically and reloads at once, so the change is in force immediately and reaches every other running instance on its next reload (§ Reload) — the reload re-pushes the panel, so a peer added in one window's sidebar appears in another's within a poll interval with no Reload needed. All of this is also available headless through `AunService` (`AddMapPeer`/`RemoveMapPeer`/`AddMapSubnet`/`RemoveMapSubnet`/`ReloadMap`/`ListMap`) and the map-file subcommands above, so scripts and the sidebar share one code path. The two list controls and the file reference are generic Extension-UI primitives (`EditableList` and `FileReference`); see [`docs/discussion/extension-ui-architecture.md`](discussion/extension-ui-architecture.md).

### Changing the station number at runtime

The station number can be changed while the machine runs (the Network sidebar's pencil edit, or `EconetService.SetStationId`). The guest only re-reads the number from `&FE18` on the next Break, so the change takes effect a Break later; until then `EconetService` status reports it as pending (`station_id` is the configured number, `station_in_force` the one the guest is using, and `WatchEconetStatus` pushes when the guest adopts it); but the AUN transport reacts immediately, because its advertised and self-filtered identity would otherwise stay fixed at the value it bound with. On a station change the transport stamps a fresh `since`, re-publishes its `_aun._udp` announcement with the new station (the instance name embeds the station, so this withdraws the old name and publishes the new one), and updates the subscriber's self-filter so this machine now treats its *old* station number as just another peer (#68). The subscriber also rebuilds its discovered state from every announcement it has seen, because mDNS delivers each announcement only once: a machine already announcing the old number is adopted as a peer, and one already on the new number becomes a collision (#148).

### Station-number collisions (first live station wins)

Two stations must not share a number. If a discovered announcement claims an `(net, stn)` that a **different, still-live** discovered station already holds, Beebium refuses it rather than repointing the routing table at the newcomer: the incumbent keeps the number, the newcomer is not adopted, and the collision is recorded. A withdrawal of the refused announcement removes nothing (it never owned the entry), so the incumbent is never orphaned. A re-advertisement from the *same* station (an interface change, or a new ephemeral port) is not a collision and updates its endpoint in place. Collisions are logged under `BEEBIUM_AUN_TRACE` (each raise and each clear) and surfaced on `EconetService` status as `aun_station_collision_count` / `aun_last_station_collision`, which `WatchEconetStatus` streams. A machine watching two others fight over a number sees *"station N.S already held by `<incumbent ip:port>`; rejected advertisement from `<ip:port>`"*.

The report describes the collisions **currently in effect**, not a running total: `aun_station_collision_count` is how many are live right now and `aun_last_station_collision` the most recent still live (empty when none). A collision clears by itself — and the count drops, streamed to the sidebar — when the colliding advertisement is withdrawn, when it re-announces under a different number, when it is adopted because the incumbent went away, or (for an own-number collision) when this machine changes its own number. So the warning appears exactly while a conflict is live and disappears once it is resolved, with no client-side timer. The set is re-evaluated on every discovery add/remove, on the same-host liveness sweep, and on a station change. Collision reporting needs the transport to browse (`discovery=on` or `browse`).

**A claim on this machine's own number** is reported too, rather than silently ignored. Our own announcement, which Bonjour reflects back to us (possibly renamed), is recognised by its `impl-identity` TXT record and skipped. A machine never yields its own number, so there is nothing to adopt; the collision clears when the other instance stops claiming the number or when this machine moves off it. First-live-wins puts the two machines in different situations, so the warning each operator sees differs by who claimed first (#147) — decided from the `since` stamp both advertise; a tie breaks on `impl-identity` (the smaller is the incumbent), and a claimant with no `since` (another implementation) is taken as the incumbent. The machine that claimed **first** (the incumbent) is told *"Another machine at `<ip:port>` tried to claim station N.S and was rejected."* — it keeps the number and need do nothing. The machine that claimed **later** (the newcomer) is told *"Station N.S is already in use by `<ip:port>`. Change this machine's station number in the Station field above; the new number takes effect at the next Break."* — it is unreachable until renumbered. On a station change the roles are re-evaluated.

A refused advertisement is not thrown away: it is parked, and **adopted automatically once the number frees** — when the incumbent's announcement is withdrawn, or (for a same-host peer) when the liveness sweep reaps its port. The most recent parked advertisement for a number wins. So a station that crashed and relaunched — its stale registration lingering, causing the relaunch to be refused as a collision — becomes reachable as soon as the stale one is removed or reaped, with no manual intervention. A parked advertisement withdrawn before the number frees is simply dropped. The preventive half — choosing a free number before announcing — is `--station auto`, next.

### Choosing a free station number at launch (`--station auto`, issue #67)

`--station auto` (or `auto:<lo>-<hi>`, both 1..254, default range 1-253), or a preset's `"econet": {"station": "auto"}` (or `"auto:<lo>-<hi>"`), makes the transport pick a free number at launch instead of colliding and renumbering afterwards — the renumber that triggered #68, #148 and #155. It is resolved before the machine runs and before the Econet socket is enabled, so the guest reads its final number at its first boot with no Break. A later `--station` on the command line overrides a preset's. Only AUN implements this: Piconet bridges a real wire with no announcements to consult and rejects `auto`, as does `--aun port=none` and a machine with no transport at all; each is a launch error. The chosen number becomes the socket's real station number, so status, the sidebar and the announcement all show it, and the launch log notes it as `(auto-assigned)`. The bundled `model-b-disc-aun-auto` preset uses it.

With the default `discovery=on`, the transport binds its socket and brings up its permanent announcer and subscriber at a provisional number — the first number, from the search start, not held by a map-file or launch `map=` peer — and keeps that claim announced while it browses `_aun._udp` (#160: the same announcer and subscriber stay up for the session, so nothing is torn down on the launch path). The numbers counted as *in use* are the discovered announcements on this net, the map-file peers and the launch `map=` entries — not subnet-derived guesses, which are conventions rather than claimed stations. If a peer that claimed first (by the #147 `since`/identity ordering) is found on the claimed number, this instance climbs to the next free number and re-announces there; keeping the announcement up throughout is what lets instances started together discover one another and settle on distinct numbers. If the whole range is in use it configures the range's first number and reports it on stderr rather than failing the launch. How the other discovery modes change this is under "Discovery mode".

**Spacing re-use (issue #161).** Rather than always taking the lowest free number -- which hands a new machine a number another just vacated -- the search starts one past the last number this host allocated and wraps at the top, so re-use is spread across the range. The last-allocated number is a small per-user, per-host hint file, `aun-auto-next`, beside `aun-map.json` (overridable by `BEEBIUM_AUN_AUTO_STATE_FILEPATH`; `none` disables it, restoring plain lowest-free). It is only a hint for spacing launches on one host -- the mDNS claim under the #147 ordering stays the arbiter for same-instant and cross-host races -- and it can never fail a launch: any error (missing directory, corrupt contents, a lock held beyond 300 ms) falls back to lowest-free with one line on stderr. A short exclusive lock on `aun-auto-next.lock` (`flock` on POSIX, `LockFileEx` on Windows) serialises the read-advance-write; it is held only for that, never across the browse.

**Timing and where it runs.** Selection runs on the launch path, never the emulation thread, and *after* the gRPC server is listening and has printed its port — so a front-end's port-wait never times out on it, and the status stream shows Econet as not-yet-enabled while it proceeds; with `--wait=api` the first `Run` waits for it to finish. It is governed by three parameters (milliseconds), overridable for tests via the `BEEBIUM_AUN_AUTO_MIN_OBSERVE_MS`, `BEEBIUM_AUN_AUTO_QUIET_MS` and `BEEBIUM_AUN_AUTO_BUDGET_MS` environment variables: a minimum observation window before settling on a number (default 1500, so a pre-existing peer is discovered first), a quiet period after the last move (default 600), and a hard budget (default 4000). Build-time boots — `capture-screenshot` and preset generation — take the range's first number immediately with no browse, no announce and no hint file, so they stay deterministic and never touch the LAN.

**Reliability (read this).** A **staggered** launch — clients started a second or more apart, the usual case — is reliable: each later instance discovers the earlier ones' continuous claims and steps past them. A **same-instant** launch (several clients in the very same moment) is **best-effort**: real mDNS discovery is not guaranteed to be symmetric within the budget, so two instances can momentarily settle on one number. That residual clash is not silent — it surfaces as the ordinary station-number collision (the #147 sidebar warning and `aun_station_collision_count`), and the fix is the same as for any collision: renumber one. Lengthening `BEEBIUM_AUN_AUTO_MIN_OBSERVE_MS` narrows the window at the cost of a slower launch.

### Discovery mode (`--aun discovery=`, issue #158)

By default the AUN transport both **announces** itself on `_aun._udp` and **browses** for peers. `--aun discovery=<mode>` (or the `discovery` key in a preset's `econet.transport.parameters`) narrows that, for a LAN with stations you do not want adopted, for a deterministic scripted setup using only `map=`/the map file, or for running unrelated Beebium networks on one LAN:

| mode | announce | browse | effect |
|---|---|---|---|
| `on` (default) | yes | yes | announce and adopt discovered peers |
| `announce` | yes | no | publish our record; adopt nothing from the network |
| `browse` | no | yes | adopt discovered peers; publish nothing |
| `off` | no | no | neither; only `map=` / the map file / `AddPeer` populate the table |

Consequences, all following from "do we browse?":
- **Collision reporting and parked adoption need us to browse**, so they are active only in `on` and `browse`; in `announce` and `off` an own-number clash is silent (we never see the claimant).
- **Automatic station selection** (`--station auto`, #67/#161): with `off` it uses only the map file, launch `map=` entries and the per-host hint, with no claim and no observation delay (it resolves immediately); `announce` behaves as `off` for the in-use set (we cannot see others) but still records the hint and publishes the chosen number afterward; `browse` observes for the usual window, then takes the lowest free number counting what it saw, but does not claim, so a **same-instant race is not arbitrated** (two browse-only clients launched together can pick the same number, which then surfaces as an ordinary collision).
- **The map-file poll rides on the browse sweep**, so in `announce` and `off` the map file is read at launch and on an explicit reload or edit, not when another process changes it. `map-file=` itself is independent of the mode.
- The sidebar (`AunUi`) shows "Discovery: `<mode>`" on one line when it is not `on`; `AunService.GetStatus` reports it in `discovery_mode` (and the Python and TypeScript clients expose it).
- An invalid value is a launch error naming the four choices.

### `FourWayHandshake` is always in the path

All three backends operate behind the `FourWayHandshake` decorator (the server always enables the Econet socket with `aun_mode = true`). Econet's wire protocol is a four-way handshake (scout / scout-ack / data / data-ack). AUN's UDP protocol is two-way (Unicast / Ack). Even Piconet is *atomic* from the host's perspective — the firmware completes the wire handshake before reporting the result. `FourWayHandshake` synthesises the missing scout-ack locally so the NFS ROM sees the timing it expects regardless of the transport underneath. The final ack is synthesised for AUN after a short wait, but not for a backend that reports delivery (`NetworkBackend::reports_delivery()`, true for Piconet): there the guest hears the real outcome of each frame, matched by `NetworkFrame::handle`, and nothing before it (#398).

**A request the guest does not take in time.** A delivery the guest has not finished within the 250 ms watchdog is abandoned, but the packet is kept: `FourWayHandshake` offers it again when the guest is idle, for 20 seconds from its arrival (`HELD_UNICAST_TTL`), about as long as a client on a real Econet goes on trying a busy server. This applies on every transport, because the sender may believe its packet arrived and never repeat it: a Piconet has already acknowledged it on the wire, and a Beebium sending over AUN gives its own guest an acknowledgement 5 ms after the data (`FINAL_ACK_TIMEOUT`) whether or not one has come. The Level 3 File Server regularly misses a request that arrives just after it has answered a save that replaced a file.

The packet is offered again at once, and after that each time its age has doubled, and other packets go before it unless they come from the same station to the same port: packets for ports nothing listens on also get this far, and the guest ignores them each time. An AUN peer that does repeat an unacknowledged packet is recognised by the packet's handle and its station: the repeat brings the next offer of the held packet forward rather than adding a second one, and the request is acknowledged, with that handle, when the guest has taken it. A repeat that comes later still is acknowledged without the guest. A peer that repeats a packet under a new handle cannot be told from one sending the same thing twice, so the guest may be given both. The guest need not be slow for 250 ms to miss one: the ADLC's receive FIFO holds three bytes, and a guest that finds it overrun throws the frame away. `BEEBIUM_PICONET_TRACE` records each of these events (see [`cli.md`](cli.md)).

### When to use which

- **Other Beebium emulators on the same host or LAN:** `AunBackend`. mDNS discovery handles the peer-table population automatically (no manual `--aun map=` needed) on all three platforms (macOS, Windows, Linux); fall back to explicit `map=` (with `discovery=off` for a fully deterministic table) for hermetic test runs, for hosts without a working mDNS responder installed, or for WAN deployments.
- **A real BBC, Acorn fileserver, or other Econet peripheral:** `PiconetBackend` with a Piconet device on the wire. The wire's clock generator and termination must be present (the Piconet is a participant, not a clock source).
- **Testing only:** `TestBackend` (or the test fakes `MockPiconetSerial`, `FakePiconetDevice`, `FakePiconetDeviceOnPty`, `AunBridgePiconetDevice` in `tests/piconet/`). The Piconet integration's test stack is described in `docs/discussion/piconet-feasibility.md` ("Testing Strategy" section).

### Connecting to a PiEconetBridge

[PiEconetBridge](https://github.com/cr12925/PiEconetBridge) speaks AUN, so a Beebium station reaches a bridge, and the fileservers and wire stations behind it, through `AunBackend`. This is the arrangement the opt-in `PiEconetBridge recipe` workflow (`.github/workflows/pieb-bridge-recipe.yml`, run by hand or weekly, Linux only) runs against a real bridge (`integration_tests/pieb-aun/tests/test_bridge_recipe.py`): a fileserver on 1.254 behind the bridge, and Beebium as station 80 on net 2.

**Every net number in a PiEconetBridge configuration must be non-zero.** The bridge decides for itself when to present net 0 to a given medium. So the bridge knows the Beebium segment by a non-zero net (2 here), and Beebium declares the same net with `--aun net=2`; inbound frames for net 2 are presented to the guest as net 0, its own segment.

On the bridge, in `econet-hpbridge.cfg`, map Beebium's station to the host and port Beebium listens on, and expose the fileserver over AUN:

```
FILESERVER ON 1.254 PATH /path/to/filestore
AUN MAP HOST 2.80 ON <beebium-host> PORT 32768 NONE
EXPOSE HOST 1.254 ON PORT *:32768
```

`EXPOSE` lines must come last; upstream's parser requires it. `NONE` leaves acknowledgement to Beebium; upstream's `AUTOACK` has the bridge acknowledge Beebium's data frames itself.

On the Beebium side, declare the net and station the bridge expects, and map the fileserver to the bridge:

```bash
beebium-model-b --station 80 \
    --aun net=2:port=32768:map=1.254@<bridge-ip>@32768 \
    --sideways slot=9:type=rom:image=acorn-anfs_4_18.rom
```

`map=` takes the bridge's IPv4 address or DNS name. Then, at the BBC prompt, `*NET` and `*I AM 1.254 SYST` log in, and `*CAT` lists the fileserver's disc. If the map entry is missing, the login fails with the filing system's no-reply error: "No reply" from NFS 3.34, "Station 1.254 not present" from ANFS 4.18.

The bridge matches Beebium's datagrams against its `AUN MAP HOST` line by source address and port, so the path between them must not rewrite either. Two consequences:

- **Bridge and Beebium on one host** cannot both bind 32768. Give Beebium another port (`--aun port=40080`) and put the same port in the bridge's `AUN MAP HOST` line; the bridge stays on 32768.
- **A bridge in a container** must share a network with Beebium without a port forwarder between them: host networking (`--network host`) on a Linux host, or, under Docker Desktop, Beebium running in a Linux container on the same host network. Docker Desktop's port forwarder rewrites UDP source endpoints, so a native macOS or Windows Beebium reaching a containerised bridge through a published port matches no static map entry; `integration_tests/pieb-aun/` works around that with a `DYNAMIC` net, at the cost of a bridge-assigned station number.

`docker/pieconetbridge/run-recipe.sh` builds a wire-free bridge image (no Pi, HAT or kernel module; pinned upstream commit) and starts it with this configuration (`run-recipe.sh start`), taking Beebium's host and port from `BEEBIUM_HOST` and `BEEBIUM_AUN_PORT` (defaults `127.0.0.1` and `32769`, a one-host setup) and the bridge's port from `BRIDGE_AUN_PORT` (default 32768). Its `render` command prints the configuration for a bridge you run yourself.

The `map=` entry above can instead be a standing `peers` entry in `aun-map.json`, shared by every Beebium instance on the host, so the bridge is mapped once rather than on every launch:

```json
{"peers": [{"net": 1, "station": 254, "host": "<bridge-host>", "port": 32768,
            "label": "PiEconetBridge file server"}]}
```

(or `add-aun-peer 1.254 <bridge-host> 32768 --label "PiEconetBridge file server"`), then launch with just `--aun net=2:port=32768` (the station and sideways ROM as above). See "The AUN map file" above.

### Background: known gaps

`PiconetBackend` does not support **inbound immediate operations other than MachinePeek** — the firmware's host-driven REPLY path was abandoned upstream and Piconet handles MachinePeek inline with a canned response. Standard fileserver and printer traffic is unaffected. Documented in detail in `docs/discussion/piconet-feasibility.md` ("Immediate Operations Limitation").

### Emulation speed and real-time peers

Beebium can run the emulated machine faster or slower than real time (the
Processor panel's speed control; `SystemService.SetSpeedMultiplier`). "Speed"
here is purely the ratio at which **emulated time** advances relative to **wall
time** — wall time itself never changes rate. A self-contained machine at 2x
simply experiences two seconds of its own time (CPU, VIA timers, the emulated
clock) per wall second, and is internally consistent; there is no problem.

Networking is the exception, because an Econet peer lives in **our** wall-clock
universe, and the guest's Econet protocol timing (the four-way handshake and its
timeouts, run by the NFS ROM on the emulated CPU) is therefore in **emulated**
time. The moment those two clocks diverge, the coupling can break — and whether
it does depends on the transport:

- **AUN** has no Econet line clock; it is UDP datagrams. The only coupling is
  soft: the guest's emulated-time protocol timeouts versus wall-clock UDP
  latency. A moderate speed-up merely tightens those timeouts in wall terms (a
  200ms emulated timeout is 100ms of wall at 2x — still vast next to LAN
  latency); it only bites at extreme speed, and then it fails *gracefully*
  ("Net Error", retry), not corruptingly. Slowdown is entirely benign. **AUN
  needs no gating.**

- **Piconet** bridges to a **real physical Econet with real stations running in
  real time**. The serial byte/baud mismatch between Beebium and the Piconet
  device is absorbed by buffering, but a byte buffer cannot re-pace
  *protocol-level* timing: the guest's emulated-time handshake has to interleave
  with real stations responding in wall time, and that coupling is immovable.
  Both directions break it, symmetrically — faster than 1x and the guest's own
  timeouts abandon real peers too soon; slower than 1x and real peers time the
  guest out. Only **exactly 1x** keeps both happy.

The policy follows from this: a transport declares whether it must run at real
time via `EconetTransportExtension::requires_real_time_pacing()` (AUN → `false`,
Piconet → `true`). When a transport that requires it is active and the speed is
not 1x, **that transport is gated** — it stops carrying traffic (the guest sees
a quiet network and recovers at 1x) rather than silently corrupting it. This is
enforced **server-side** (the server owns pacing and knows the active
transports), so programmatic clients are bound by it too, not just the GUI;
clients can observe the gating state and surface *why* a transport is paused.
Concretely: an `EconetSocket` carrying a real-time transport inserts a
`SpeedGate` decorator above the backend (alongside `FourWayHandshake`) that
severs the wire while gated, and the gating state is reported on
`GetEconetStatusResponse` (`requires_real_time`, `gated_by_speed`).

> **Dual-ADLC bridge note.** This gating is currently *socket-level*: one
> transport per `EconetSocket`, one `gated_by_speed` flag. The future
> Acorn-Econet-Bridge machine type would have two ADLCs / two transports, so the
> speed gating and the status fields exposing it will need to become
> per-transport. Revisit this design decision when that machine lands.

## Econet Transport Extensions

Beebium's transports are *extensions*, dispatched through the same machinery that handles peripheral extensions (acorn-rtc, acorn-scsi, etc.). The split between built-in and plugin extensions and the C++ class hierarchy that supports it:

- `Extension` (`src/core/include/beebium/extension/Extension.hpp`) — common base. Holds the manifest and instance config; provides `name()`, `description()`, `id()`, `label()`, `config_value()`. No lifecycle methods.
- `EconetTransportExtension : Extension` (`src/core/include/beebium/extension/EconetTransportExtension.hpp`) — the transport extension-point interface. Its virtual hooks:
  - `std::unique_ptr<NetworkBackend> create_backend(uint8_t station)` — produce the wire-side backend.
  - `void on_station_id_changed(uint8_t)` — propagate gRPC `SetStationId` updates to transports that need to inform a downstream device (Piconet's `SET_STATION` command).
  - `bool requires_real_time_pacing() const` — whether the transport must run at 1x (see "Emulation speed and real-time peers").
  - `std::optional<std::string> config_error() const` — validate the configuration at machine assembly, so a bad value (e.g. AUN's `discovery=`) is a launch error.
  - `AutoStationOutcome select_auto_station(econet::StationRange)` — choose a station for `--station auto`; the default reports it unsupported (AUN overrides it).
  
  A transport's client-facing RPCs (`AunService`, `PiconetService`) are not hosted as gRPC services; they are served over `ExtensionRpc` through `Extension::rpc_dispatchers()` (see "Routing a transport's typed RPCs").
- `PeripheralExtension : Extension` — the parallel base for hardware-port peripherals (1MHz bus, User VIA, Tube); lifecycle is `attaches_to / provides / init(ExtensionContext&) / shutdown`.

### Built-in vs plugin

Each extension is either compiled into the server (built-in) or loaded from an on-disk shared library at startup (plugin). A small registry table at `src/server/include/beebium/server/BuiltinExtensions.hpp` lists the built-in extensions (manifest + factory function); the same `--<cli-name>` dispatch resolves built-ins first and falls back to scanned plugin manifests.

| Extension | Kind | Lives in | Loaded from |
|---|---|---|---|
| `aun` (AUN UDP) | built-in | `src/extensions/aun/` | linked into `beebium-model-b` etc. |
| `host-serial` | built-in | `src/extensions/host-serial/` | linked into the server |
| `piconet` (USB-CDC bridge) | plugin | `src/extensions/piconet/` | `<extension-dir>/piconet/piconet.{so,dylib,dll}` + `manifest.json` |
| `acorn-65c02-coprocessor`, `acorn-65c102-coprocessor` (Tube), `acorn-scsi`, `acorn-rtc`, `scsi-hard-disc`, the serial plugins, `test-scratch-ram` | plugins | `src/extensions/<name>/` | loaded from the extension directory |

`list-extensions` lists what a server found; `describe-extension <name>` prints one extension's parameter schema.

### Manifest

Every extension carries a manifest declaring its CLI name, parameter schema, and `extension_kind` (`"peripheral"` or `"econet-transport"`). For plugin extensions the manifest is a `manifest.json` file alongside the shared library; for built-ins it's constructed programmatically in `BuiltinExtensions::entries()`. Example for the AUN built-in:

```json
{
  "name": "aun",
  "display_name": "AUN",
  "cli": "aun",
  "extension_kind": "econet-transport",
  "parameters": [
    {"key": "port", "type": "string", "label": "UDP port", "default": "32768",
     "description": "The UDP port this machine listens on for other AUN stations. ..."},
    {"key": "net", "type": "integer", "label": "Net number", "default": "0",
     "min": 0, "max": 255,
     "description": "The Econet net this machine is on. ..."},
    {"key": "map", "type": "string", "is_list": true, "label": "Peers",
     "description": "The stations this machine can reach over AUN, ...",
     "item_format": "{net}.{station}@{host}@{port}",
     "fields": [{"key": "net", "type": "integer", "default": "0", "min": 0, "max": 255},
                {"key": "station", "type": "integer", "required": true, "min": 1, "max": 254},
                {"key": "host", "type": "string", "required": true},
                {"key": "port", "type": "integer", "required": true, "min": 1, "max": 65535}]},
    {"key": "subnet", "type": "string", "is_list": true, "label": "Subnet rules",
     "description": "Econet nets that are whole IPv4 subnets, ...",
     "item_format": "{net}@{address}",
     "fields": [{"key": "net", "type": "integer", "required": true, "min": 1, "max": 255},
                {"key": "address", "type": "string", "required": true}]},
    {"key": "map-file", "type": "filepath", "label": "Map file",
     "default_from": "aun-map-file",
     "description": "The file of AUN stations shared by every Beebium instance on this computer, ..."},
    {"key": "discovery", "type": "string", "label": "Discovery", "default": "on",
     "choices": ["on", "announce", "browse", "off"],
     "description": "Whether this machine finds other Beebium machines on the local network, ..."}
  ]
}
```

(Abridged: the fields' labels and descriptions, and the choices' labels, are
left out; `describe-extension aun --json` gives them all.) The descriptions say
what each parameter is for; the command-line form of a list item is its
`item_format`, which `describe-extension aun` prints as `each item:`.

The CLI parser uses the manifest's CLI name (`cli` in `manifest.json`, `cli_name` in C++) to recognise `--aun ...`; the parameter schema drives validation of the colon-separated argument string. `parameters[*].is_list = true` accumulates repeated `key=value` tokens into a `std::vector<std::string>` of raw values; the parser does not tokenise their contents, so each extension picks whatever inner separator suits its data.

### Lifecycle

For an econet-transport extension the order is:

1. `ServerMain` parses CLI flags, building a list of `ExtensionInstance{name, config}` records.
2. Plugin manifests are scanned from the extension directory.
3. A preset's `econet.transport` and a command-line transport of the same kind are reconciled (`merge_preset_extensions`, #150).
4. The `EconetTransportRegistry` is populated by walking the instance list — entries whose manifest `extension_kind == "econet-transport"` are constructed (via `BuiltinExtensions::find()` for built-ins or `PluginLoader::load_extension()` for plugins), checked with `config_error()`, and added to the registry. This happens **before `machine.reset()`**.
5. `install_econet` queries the registry: if it holds a transport, it calls `transport->create_backend(station)` and hands the result to `EconetSocket::enable()` (a null backend — `port=none`, a failed bind — is replaced by a disconnected `TestBackend`). With no transport an internally-disconnected `TestBackend` is installed (NFS sees "No Clock"). For a fixed station this runs before `machine.reset()`, so the BBC's reset routine sees a configured ADLC; for `--station auto` it runs after the gRPC server has printed its port and `select_auto_station` has chosen the number, still before the machine runs.
6. The `ExtensionRpc` and `ExtensionUiService` services are given the transport registry and serve its transports directly — their `rpc_dispatchers()` and `ui()` — alongside the peripheral extensions.

The same code path serves both built-in (AUN) and plugin (Piconet) transports — the only difference is whether `BuiltinExtensions::find()` or `PluginLoader::load_extension()` constructs the instance.

### Network sidebar (macOS GUI)

The macOS frontend's Network sidebar (sidebar mode 8) is split into a transport-agnostic header and a per-transport panel. The split mirrors the architectural distinction between concerns common to every Econet transport (link state, station number) and concerns specific to one transport (AUN's UDP port and peer table; Piconet's USB device and firmware mode).

**Transport-agnostic header** (hardcoded SwiftUI in `NetworkModeView`, driven by `EconetService.GetEconetStatus`):

- **Connection** — "Connected" / "Disconnected", driven by `EconetService.GetEconetStatus.connected`. For AUN this reflects the cable-simulation state (toggled via the panel's Connect/Disconnect button); for Piconet it reflects `is_serial_open() && mode == LISTEN`. Same row, same widget, same meaning across transports — "is the BBC actually in two-way comms with the wire?"
- **Econet Station** — current station number with a pencil-edit affordance opening a popover (`SetStationId` via `EconetService`). Transport-agnostic.
- **Station collision** — "Station collision: …" with the server's description, shown while `aun_station_collision_count` is non-zero (see "Station-number collisions").
- **Speed-gating banner** — a yellow `exclamationmark.triangle` warning shown at the top of the panel when `GetEconetStatus.gated_by_speed` is true: the active transport requires real-time emulation (`requires_real_time`) but the emulation speed is not 1x, so its traffic has been severed (see "Emulation speed and real-time peers" above). The banner reuses the existing connection-error idiom and directs the user to the Processor panel to restore 1x speed. It is transport-agnostic — any transport reporting `requires_real_time` triggers it — but in practice only Piconet does.

**Per-transport panel** (server-pushed `View` rendered by `ExtensionPanelView`, driven by whichever transport extension is active):

- **AUN** (`AunUi`):
  - `Connect` / `Disconnect` Button — toggles `AunBackend::set_connected`. Label flips with the current state.
  - `Listening on UDP port N` Label, and "Discovery: `<mode>`" when discovery is not `on`.
  - **Peers** and **Subnet rules** lists and the **Shared AUN map** file reference — see "Editing the map from the Network sidebar".
  - With no backend (bind failed, `port=none`) the panel is a single line giving the reason.

- **Piconet** (`PiconetUi`):
  - Device path (`Device: /dev/tty.usbmodem...`, or `(unset)`), with an editor offering a port picker over the enumerated serial ports.
  - Indicator — "Piconet at `<path>`" (green) when the USB serial port is open; "Cannot open device: `<reason>`" (red) if an open failed; the discovery status when discovery found no usable device; "Adapter offline" (red) after a successful open followed by hot-unplug.
  - `Enable` / `Disable` Button — toggles the firmware between LISTEN and STOP while the serial port is open; otherwise a `Retry` Button re-runs discovery and, on success, brings the device up without restarting the machine.

The transport panel is rendered through the **Extension UI framework** (see [`docs/discussion/extension-ui-architecture.md`](discussion/extension-ui-architecture.md)). The framework streams a typed control tree from the server to the client; the macOS renderer walks the tree once per push and produces native widgets. Adding a control to the AUN or Piconet panel requires server-side code only — the macOS app needs no changes to surface a new control type that's already in the control vocabulary (`Label`, `Indicator`, `Toggle`, `Button`, `Choice`, `TextInput`, `Group`, `ModalEditor`, `EditableChoice`, `EditableList`, `FileReference`).

The sidebar's peer editing is over the map file. The per-process `Api` layer has no sidebar control; scripts manipulate it via `AunService.AddPeer` / `RemovePeer` / `SetConnected` / `ListPeers`.

A Piconet belongs to one server at a time: its serial port is opened exclusively, and a second server is told that it is in use by another program.

When the device is unplugged mid-session, Piconet transitions to the offline state; it does not reconnect by itself when the device returns, but `Retry` brings it back without a restart. Automatic re-attachment is discussed in [`docs/discussion/piconet-device-discovery.md`](discussion/piconet-device-discovery.md).

## Econet Across the Stack

How Econet is reached from a preset, over gRPC, and from the clients.

### Presets

A preset configures Econet with one `econet` object: a `station`, and a single `transport` naming the transport extension and carrying its parameters as a flat key/value map.

```json
{
  "econet": {
    "station": 5,
    "transport": {
      "name": "aun",
      "parameters": { "port": "32768", "map": "0.254@127.0.0.1@32769" }
    }
  }
}
```

```json
{
  "econet": {
    "station": 32,
    "transport": {
      "name": "piconet",
      "parameters": { "device_path": "/dev/tty.usbmodem101" }
    }
  }
}
```

- `name` selects the transport extension (`aun`, `piconet`, or any future extension).
- `parameters` is the same key/value map the command line populates from `--<extension> key=value:key=value`. A repeatable (list) parameter such as AUN's `map` or `subnet` takes either a single string or a JSON array of strings.
- Only one `transport` is permitted per `econet` block on BBC machine variants. The limit is enforced at machine-setup time, not in the preset loader.
- `station` is an integer 1-254, or the string `"auto"` / `"auto:<lo>-<hi>"` to choose a free number at launch (AUN only; the bundled `model-b-disc-aun-auto` preset uses it).
- A `--aun` (or `--piconet`) on the command line overrides the preset's transport. With the same transport name the parameters merge, the command line winning key by key, and only the keys typed on the command line override the preset. With a different name the command line's transport replaces the preset's. See [cli.md](cli.md).
- The legacy preset keys `econet.aun_port` and `econet.piconet` are rejected with a message pointing at this shape. Other unknown keys in the `econet` section, including the old `econet.aun_map`, are ignored.

The parsing is in `src/server/include/beebium/server/PresetLoader.hpp` (`parse_econet_section()`); `merge_preset_extensions` in `PresetResolution.hpp` combines the preset's transport with the command line's, and the result goes through the same dispatch as a command-line transport.

### gRPC services

The services split between what every transport shares and what belongs to one transport.

| Service | Defined in | Covers |
|---------|------------|--------|
| `EconetService` | `src/service/proto/econet.proto` | Transport-agnostic: `GetEconetStatus`, `EnableEconet`, `DisableEconet`, `SetStationId`, `SubscribeEconetEvents`, `WatchEconetStatus` |
| `EconetTransportService` | `src/service/proto/econet_transport.proto` | Which transport extensions are loaded and which is active (`ListTransports`, `GetActiveTransport`), each with its instance id |
| `AunService` | `src/extensions/aun/aun.proto` | AUN only: `SetConnected`, `AddPeer`, `RemovePeer`, `ListPeers`, `GetStatus`, and the map-file methods |
| `PiconetService` | the `piconet` extension | Piconet only: `GetStatus` |

The two transport services are not gRPC services in their own right. They are served over the core's `ExtensionRpc` channel by the extension's hand-written dispatcher (`AunDispatcher`, `PiconetDispatcher`), so the transport libraries link protobuf but not gRPC; see [Routing a transport's typed RPCs](#routing-a-transports-typed-rpcs-extensionrpc).

Points of design that hold across these services:

- **Status is pushed, not polled.** `WatchEconetStatus` sends a fresh status snapshot on every change. `GetEconetStatusResponse` includes the ADLC's registers and FIFO state and the handshake's stage.
- **Frame events come from a decorator above the wire.** `SubscribeEconetEvents` streams frame send and receive events and connection-state changes. They are recorded by `ObservableBackend`, a decorator in the backend chain, rather than by a change to the `NetworkBackend` interface. `EconetSocket::enable` builds the chain `Mc6854 -> FourWayHandshake -> [SpeedGate] -> ObservableBackend -> <transport backend>`. The `SpeedGate` is present only for a transport that requires real-time pacing (Piconet). Observation sits directly above the wire, so it records what actually crossed the transport.
- **Enabling goes through the transport.** `EnableEconet` brings the network up through the configured transport's `create_backend`, so the extension owns the backend it reports on. A service reaches the live backend through `EconetSocket::backend()`, or through the co-owning `backend_shared()` from a thread other than the emulation thread.
- **Peer addresses are strings.** A peer's address travels as a string (`"192.168.1.100"`), not a packed integer, for client ergonomics.

### Clients

The Python client splits along the same line as the services:

- `bbc.econet` wraps `EconetService` (`Econet`: `status`, `watch_status()`, `enable()`, `set_station_id()`, `disable()`, `events()`).
- `bbc.transport` wraps `EconetTransportService` (`EconetTransport`).
- Each transport has an adapter for its own service, reached with `bbc.transport[Aun]` or `Aun.attach(bbc)` and routed by the transport's instance id. `Aun` (package `beebium.ext.econet.aun`) offers `status`, `peers`, `set_connected()`, `add_peer()`, `remove_peer()`, `reload_map()` and the map-editing calls; the Piconet adapter is `beebium.ext.econet.piconet`.

The TypeScript client offers the same services. The macOS app's use of them is described under [Network sidebar (macOS GUI)](#network-sidebar-macos-gui); its configuration editor has no Econet section, so Econet is configured through presets and the command line.

## Hardware Architecture

### Memory Map

| Address | Function | Access |
|---------|----------|--------|
| &FE18 | Station ID register | Read only |
| &FEA0 | Control Register 1 / Status Register 1 | Write / Read |
| &FEA1 | Control Registers 2,3 / Status Register 2 | Write / Read |
| &FEA2 | Transmit FIFO (Frame Continue) / Receive FIFO | Write / Read |
| &FEA3 | Transmit FIFO (Frame Terminate) / Receive FIFO | Write / Read |

The station ID at &FE18 is set by hardware links (S11) on the Model B and returns a value 0-255. Reading this register also triggers INTOFF (disables NMI from the ADLC).

### Station ID Across Machine Types

The station number is obtained differently depending on the machine:

| Aspect | Model B / B+ | Master 128 | Master Compact |
|--------|-------------|------------|----------------|
| **Storage** | Binary links (S11) on PCB | CMOS RAM byte 0x0E (MC146818 RTC) | EEPROM |
| **Address** | &FE18 hardware register | CMOS RAM (read via OSBYTE) | EEPROM (read via OSBYTE) |
| **Persistence** | Fixed at manufacture | Battery-backed, survives power-off | Non-volatile |
| **Runtime modification** | No (hardware links) | Yes (`*SETSTATION`) | Yes (`*SET` network utility) |
| **INTOFF address** | &FE18 | &FE38 | &FE38 |
| **INTON address** | &FE20 (Video ULA range) | &FE3C | &FE3C |

**Model B / B+:** Station number is hardwired by binary links. The NFS ROM reads it from the &FE18 register (which also triggers INTOFF). The number cannot be changed without physically modifying the links.

**Master 128:** Station number stored in CMOS RAM at byte offset 0x0E of the MC146818 Real-Time Clock chip (which provides 50 bytes of user RAM alongside its timekeeping registers, addresses 0x0E-0x3F). The ANFS ROM reads it from CMOS at boot. The byte is protected against normal OSBYTE 162 writes — it must be set via `*SETSTATION` (a network utility command, typically run from a file server), or by directly programming the 6522 VIA chip at &FE40-&FE43 which drives the RTC chip's read/write strobes.

**Master Compact:** Station number stored in EEPROM rather than CMOS RAM. Can only be set via the `*SET` network utility (direct VIA access doesn't work). EEPROM has limited write endurance (~10,000 cycles). Econet connectivity requires fitting the optional MC68B54 daughter board and an ANFS ROM.

**CMOS layout** (Master 128, from BeebEm's `Rtc.cpp`):
```
Byte 0x0E: Econet station number        *SETSTATION nnn
Byte 0x0F: File server station number    *CONFIGURE FS nnn
Byte 0x10: File server network number    *CONFIGURE FS nnn.sss
Byte 0x11: Printer server station number *CONFIGURE PS nnn
Byte 0x12: Printer server network number *CONFIGURE PS nnn.sss
```

**Implication for Beebium:** For Model B (our initial implementation), the station number comes from `--station N` on the command line and is returned by the &FE18 register. For future Master support, the station number would instead be stored in the emulated CMOS RAM, and the &FE18 register would not exist (the station ID register is at a different address, &FE38, with different semantics).

### MC68B54 ADLC Registers

The ADLC has four control registers (CR1-CR4) and two status registers (SR1, SR2), plus transmit and receive FIFOs.

**Control Register 1 (CR1):** (RS1=0, RS0=0, R/W=0)
- Bit 0: Address Control (AC) - selects CR2 vs CR3/CR4 for writes to RS1=0,RS0=1
- Bit 1: Receiver Interrupt Enable (RIE) - 1=enable RX interrupts
- Bit 2: Transmitter Interrupt Enable (TIE) - 1=enable TX interrupts
- Bit 3: RDSR Mode - DMA mode for receiver, inhibits RDA-caused IRQ
- Bit 4: TDSR Mode - DMA mode for transmitter, inhibits TDRA-caused IRQ
- Bit 5: Rx Frame Discontinue - discards current frame, auto-resets when frame discarded
- Bit 6: Receiver Reset (RxRS) - 1=hold receiver in reset, must write 0 to release
- Bit 7: Transmitter Reset (TxRS) - 1=hold transmitter in reset, transmits marks (1s)

**Status Register 1 (SR1):** (RS1=0, RS0=0, R/W=1)
- Bit 0: Receiver Data Available (RDA) - mirrors SR2 bit 7 for convenience
- Bit 1: Status #2 Read Request (S2RQ) - OR of all SR2 stored conditions (except RDA)
- Bit 2: Loop Status - 1 when in "On-Loop" condition (Loop Mode only)
- Bit 3: Flag Detected (FD) - flag received (if FD Enable set), cleared by CLR Rx Status
- Bit 4: Clear To Send (CTS) - positive edge stored, cleared by CLR Tx Status
- Bit 5: Transmit Underrun (TxU) - TX ran out of data, frame aborted
- Bit 6: TDRA/Frame Complete - TX FIFO available OR frame complete (selectable)
- Bit 7: Interrupt Request (IRQ) - 1 when IRQ output is active (low)

**Status Register 2 (SR2):** (RS1=0, RS0=1, R/W=1)
- Bit 0: Address Present (AP) - frame boundary indicator; an address octet is available in the Rx FIFO. In Extended Addressing Mode, AP continues to indicate addresses until the address field is complete. Cleared by reading data or by Rx Reset.
- Bit 1: Frame Valid (FV) - frame complete with no error. Set when the last data byte of a frame is transferred into the last FIFO location. Once FV is set, the ADLC stops further data transfer into the last FIFO location (preventing mixing of two frames). Cleared by CLR Rx Status or Rx Reset.
- Bit 2: Inactive Idle Received (Rx Idle) - 15+ consecutive 1s received. Stored in status register and causes interrupt. The status bit is the logical OR of the receiver idling detector (which continues to reflect idling until a "0" is received) and the stored inactive idle condition. Cleared by CLR Rx Status.
- Bit 3: Abort Received (RxABT) - 7+ consecutive 1s received. Has no meaning under out-of-frame conditions; no interrupt or storing occurs unless a flag has been detected prior to the abort. An in-frame abort is stored and causes IRQ. The status bit is the logical OR of the stored condition and the Rx abort detect logic. Cleared by CLR Rx Status. The stored abort condition is also cleared by Rx Reset.
- Bit 4: FCS/Invalid Frame Error (ERR) - CRC error or short frame (frame does not have complete Address and Control fields). When ERR is set instead of FV, other functions (frame boundary indication, control function) are exactly the same as for FV. Cleared by CLR Rx Status.
- Bit 5: Data Carrier Detect (DCD) - a positive transition on the DCD input is stored in the status register and causes IRQ. Cleared by CLR Rx Status or Rx Reset. The status bit is the logical OR of the stored condition and the present DCD input state. Note: high DCD resets the receiver section.
- Bit 6: Receiver Overrun (OVRN) - receiver data transferred into Rx FIFO when it is full, resulting in data loss. Cleared by CLR Rx Status or Rx Reset. Continued overrunning only destroys data in the first FIFO register.
- Bit 7: Receiver Data Available (RDA) - receiver data can be read from the Rx FIFO. In prioritised status mode (PSE=1), indicates non-address and non-last data available. In 1-Byte Transfer Mode, RDA high means the last register of the FIFO causes RDA to be high. In 2-Byte Transfer Mode, RDA high indicates the last two registers are full. RDA is reset automatically when data is not available.

**Status Priority (Prioritized Status Mode):**
When PSE=1 in CR2, status bits are prioritized - higher priority bits suppress lower ones.
Priority order (highest to lowest): IRQ > TDRA/FC > TxU > CTS > FD > S2RQ > RDA.
Programming tip: Test lowest priority (most frequent) conditions first.

**Stored vs Present Status:**
Certain SR2 status bits represent the logical OR of a *stored* (latched) condition and the *present* (live) pin/input state:

| Bit | Stored condition | Present condition |
|-----|-----------------|-------------------|
| DCD (b5) | Positive edge latched | Current DCD input level |
| RxABT (b3) | In-frame abort latched | Rx abort detect logic output |
| Rx Idle (b2) | Inactive idle latched | Receiver idling detector output |

Similarly in SR1: CTS (b4) latches a positive edge on CTS, while the present CTS input can still assert. Clearing the stored condition (via Clear Rx Status or Clear Tx Status) reveals the present condition — if the input is still asserted, the status bit remains set. This means software must handle the case where clearing a status bit doesn't actually clear it because the underlying condition persists.

**Control Register 2 (CR2):** (RS1=0, RS0=1, R/W=0, AC=0)
- Bit 0: Prioritized Status Enable (PSE) - enables status bit suppression
- Bit 1: 2-Byte/1-Byte Transfer - controls when TDRA/RDA indicate availability
- Bit 2: Flag/Mark Idle Select - 1=flags, 0=mark idle during transmit idle
- Bit 3: Frame Complete/TDRA Select - selects meaning of SR1 bit 6
- Bit 4: Transmit Last Data - signals last byte, auto-clears
- Bit 5: Clear Receiver Status - clears stored RX status bits (except AP, RDA)
- Bit 6: Clear Transmitter Status - clears stored TX status bits (except TDRA)
- Bit 7: RTS Control - 1=RTS output low (active)

**Control Register 3 (CR3):** (RS1=0, RS0=1, R/W=0, AC=1)
- Bit 0: Logical Control Field Select (LCF)
- Bit 1: Extended Control Field Select (Cex)
- Bit 2: Auto Address Extend Mode (Aex)
- Bit 3: 01/11 Idle
- Bit 4: Flag Detect Status Enable (FDSE)
- Bit 5: Loop/Non-Loop Mode
- Bit 6: Go Active on Poll/Test (GAP/TST)
- Bit 7: Loop On-line Control/DTR (LOC/DTR)

**Control Register 4 (CR4):** (RS1=1, RS0=1, R/W=0, AC=1)
- Bit 0: Double Flag/Single Flag Interframe Control
- Bits 1-2: Word Length Select Transmit (5-8 bits)
- Bits 3-4: Word Length Select Receive (5-8 bits)
- Bit 5: Transmit Abort - transmits abort sequence
- Bit 6: Abort Extend - extends abort to 16 bits
- Bit 7: NRZI/NRZ Select

### FIFO Operation

The ADLC has 3-byte FIFOs for both transmit and receive. Data transfers between registers on both phases of the E clock.

**Transmit FIFO:**
- Write to "Frame Continue" address (&FEA2): sets frame boundary pointer
- Write to "Frame Terminate" address (&FEA3): resets frame boundary pointer
- When negative transition detected at third FIFO location, transmitter appends FCS and closing flag

**Receive FIFO:**
- Address Present (AP) bit indicates address byte available
- Frame Valid (FV) set when last byte enters last FIFO location
- Once FV is set, further data transfer to last location is blocked until status cleared

### Programming Considerations (from Motorola Datasheet)

The MC68B54 datasheet includes several programming notes that are important for correct emulation:

1. **Status priority testing**: When prioritised status mode (PSE) is used, test the lowest priority conditions first, as these are the most frequently occurring and most likely to exist when the processor is interrupted.

2. **Stored vs Present status clearing**: In prioritised mode, a status condition must be read before it can be cleared. Clearing a higher-priority condition might result in a new IRQ from a lower-priority condition whose status was previously suppressed. This guarantees that status conditions are never inadvertently cleared without software having seen them.

3. **Rx FIFO clearing**: An Rx Reset clears all three Rx FIFO bytes. However, the FIFO may contain data from two different frames when an abort or DCD failure occurs mid-frame. Data from a previously closed frame (one whose closing flag has been received) will not be destroyed.

4. **Servicing Rx FIFO in 2-Byte Mode**: The procedure for reading the last bytes of data is the same regardless of whether the frame contains an even or odd number of bytes. Continue to read 2 bytes until an end-of-frame status (FV or ERR) occurs. When this occurs, indicating the last byte has been read or is ready to be read, switch temporarily to 1-byte mode with non-prioritised status (control register 2) to check whether a 1-byte read is indicated.

5. **Frame Complete Status and RTS Release**: In many cases (particularly with modems), a delay is required for releasing RTS after frame completion. An 8-bit or 16-bit delay can be added to the ADLC RTS output at the end of a transmission. After frame complete status goes high, write "1" into the Abt control bit (and Abt Extend bit if a 16-bit delay is required). After the Abt control bit is set, write "0" into the RTS control bit. The transmitter will transmit eight or sixteen "1"s and the RTS output will then go high (inactive).

6. **E clock frequency constraints**: (a) When performing a write followed by a read on successive E pulses at a high frequency, time must be allowed for status changes to occur. If E is a static part (no clock), successive write/read E pulses should be at least 500ns apart. (b) The E frequency should be high enough to move data through the FIFOs to service the peripheral requirements. The period between successive E pulses should be **less than** the period of RxC or TxC in order to maintain synchronisation between the data bus and the peripherals. This confirms the E clock must be faster than the serial clock.

7. **Clear-to-Send (CTS) real-time inhibit**: When CTS input is high, it provides a real-time inhibit to the TDRA status bit and its associated interrupt. All other status bits remain operational. Since CTS inhibits TDRA, CTS also inhibits the TDSR DMA request. The CTS input being high does not affect any other part of the transmitter — information in the Tx FIFO and Tx Shift Register will continue to be transmitted as long as the Tx CLK is running.

### Interrupt Handling

The ADLC generates NMI (Non-Maskable Interrupt) on the BBC Micro. The NMI is automatically enabled when the station ID register (&FE18) is read. This allows software to control when it's ready to handle network traffic.

## Econet Protocol

### Frame Format

Econet uses HDLC-like framing:

```
+------+----------+----------+----------+----------+---------+------+------+------+
| Flag | Dest Net | Dest Stn | Src Net  | Src Stn  | Control | Port | Data | CRC  |
+------+----------+----------+----------+----------+---------+------+------+------+
| 7E   | 1 byte   | 1 byte   | 1 byte   | 1 byte   | 1 byte  | 1 byte| var  | 2 bytes |
+------+----------+----------+----------+----------+---------+------+------+------+
```

- **Flag**: 0x7E marks frame boundaries
- **Destination/Source**: Network number (0 for local) + station number
- **Control byte**: Identifies frame type and sequence
- **Port**: Destination port number (determines protocol/service)
- **CRC**: 16-bit CRC-CCITT for error detection

### Four-Way Handshake

Econet uses a four-way handshake for reliable data transfer:

```
Sender                              Receiver
  |                                    |
  |------- Scout Frame --------------->|  (destination, port, control)
  |                                    |
  |<------ Scout Acknowledge ----------|  (confirms ready to receive)
  |                                    |
  |------- Data Frame(s) ------------->|  (actual payload)
  |                                    |
  |<------ Final Acknowledge ----------|  (confirms receipt)
  |                                    |
```

**Scout Frame**: Small frame announcing intent to transmit, containing destination address, port, and control byte.

**Scout Acknowledge**: Receiver confirms it exists and is ready.

**Data Frame(s)**: The actual data payload, potentially spanning multiple frames.

**Final Acknowledge**: Receiver confirms successful receipt.

### Standard Ports

| Port | Service |
|------|---------|
| &00 | Immediate operations |
| &90 | File server command |
| &91 | File server command reply |
| &92 | File server high-priority data |
| &93 | File server high-priority data reply |
| &94 | File server data |
| &95 | File server data reply |
| &99 | File server broadcast |
| &9C | Bridge protocol |
| &9D | Resource location |
| &D0 | SJ Research MDFS |
| &D1 | SJ Research Print Server |

### Immediate Operations

Port &00 is reserved for immediate operations - low-level commands that execute directly without NFS involvement:

| Code | Operation | Description |
|------|-----------|-------------|
| &81 | PEEK | Read memory from remote station |
| &82 | POKE | Write memory on remote station |
| &83 | JSR | Execute subroutine on remote station |
| &84 | User Procedure | Call OS routine on remote |
| &85 | OS Procedure | Reserved |
| &86 | Halt | Halt remote station |
| &87 | Continue | Resume halted station |
| &88 | Machine Type | Query machine type |

Stations can set a **protection mask** to restrict which immediate operations are allowed.

## AUN Protocol

AUN (Acorn Universal Networking) encapsulates Econet over UDP/IP. It was developed by Acorn for RISC OS machines but is now widely used for bridging.

### Key Differences from Native Econet

From the AUN Manager's Guide:
> "The transport protocol is User Datagram Protocol (UDP), enhanced by a proprietary handshake mechanism designed to support the semantics of Econet SWI calls. This is not a straightforward port of the four-way handshake mechanism used by native Econet, but is rather a **two-way handshake protocol** overlaid with a timeout and retransmission mechanism better suited to the characteristics of IP traffic."

AUN uses:
- **UDP** for transport (not TCP, which is stream-oriented and unsuited to Econet semantics)
- **IP** for network layer
- **ARP/RevARP** for address resolution
- **RIP** for routing information exchange

### Transport

- **Protocol**: UDP
- **Default Port**: 32768

### Packet Format

```
+------+------+------+------+--------+----------------+
| Type | Port | CB   | Pad  | Handle | Econet Payload |
+------+------+------+------+--------+----------------+
| 1    | 1    | 1    | 1    | 4      | variable       |
+------+------+------+------+--------+----------------+
```

- **Type**: Packet type (see below)
- **Port**: Econet port number
- **CB**: Control byte
- **Pad**: Padding byte (usually 0)
- **Handle**: 32-bit transaction handle for matching replies
- **Payload**: Econet data (without addressing, flags, CRC)

### AUN Packet Types

| Type | Name | Description |
|------|------|-------------|
| 1 | AUN_TYPE_BROADCAST | Broadcast packet |
| 2 | AUN_TYPE_UNICAST | Standard data packet |
| 3 | AUN_TYPE_ACK | Acknowledgement |
| 4 | AUN_TYPE_NACK | Negative acknowledgement |
| 5 | AUN_TYPE_IMMEDIATE | Immediate operation request |
| 6 | AUN_TYPE_IMM_REPLY | Immediate operation reply |

### AUN IP Address Format

AUN uses a Class A IP address format with netmask &FFFF0000:

```
1.network.net.station
```

| Field | Bytes | Description |
|-------|-------|-------------|
| site | 1 | Always 1 (reserved) |
| network | 1 | Logical network number (internal routing) |
| net | 1 | Econet net number |
| station | 1 | Econet station number |

**Examples:**
| Econet Address | AUN IP Address |
|----------------|----------------|
| 3.2 | 1.1.3.2 |
| 129.16 | 1.3.129.16 |

**Default (isolated network):** `1.0.128.station`

### Address Mapping (BeebEm Style)

BeebEm lists explicit mappings, one `net stn ip port` line per station, among its mode and timing keywords in `Econet.cfg`, and keeps RISC OS style `AddMap` subnet rules in a separate `AUNMap` file:
```
# Econet.cfg
AUNMODE 1
0 254 192.168.0.100 32768
0 253 192.168.0.101 32768

# AUNMap
AddMap 192.168.0.0 128
```

This differs from Acorn's official AUN IP scheme and may be more practical for emulator-to-emulator and emulator-to-bridge communication.

Beebium reads neither file. To bring a BeebEm setup across once, `tools/aun/convert_beebem_econet_cfg.py` (run with `uv run` from `tools/aun`) turns the host lines into `peers` entries and the `AddMap` lines into `subnets` entries of an `aun-map.json`, reading both files the way BeebEm does; it can merge into an existing map, and it lists on stderr every BeebEm keyword it does not carry over, with the reason. See `tools/aun/README.md`.

## MOS Interface

### OSWORD Calls

**OSWORD &10 - Transmit**

Initiates a network transmission.

Control block at (XY):
```
Offset  Size  Description
0       1     Control byte
1       1     Port number
2       2     Destination station (network.station)
4       4     Buffer address
8       4     Buffer start offset
12      4     Buffer end offset
```

Returns status in control block byte 0:
- &00: Transmitted OK
- &40: Line jammed
- &41: Net error
- &42: Not listening
- &43: No clock
- &44: Transmit not started (bad control block)

**OSWORD &11 - Receive**

Opens a receive block to accept incoming data.

Control block at (XY):
```
Offset  Size  Description
0       1     Flag byte (0 to open, &7F to poll)
1       1     Port number (&00 = any)
2       2     Station number (&0000 = any)
4       4     Buffer address
8       4     Buffer start offset
12      4     Buffer end offset
```

Flag byte returns:
- &00: Receive block open, no data yet
- &FF: Data received successfully
- Other: Error codes

**OSWORD &12 - Read Arguments**

Reads information about a completed receive.

**OSWORD &13 - Read Station Info**

Returns local station number.

**OSWORD &14 - Read FS Info / Notify**

File server information and notification operations.

### OSBYTE Calls

| Call | Function |
|------|----------|
| &32 | Poll transmit |
| &33 | Poll receive |
| &34 | Delete receive block |
| &35 | Sever remote connection |
| &C9 | Read/write Econet OS call interception flag |
| &CE | Read/write Econet read character flag |
| &CF | Read/write Econet write character flag |
| &D0 | Read/write Econet OS RDCH/WRCH flag |

## BeebEm Implementation Analysis

BeebEm's Econet implementation (~2720 lines in `Econet.cpp`) provides the most comprehensive reference. The analysis below is based on the BeebEm Windows codebase (the most recently maintained version). The Mac port is structurally identical but has `#ifdef __APPLE__` guards for platform differences (socket types, memory alignment).

### Data Structures

**ADLC State:**
```cpp
struct MC6854 {
    unsigned char Control1, Control2, Control3, Control4;
    unsigned char TxFifo[3], RxFifo[3];
    unsigned char TxFifoPtr;       // Next free byte in TX FIFO (0-3)
    unsigned char RxFifoPtr;       // Next free byte in RX FIFO (0-3)
    unsigned char TxFifoTxLast;    // Bitmask: which FIFO slots are "last byte of frame"
    unsigned char RxFifoFCFlags;   // Bitmask: which RX slots are "frame complete"
    unsigned char RxFifoAPFlags;   // Bitmask: which RX slots are "address present"
    unsigned char Status1, Status2;
    int PriorityStatus;            // PSE level (0=inactive, 1-4=priority tiers)
    bool CTS, Idle;
};
```

**Four-Way Handshake State Machine (10 states):**
```cpp
enum class FourWayStage {
    Idle,                // No transaction
    ScoutSent,           // TX: scout queued, waiting for timeout to fake ack
    ScoutAckReceived,    // TX: fake ack given to Beeb, awaiting data response
    DataSent,            // TX: data sent to network, waiting for remote ACK
    WaitForIdle,         // Transaction complete, buffers draining
    ScoutReceived,       // RX: scout from network, awaiting Beeb's ack
    ScoutAckSent,        // RX: ack sent, waiting for timeout to deliver data
    DataReceived,        // RX: data delivered to Beeb, awaiting Beeb's final ack
    ImmediateSent,       // Immediate op sent, waiting for reply
    ImmediateReceived    // Immediate reply received, awaiting Beeb's response
};
```

**AUN Header (8 bytes on wire):**
```cpp
struct AUNHeaderType {
    AUNType Type;           // 1=Broadcast, 2=Unicast, 3=Ack, 4=NAck, 5=Immediate, 6=ImmReply
    unsigned char Port;     // Econet port number
    unsigned char CtrlByte; // Control byte (bit 7 cleared for AUN)
    unsigned char Pad;      // Retransmission count (usually 0)
    uint32_t Handle;        // 4-byte sequence number (little-endian)
};
```

**Packet Buffers:**
```
Non-AUN: Beeb -> ADLC.TxFifo -> BeebTx -> sendto()
         recvfrom() -> BeebRx -> ADLC.RxFifo -> Beeb

AUN:     Beeb -> ADLC.TxFifo -> BeebTx -> EconetTx -> sendto()
         recvfrom() -> EconetRx -> BeebRx -> ADLC.RxFifo -> Beeb
```

### ADLC Register Access

**CPU Write (`EconetWrite`):**
- Register 0: Always CR1
- Register 1 with CR1b0=0: CR2
- Register 1 with CR1b0=1: CR3
- Register 3 with CR1b0=1: CR4
- Register 2 or (Register 3 with CR1b0=0): TX data
  - Data shifts through FIFO: `TxFifo[2]=TxFifo[1]; TxFifo[1]=TxFifo[0]; TxFifo[0]=Value`
  - `TxFifoPtr++; TxFifoTxLast<<=1`
  - Register 3 automatically sets CR2b4 (TX_LAST_DATA)
  - All blocked if TX reset (CR1b7) is set

**CPU Read (`EconetRead`):**
- Register 0: SR1 (no side effects)
- Register 1: SR2 (no side effects)
- Register 2 or 3: RX FIFO pop: `Value = RxFifo[--RxFifoPtr]`
  - Sets `EconetStateChanged` to trigger immediate poll
  - Returns 0 if RX reset or FIFO empty

### Polling Architecture

`EconetPoll()` is called from the main CPU loop after every instruction. It's a gate:

```cpp
bool EconetPoll() {
    if (EconetStateChanged || EconetTrigger <= TotalCycles) {
        EconetStateChanged = false;
        if (Socket != INVALID_SOCKET) return EconetPollReal();
    }
    return false;
}
```

`EconetPollReal()` (~680 lines) does three things on each call:
1. **Process control register actions** (auto-clearing bits, resets)
2. **Trickle data** between FIFOs and packet buffers (only when timer fires)
3. **Recompute all status bits** and determine if interrupt needed

Returns `true` to request NMI.

### Control Register Processing (in `EconetPollReal`)

Certain control bits are "write-once, auto-clear" and are processed each poll:

| Bit | Auto-clear action |
|-----|-------------------|
| CR1b5 (RX Frame Discontinue) | Clears RX buffers, resets to Idle, then clears itself |
| CR2b4 (TX Last Data) | Sets `TxFifoTxLast |= 1`, then clears itself |
| CR2b5 (Clear RX Status) | Clears SR1b1,b3 and SR2b1,b2,b3,b4,b5,b6; advances PSE; then clears itself |
| CR2b6 (Clear TX Status) | Clears SR1b4,b5,b6; re-sets CTS if line still high; then clears itself |
| CR4b5 (TX Abort) | Clears TX FIFO and buffers, resets to Idle, then clears itself |

On CR1b6 (RX Reset): additionally clears all RX buffers and FIFO.
On CR1b7 (TX Reset): additionally clears all TX buffers and FIFO.

### TX Data Flow

Every `TimeBetweenBytes` cycles (default 128, ~64us), one byte transfers from FIFO to `BeebTx`:

```
1. Pull byte: BeebTx.Buffer[Pointer] = TxFifo[--TxFifoPtr]
2. If TxFifoTxLast bit set for that slot: this is last byte of frame
3. On last byte: call EconetSendPacket() to transmit entire assembled frame
```

### RX Data Flow

Every `TimeBetweenBytes` cycles, one byte transfers from `BeebRx` into FIFO:

```
1. Shift FIFO: RxFifo[2]=RxFifo[1]; RxFifo[1]=RxFifo[0]; RxFifo[0]=BeebRx.Buffer[Pointer]
2. RxFifoPtr++; shift FC and AP flags left
3. First byte (Pointer==0): set AP flag
4. Last byte (Pointer >= BytesInBuffer): set FC flag, reset buffer
```

When FIFO is empty AND no Frame Valid flag pending, `EconetReceivePacket()` attempts non-blocking UDP read via `select()` with zero timeout.

### Status Register Derivation

Status bits are fully recomputed every poll cycle:

**SR1:**
| Bit | Derivation |
|-----|------------|
| b0 RDA | `RxFifoPtr > 0` (1-byte mode) or `> 1` (2-byte mode); mirrored to SR2b7 |
| b1 S2RQ | Set when new bits appear in SR2 (excluding RDA); cleared when cause bits clear |
| b2 Loop | Always 0 (unsupported) |
| b3 FD | Follows `FlagFillActive` |
| b4 CTS | Set when `!Socket || !(CR2b7 RTS)`; latched until CPU clears |
| b5 TxU | Set on FIFO overflow (TxFifoPtr > 4) |
| b6 TDRA/FC | TDRA mode: space in FIFO AND CTS low AND DCD low. FC mode: TxFifoPtr == 0 |
| b7 IRQ | Set when interrupt causes detected; cleared when all causes resolved |

**SR2:**
| Bit | Derivation |
|-----|------------|
| b0 AP | `RxFifoAPFlags` bit set for current top-of-FIFO slot |
| b1 FV | `RxFifoFCFlags` bit set; only cleared by Clear RX Status or RX Reset |
| b2 Idle | `Idle && !FlagFillActive` |
| b3 RxAbort | Not used (always 0 - no abort simulation) |
| b4 FCS Error | Not used (always 0 - UDP has own checksums) |
| b5 DCD | `Socket == INVALID_SOCKET` (no clock = no socket) |
| b6 Overrun | Set on FIFO overflow (RxFifoPtr > 4) |
| b7 RDA | Copy of SR1b0 |

### Prioritised Status Enable (PSE)

When CR2b0 is set, SR2 RX bits are filtered to show only the highest-priority condition:

```
Priority 1 (highest): FV, Abort, FCS Error, DCD, Overrun → suppresses AP, Idle, RDA
Priority 2: Idle → suppresses AP, RDA
Priority 3: AP → suppresses RDA
Priority 4 (lowest): RDA → suppresses FV
```

Each Clear RX Status advances to the next priority level. The BBC typically doesn't use PSE (the NFS ROM handles all bits directly).

### Interrupt Generation

Edge-triggered: interrupts fire on 0→1 transitions of status bits:

```
1. Save previous SR1, SR2
2. Recompute all status bits
3. For SR2: new_bits = (SR2 ^ PrevSR2) & SR2 & ~RDA
   - If RIE enabled and new_bits: set S2RQ, accumulate cause
4. For SR1: new_bits = (SR1 ^ PrevSR1) & SR1 & ~IRQ
   - Mask by RIE (for RDA, S2RQ, FD) and TIE (for CTS, TxU, TDRA)
   - If new_bits: set IRQ, return true (trigger NMI)
5. For cleared bits: remove from cause; if all causes gone, clear IRQ
```

### NMI Enable/Disable (INTON/INTOFF)

The ADLC NMI is gated by a flip-flop (IC97) controlled by address bus decoding:

- **INTOFF** (NMI disabled): Reading &FE18-&FE1F (station ID register)
  - Same read also returns the station number
  - On Model B: `(Address & ~3) == 0xFE18`
  - On Master: `(Address & ~3) == 0xFE38`
- **INTON** (NMI enabled): Reading &FE20-&FE27 (Video ULA range)
  - On Model B: `(Address & ~3) == 0xFE20`
  - On Master: `(Address & ~3) == 0xFE3C`

**Critical detail:** When INTON fires and there's a pending interrupt (IRQ flag already set in SR1), NMI is asserted immediately. This allows software to read the station number with interrupts disabled, configure the ADLC, then enable NMI when ready.

### AUN Four-Way Handshake Simulation

AUN uses a two-way handshake (data + ack) but the Beeb's NFS ROM expects a four-way (scout + scout-ack + data + final-ack). BeebEm bridges this gap by *faking* the scout phase locally:

**Sending a unicast:**
```
1. Beeb writes scout → EconetSendPacket() with state=Idle
   - Does NOT send anything on network
   - State → ScoutSent, arms timeout (5000 cycles / ~2.5ms)
   - Saves scout header in EconetTx for later

2. Timeout fires → EconetReceivePacket() fakes scout ack
   - Generates 4-byte ack in BeebRx (src = original destination)
   - State → ScoutAckReceived

3. Beeb writes data frame → EconetSendPacket() with state=ScoutAckReceived
   - NOW sends AUN Unicast packet via UDP (header + payload)
   - State → DataSent

4. Remote sends AUN Ack → EconetReceivePacket()
   - Generates 4-byte final ack in BeebRx
   - State → WaitForIdle → Idle (when buffers drain)
```

**Receiving a unicast:**
```
1. AUN Unicast packet arrives → EconetReceivePacket() with state=Idle
   - Constructs scout (header only, or header + 4/8 bytes) in BeebRx
   - State → ScoutReceived
   - Stores full AUN packet in EconetRx for later

2. Beeb sends scout ack → EconetSendPacket() with state=ScoutReceived
   - Does NOT send anything on network
   - State → ScoutAckSent, arms timeout

3. Timeout fires → EconetReceivePacket() delivers cached data
   - Copies remaining payload from EconetRx into BeebRx
   - State → DataReceived

4. Beeb sends final ack → EconetSendPacket() with state=DataReceived
   - Sends AUN Ack packet to remote
   - State → WaitForIdle → Idle
```

**Broadcasts:** Single packet, no handshake. State: Idle → WaitForIdle → Idle.

**Immediate ops:** Single exchange (command + reply). State: Idle → ImmediateSent → WaitForIdle → Idle.

### Scout Payload Sizes

The scout/data split depends on the control byte (with bit 7 masked):

| Control Byte | Scout carries | Data carries |
|-------------|---------------|--------------|
| 0x02 (0x82 & 0x7f) | 8 bytes | remaining from offset 8 |
| 0x03-0x05 (0x83-0x85 & 0x7f) | 4 bytes | remaining from offset 4 |
| Other | 0 bytes (header only) | all payload |

### Pseudo Flag Fill

Flag fill prevents collisions on real Econet. BeebEm approximates it:

- **Set** when: we send a packet (peer assumed busy), or see traffic for another station
- **Cleared** when: we receive a packet addressed to us, or timeout expires, or handshake completes
- **Timeout**: 500,000 cycles (~250ms), configurable via `FLAGFILLTIMEOUT`
- **Effect**: SR1b3 (Flag Detected) follows `FlagFillActive`

### Idle Detection

`ADLC.Idle = true` when all of:
- RX not reset
- FIFO empty (`RxFifoPtr == 0`)
- No Frame Valid flag set
- No incoming data waiting (`BeebRx.BytesInBuffer == 0`)

### Timeouts

| Timer | Default | Purpose |
|-------|---------|---------|
| TimeBetweenBytes | 128 cycles (~64us) | Byte trickle rate between FIFO and buffers |
| EconetScoutAckTimeout | 5,000 cycles (~2.5ms) | Delay before faking scout ack |
| FourWayStageTimeout | 500,000 cycles (~250ms) | Watchdog: force-reset hung transactions |
| EconetFlagFillTimeout | 500,000 cycles (~250ms) | Assume peer finished processing |

### Timing Rationale

Econet clock: up to 250kHz. At 250kHz, one byte (8 bits + bit-stuffing overhead) takes ~40us, or ~80 CPU cycles at 2MHz. BeebEm uses 128 cycles (~64us) as a compromise - slightly slower than hardware but gives software time to keep up. The comment notes that 64 cycles was "a bit fast for netmon prog to keep up".

### Operating Modes

1. **AUNMODE 0**: Raw Econet frames over UDP. No four-way handshake simulation. Direct packet passthrough.
2. **AUNMODE 1**: AUN protocol. Four-way handshake faked locally. AUN header added/stripped.

### Simplifications vs Real Hardware

| Aspect | Real ADLC | BeebEm |
|--------|-----------|--------|
| Collision detection | CTS reflects bus contention | CTS = !(Socket && RTS) |
| CRC/FCS | 16-bit CRC-CCITT generated and checked | Not simulated (UDP checksums suffice) |
| Flag bytes (0x7E) | Transmitted on wire between frames | Not simulated (UDP packet boundaries) |
| Bit stuffing | Zero-insertion after 5 consecutive 1s | Not simulated |
| Clock detection | DCD reflects physical clock lock | DCD = !(Socket open) |
| Abort on wire | 7+ consecutive 1s | TX Abort clears FIFO but doesn't signal remote |
| Frame sequence numbers | HDLC sequence numbering | Single 32-bit handle incremented by 4 |
| Multi-station addressing | Multiple address modes | Fixed network.station |
| RTS/DTR signals | Drive physical pins | Logical only (affect CTS calculation) |
| Flag fill | Hardware monitors bus | Pseudo algorithm with timeouts |

### Configuration

**Econet.cfg format:**
```
# Comments start with #
AUNMODE 1
LEARN 0
AUNSTRICT 0
MASSAGENETS 0
FLAGFILLTIMEOUT 500000
SCOUTACKTIMEOUT 5000
TIMEBETWEENBYTES 128
FOURWAYTIMEOUT 500000

# Station definitions: network station ip port
0 254 127.0.0.1 32768
0 1 127.0.0.1 32769
```

**AUNMap file** (optional, only used when AUNMODE=1):
```
AddMap 192.168.0.0 128    # Subnet → Econet network number mapping
```

MASSAGENETS translates between Econet network numbers (0-127) and AUN network numbers (128-255) by toggling bit 7.

## Cycle-Accurate ADLC Design

Beebium takes a more principled approach than BeebEm's poll-based model, emulating the MC68B54 with cycle-accurate timing on the E-clock domain while abstracting the serial bit-level domain.

### Two Clock Domains

The real ADLC has two independent clock domains:

1. **E-clock domain** (system bus): Register access, FIFO advancement, status register derivation, interrupt generation. This is what the CPU interacts with.

2. **TxC/RxC domain** (serial bit clock): Bit-level framing — zero insertion/deletion, flag detection, CRC generation/checking. The Econet clock box provides ~200 kHz for ~200 kbit/s.

Since Beebium uses AUN-over-UDP rather than a real Econet wire, only the E-clock domain needs cycle-accurate emulation. The serial domain is abstracted to byte/frame-level timed events. The CPU sees perfectly accurate register behaviour, but bit-level operations (zero insertion, CRC, flag bytes) that serve no purpose over UDP are not modelled.

### ADLC E Clock: Confirmed 2MHz

The MC68B54 ADLC on the BBC Micro has its E pin connected to the **2MHz system clock**, not 1MHzE. Evidence:

1. **Bus stretching mask**: $FEA0-$FEBF is marked "fast" (no stretching) in `BusStretching.hpp`, confirmed by jsbeeb and beebjit
2. **BeebEm**: No `SyncIO()` applied to Econet register accesses (unlike VIAs, CRTC, ACIA which all apply 1MHz synchronisation)
3. **BeebEm comment** (`Econet.cpp:171`): "max 250Khz network clock. **2MHz system clock**. one click every 8 cycles."
4. **MC68B54 datasheet**: The "B" variant is rated for 2.0 MHz maximum E frequency (500ns minimum cycle time)
5. **MC68B54 datasheet**: "E should be a free-running clock such as the MC6800 MPU system clock"

The ADLC is analogous to the Tube ULA: fast, no stretching, 2MHz. This is not a 1MHz bus device despite its physical proximity to the 1MHz bus area on the PCB.

### FIFO Timing Model

On real hardware, data moves through the 3-byte FIFOs on **both phases** of the E clock (rising and falling). Beebium models this:

- **tick_rising()**: Advance TX FIFO towards the serial output; advance RX FIFO from serial input towards CPU. Update FIFO pointers and frame boundary markers.
- **tick_falling()**: Complete the transfer. Update status bits based on new FIFO state.

The simulated "serial clock" determines when new bytes enter the RX FIFO or leave the TX FIFO. Rather than modelling individual bits at 200 kHz, the network backend delivers/consumes whole bytes at a configurable rate (default: one byte every 128 half-cycles of the 2MHz E-clock, i.e. 64 full cycles = ~32 us). Both rising and falling edges increment the byte timer, matching BeebEm's `TimeBetweenBytes` of 128 which counts in poll cycles (effectively CPU cycles).

**FIFO entry encoding** (adopted from MAME's approach): Each FIFO position is a `uint16_t` where the lower 8 bits carry the data byte and upper bits carry co-located metadata:

| Bit | Mask | Meaning |
|-----|------|---------|
| 0-7 | 0x00FF | Data byte |
| 8 | 0x0100 | Entry valid (slot occupied) |
| 9 | 0x0200 | Last byte of frame |
| 10 | 0x0400 | Address Present (RX only) |

This keeps metadata co-located with its data, so FIFO shifts are a single move per slot rather than parallel shifts of separate data and bitmask arrays. The valid bit (0x100) eliminates the need for a separate FIFO pointer — the number of occupied slots is implicit in which entries have bit 8 set.

**Frame boundary tracking** uses the datasheet's pointer model:
- **TX**: Writing to "Frame Continue" ($FEA2) sets the frame boundary pointer (bit 9 clear). Writing to "Frame Terminate" ($FEA3) sets bit 9 on the entry. When a negative transition is detected at the third FIFO location (entry with bit 9 set reaches the output), the transmitter appends FCS and closing flag.
- **RX**: Address Present (bit 10) marks address bytes of a frame. Frame Valid (FV) is set when the last byte (bit 9 set) reaches the third FIFO location. Once FV is set, further data transfer to the last location is blocked until status is cleared.

### Frame Field State Machine

Both TX and RX paths track which HDLC frame field is being processed, using a state machine adopted from MAME's approach:

| State | Field | Length | Transition |
|-------|-------|--------|------------|
| 0 | Idle | — | First FIFO push starts frame → state 2 |
| 1 | Flag sync (RX only) | — | Flag detected → state 2 |
| 2 | Address | 8 bits | If AEX and bit 0=0: stay in 2 (more address bytes); else → 3 |
| 3 | Control | 8 bits | If CEX: → 4; else if LCF: → 5; else → 6 |
| 4 | Extended control | 8 bits | If LCF: → 5; else → 6 |
| 5 | Logical control | 8 bits | If bit 7=1: stay in 5 (more LCF bytes); else → 6 |
| 6 | Data | TWL/RWL bits | Until frame terminates → 0 |

This state machine is needed to:
- **Correctly set AP**: Only on address bytes (state 2), not on control or data
- **Handle extended addressing (AEX)**: Econet uses 4-byte addressing (dest net, dest stn, src net, src stn) — multiple address bytes with bit 0 continuation
- **Determine word length**: Address/control fields are always 8 bits; data fields use CR4's TWL (TX) or RWL (RX) setting (5/6/7/8 bits, though Econet always uses 8)

### Status Register Model

Status bits are updated synchronously on E-clock edges, not lazily at poll time:

- **Present conditions** (continuously derived from current state): RDA, TDRA, Loop, Idle
- **Stored conditions** (latched on transitions, cleared by CPU): FD, CTS, TxU, AP, FV, ERR, OVRN
- **Dual-nature conditions** (logical OR of stored latch + present input): DCD, RxABT, Rx Idle
  - DCD: stored positive-edge latch OR current DCD input level
  - RxABT: stored in-frame abort latch OR Rx abort detect logic
  - Rx Idle: stored inactive idle latch OR receiver idling detector
  - Clearing the stored latch reveals the present condition — if the input is still asserted, the status bit remains set

On each E-clock falling edge:
1. Derive present conditions from FIFO state and input pins
2. Detect transitions for stored conditions (0→1 edges); latch new stored conditions
3. Combine stored + present for dual-nature bits
4. Apply PSE priority filtering if enabled
5. Compute SR1/SR2 from combined state
6. Derive IRQ output: `IRQ = (RIE && rx_cause) || (TIE && tx_cause)`

**Clearing status in prioritised mode**: A status condition must be read before it can be cleared. Clearing a higher-priority condition may unmask a lower-priority one, resulting in a new IRQ. This prevents inadvertent loss of status conditions.

The IRQ output asserts on the **same E-cycle** that sets the triggering status bit — matching the datasheet's specification that interrupt timing is synchronous to E.

### NMI Integration

The ADLC's IRQ output (active low) connects to the BBC Micro's NMI line, gated by the INTON/INTOFF hardware:

**Beebium integration:**
- `EconetSocket` (not `Mc6854` directly) satisfies the `NmiSource` role: `bool nmi_pending() const` returns `enabled_ && nmi_enable_ff_ && adlc_.irq_output()`
- The NMI gating flip-flop (`nmi_enable_ff_`) lives in `EconetSocket`, not in `Mc6854` — matching the physical hardware where IC97 is separate from IC93
- New mask constant: `kEconetNmiDeviceMask = 0x02` (bit 1, alongside disc controller's bit 0)
- Hardware's NMI aggregation includes both disc and Econet sources
- The Econet NMI is **not** subject to the 1MHz sampling restriction applied to the disc controller (since the ADLC runs at 2MHz and its IRQ output updates at 2MHz, it can be polled every cycle)

**NMI gating** is glue logic within `EconetSocket`, external to the ADLC:
- INTOFF: side-effect of reading station ID register ($FE18) — clears `nmi_enable_ff_`
- INTON: side-effect of accessing Video ULA range ($FE20) — sets `nmi_enable_ff_`
- When INTON fires with a pending ADLC IRQ, NMI asserts on the next poll cycle
- When socket is empty (no Econet fitted): `nmi_pending()` always returns false

### Machine::step() Integration

The `EconetSocket` integrates into `Machine::step()` as a 2MHz peripheral. The socket delegates to `Mc6854` when enabled, and is a no-op when empty:

```
step() {
    // ... existing CPU tick, video tick, VIA tick ...

    // Tick Econet (delegates to ADLC when hardware is fitted; no-op when empty)
    if (is_rising) memory.econet_socket.tick_rising();
    else memory.econet_socket.tick_falling();

    // ... existing IRQ poll ...

    // NMI poll: aggregate disc + Econet
    // Disc NMI polled at 1MHz; Econet NMI polled at 2MHz (ADLC is a fast device)
    uint8_t nmi_mask = 0;
    if ((cycle_count & 1) == 0) {
        nmi_mask |= memory.poll_disc_nmi();   // Disc at 1MHz
    }
    nmi_mask |= memory.econet_socket.nmi_pending() ? kEconetNmiDeviceMask : 0;
    M6502_SetDeviceNMI(&cpu, kDiscNmiDeviceMask | kEconetNmiDeviceMask, nmi_mask);
}
```

Note: No `if (econet_enabled)` guard needed — `EconetSocket::tick_rising()`, `tick_falling()`, and `nmi_pending()` are all no-ops when the socket is empty, matching the `DiscControllerSocket` pattern where the socket handles the null case internally.

### Class Structure (as implemented)

```
EconetSocket (member of MemoryMap — analogous to DiscControllerSocket)
├── backend_                         // unique_ptr<NetworkBackend> — owns the backend chain
├── handshake_                       // unique_ptr<FourWayHandshake> — AUN protocol bridge (optional)
├── adlc_                            // unique_ptr<Mc6854> — ADLC instance
├── station_id_                      // Station number (from --station N)
├── enabled_                         // Whether Econet hardware is "fitted"
├── nmi_enable_ff_                   // INTON/INTOFF flip-flop (IC97 glue logic)
├── last_bus_value_ptr_              // Pointer to MemoryMap's last_bus_value for open bus
├── enable(station_id, backend, aun_mode)  // Fit Econet hardware
│   └── When aun_mode: backend_ → FourWayHandshake → Mc6854
│   └── When !aun_mode: backend_ → Mc6854 directly
├── disable()                        // Remove Econet hardware
├── Station ID Region (mapped to &FE18-&FE1F)
│   ├── read_station_id() -> uint8_t // When enabled: station_id_ + INTOFF. When empty: 0x00
│   └── write_station_id()           // Ignored (read-only register) + INTOFF
├── ADLC Region (mapped to &FEA0-&FEBF)
│   ├── read_adlc(offset) -> uint8_t // When enabled: adlc_->read(). When empty: last bus value
│   └── write_adlc(offset, value)    // When enabled: adlc_->write(). When empty: ignored
├── on_inton()                       // Called from Video ULA hook; sets nmi_enable_ff_
├── nmi_pending() -> bool            // enabled_ && nmi_enable_ff_ && adlc_->irq_output()
├── tick_rising()                    // Ticks handshake_ then adlc_ when enabled
├── tick_falling()                   // Ticks adlc_ when enabled
└── reset()                          // Hard-resets adlc_ and handshake_

Mc6854 (pure ADLC hardware — no knowledge of BBC-specific glue logic)
├── Registers
│   ├── cr1_, cr2_, cr3_, cr4_       // Control register latches
│   └── sr1_, sr2_                   // Derived status (updated synchronously)
├── TX Path
│   ├── tx_fifo_[3]                  // uint16_t: data (0-7) + valid/last/AP metadata (8-10)
│   ├── tx_frame_field_              // FrameField enum: Idle/Flag/Address/Control/ExtCtrl/Lcf/Data
│   └── tx_frame_buffer_             // Assembled frame awaiting network send
├── RX Path
│   ├── rx_fifo_[3]                  // uint16_t: data (0-7) + valid/last/AP metadata (8-10)
│   ├── rx_frame_field_              // FrameField enum (same as TX)
│   ├── rx_frame_buffer_             // Received frame being trickled into FIFO
│   └── rx_buffer_index_             // Position in rx_frame_buffer_
├── Status Latches
│   ├── fd_stored_, cts_stored_, txu_stored_        // SR1 stored conditions
│   ├── fv_stored_, fv_deferred_, frame_boundary_   // FV timing state
│   ├── err_stored_, abt_stored_, ovrn_stored_      // SR2 stored conditions
│   ├── idle_stored_, dcd_stored_                    // SR2 dual-nature stored
│   └── prev_dcd_input_, prev_cts_input_            // Edge detection state
├── Timing
│   ├── byte_timer_                  // Countdown for next byte transfer
│   └── byte_period_                 // Configurable (default 128 half-cycles = 32us)
├── Interface
│   ├── read(offset) -> uint8_t      // CPU register read (offsets 0-3)
│   ├── write(offset, value)         // CPU register write (offsets 0-3)
│   ├── tick_rising()                // E-clock rising edge (advance byte timer, update status)
│   ├── tick_falling()               // E-clock falling edge (advance byte timer, update status)
│   └── irq_output() -> bool         // ADLC IRQ pin state
└── NetworkBackend& backend_         // Injected reference (not owned)

FourWayHandshake (decorator: sits between Mc6854 and AunBackend)
├── Implements NetworkBackend         // ADLC talks to this as if it were the real backend
├── stage_                           // 10-state FSM (Idle, ScoutSent, ScoutAckReceived, ...)
├── Timers
│   ├── handshake_timer_             // Timeout for current handshake phase
│   ├── watchdog_timer_              // Force-reset hung transactions (~250ms)
│   ├── flag_fill_timer_             // Pseudo flag fill timeout (~250ms)
│   └── idle_cooldown_               // Inter-handshake gap (~2.5ms)
├── is_receiving_flags()             // Drives ADLC SR1 FD (flag fill simulation)
├── is_expecting_frame()             // Suppresses INACTIVE for the whole transaction
├── tick()                           // Called once per 2MHz rising edge, before ADLC tick
└── NetworkBackend& backend_         // The real backend (AunBackend)

AunBackend (UDP transport — implements NetworkBackend)
├── send_frame(NetworkFrame)         // Encodes and sends AUN packet via UDP sendto()
├── receive_frame() -> optional      // Non-blocking receive via select() + recvfrom()
├── is_connected() -> bool           // Socket bound and valid
├── replace_peers(routes)            // Routing view pushed by the extension's AunPeerSet
├── set_subnet_rules(rules)          // Winning subnet rule per net, from AunPeerSet
├── add_peer() / remove_peer()       // Single-entry edits (tests and tools)
└── Peer Table (the routing view; provenance lives in AunPeerSet)
    ├── forward_map_                 // (net,stn) → (ip,port)
    └── reverse_map_                 // (ip,port) → (net,stn)

NetworkBackend (abstract interface)
├── send_frame(const NetworkFrame&)  // Send a typed frame
├── receive_frame() -> optional      // Non-blocking receive
├── is_connected() -> bool           // Carrier/clock status for DCD
├── is_receiving_flags() -> bool     // Flag fill for SR1 FD (default: false)
└── is_expecting_frame() -> bool     // Suppress INACTIVE while a transaction is live (default: false)

TestBackend (test double — implements NetworkBackend)
├── inject_rx_frame() / inject_rx_network_frame()  // Queue frames for ADLC to receive
├── sent_frames() / sent_network_frames()          // Inspect what the ADLC transmitted
└── set_connected() / set_flags_active()           // Control DCD and flag fill
```

**Backend chain in AUN mode**: `Mc6854 → FourWayHandshake → AunBackend → UDP socket`. The FourWayHandshake is a decorator that implements `NetworkBackend` and wraps the real `AunBackend`. The ADLC sees raw Econet frames (scout, scout-ack, data, final-ack); the FourWayHandshake translates to/from typed AUN packets (Unicast, Ack, Broadcast, Immediate). Scout phases are generated locally with timeouts; only data and ack packets cross the real network.

**Separation of concerns**: The `Mc6854` is a pure ADLC emulation with no knowledge of BBC-specific details (NMI gating, station ID register, address decoding) or AUN protocol details. The `EconetSocket` provides the BBC-specific glue logic. The `FourWayHandshake` provides the AUN↔Econet protocol bridge. This mirrors the physical hardware: IC93 (ADLC) is a Motorola part; IC97 (flip-flop) and the address decoding are Acorn's glue logic; the network protocol is handled by software and the clock box.

The network backend is injected into `Mc6854`, keeping it as pure hardware emulation. `TestBackend` replaces the real UDP backend for deterministic testing.

### Comparison with BeebEm and MAME

| Aspect | BeebEm | MAME | Beebium |
|--------|--------|------|---------|
| Tick granularity | Once per CPU instruction | Timer callbacks | Every 2MHz half-cycle (rising + falling) |
| FIFO model | `uint8_t[3]` + separate bitmask arrays | `uint16_t[3]` with metadata in upper bits | `uint16_t[3]` with metadata in upper bits (adopted from MAME) |
| Frame field tracking | None (implicit in packet state) | 7-state machine (idle/flag/addr/ctrl/ext-ctrl/lcf/data) | 7-state machine (adopted from MAME) |
| Status derivation | Recomputed at poll time | Level-sensitive recomputation | Updated synchronously on E-clock falling edges |
| Stored vs present status | Not distinguished | Not distinguished | Explicit model for DCD, RxABT, Rx Idle |
| NMI timing | Edge detection at poll time (may be late) | N/A (drives IRQ line directly) | Asserts on same E-cycle as triggering status bit |
| E-clock phases | Not modelled | Not modelled | Both phases advance FIFO state |
| PSE (priority filtering) | Partial (4-tier) | Not implemented (TODO) | Full per datasheet |
| Extended addressing (AEX) | Not modelled | Bit 0 continuation check | Bit 0 continuation check (adopted from MAME) |
| CRC | Not simulated | Hardcoded placeholder (TODO) | Not simulated (AUN/UDP provides checksums) |
| Word length (CR4) | Not modelled | Full 5/6/7/8 bit support | Full 5/6/7/8 bit support |
| Serial bit-level | Not modelled | Full (zero insertion/deletion, flag/abort detect) | Not modelled (abstracted to byte/frame level) |
| Frame-level interface | Implicit (packet buffers) | Explicit (`send_frame()` / `out_frame_cb()`) | Explicit (injected network backend) |
| Testability | Integrated with BeebEm global state | MAME device framework | Isolated class with injected network backend |

## Pi Econet Bridge

The Pi Econet Bridge is a Raspberry Pi-based gateway between real Econet networks and AUN/IP networks.

### Hardware

- Raspberry Pi with custom Econet interface board
- Directly connects to Econet cable
- Kernel module handles timing-critical Econet operations

### Network Architecture

```
BBC Micro <--Econet--> Pi Bridge <--AUN/UDP--> Beebium
                           |
                           +--AUN/UDP--> RISC OS
                           |
                           +--AUN/UDP--> Other bridges
```

Beebium reaches a bridge with the ordinary AUN transport; no bridge-specific support is needed. The configuration on both sides, and the constraints on the network path between them, are in "Connecting to a PiEconetBridge" above.

## NFS/ANFS ROMs

To use Econet file servers, BBC Micros need appropriate network filing system ROMs.

### ROM Versions

| ROM | Machine | Notes |
|-----|---------|-------|
| NFS 3.34 | Model B / B+ | Original network filing system (8K; test asset `tests/assets/roms/acorn-nfs_3_34.rom`) |
| NFS 3.60 | Model B / B+ | Later version, combined with DFS in DNFS ROM |
| NFS 3.65 | Model B / B+ | Last 8K NFS (`roms/acorn-nfs_3_65.rom`) |
| ANFS 4.18 | Model B / B+ | Advanced NFS, 16K (`roms/acorn-anfs_4_18.rom`); the ROM the bundled AUN and Piconet presets use |
| ANFS 4.21-4.26 | Master 128 | ANFS for the Master series |

### DNFS ROM

The DNFS (Disc and Network Filing System) ROM combines DFS 1.20 and NFS 3.60 into a single 16K ROM. From the DNFS manual:

- **Auto-detection:** DNFS checks for Econet and/or disc hardware at startup
- **Priority:** If both are present, DFS takes priority by default
- **Selection:** Keyboard switch 1 (link S1) overrides to select NFS at boot
- **Commands:** Use `*NET` or `*DISC` to switch filing systems at runtime

**Important limitation:** DNFS's DFS component requires the Intel 8271 FDC. There is no DNFS ROM with a WD1770-compatible DFS. The bundled `acorn-dnfs_3_02.rom` is the DFS 1.22 release (DFS + NFS 3.62), and needs `--fdc acorn-8271` for its DFS to drive a disc. The bundled Econet client presets (`model-b-disc-aun-80`, `model-b-disc-aun-auto`, `model-b-disc-eco-81`) fit the WD1770 instead, with separate ROMs in two sideways slots:
- DFS 2.26 (WD1770-compatible) — `acorn-dfs_2_26.rom` in slot 13
- ANFS 4.18 — `acorn-anfs_4_18.rom` in slot 14

(The `model-b-l3fs-aun` file-server preset carries ANFS 4.18 in slot 9, with ADFS in slot 10.)

**NFS 3.60 improvements over 3.34:**
- Multi-column catalogue display
- Password masking at logon
- Control characters allowed in printer protocols (for graphics dumps)
- Econet runs as IRQ task (foreground activities don't block network)
- No "privileged" station numbers - all stations protected against immediate operations

### ROM Interaction

NFS/ANFS ROMs:
- Hook into MOS vectors for filing system operations
- Use OSWORD &10-&14 for network operations
- Provide *NET, *I AM, *BYE, *SDISC commands
- Implement file server protocol over Econet

Note: NFS can coexist with DFS/ADFS - users select filing system with *DISC, *NET, etc.

## Implementation Status

The core Econet/AUN implementation is complete. This section summarises what was planned, what was built, and what differs from the original design. The integration with presets, gRPC and the clients is described under [Econet Across the Stack](#econet-across-the-stack).

### Completed: ADLC Hardware Emulation (Mc6854.hpp)

1. **Create `Mc6854` class** as a `ClockSubscriber` and `NmiSource`
   - `clock_rate = Rate_2MHz`, `clock_edges = Both` — ticked every 2MHz half-cycle
   - Four control registers (CR1-CR4) with correct addressing:
     - Register 0 write: always CR1
     - Register 1 write: CR2 (when CR1b0=0) or CR3 (when CR1b0=1)
     - Register 3 write with CR1b0=1: CR4
     - Register 2/3 write with CR1b0=0: TX data (register 3 auto-sets TX_LAST)
   - Status registers (SR1, SR2) updated synchronously on E-clock falling edges
   - 3-byte transmit and receive FIFOs advanced on both E phases (rising + falling)
   - FIFO entries are `uint16_t`: data in bits 0-7, metadata in bits 8-10 (valid, last-byte, address-present)
   - Frame field state machine: tracks address/control/data phases for correct AP handling and word length
   - Extended addressing (AEX): bit 0 continuation check for multi-byte address fields
   - Word length (CR4): full 5/6/7/8 bit support for TX (TWL) and RX (RWL)
   - PSE (Prioritised Status Enable) with full 4-tier priority filtering per datasheet
   - Auto-clearing control bits: CR1b5, CR2b4, CR2b5, CR2b6, CR4b5
   - Edge-triggered interrupt: IRQ asserts on same E-cycle as triggering status bit
   - Injected network backend (for testability — test doubles replace UDP)

2. **`EconetSocket` class** — models the optional Econet hardware upgrade

   Following the same pattern as `DiscControllerSocket` for the FDC, `EconetSocket` represents the physical hardware socket on the BBC motherboard. On the Model B this was a set of discrete chip positions (IC93 for the MC68B54, IC97 for the NMI gating flip-flop, etc.); on the Master series it was a pin header for a carrier board. The socket abstraction covers both.

   **When empty** (no Econet hardware fitted):
   - The `EconetSocket` is always present in the memory map, but returns open bus values when disabled
   - Reads to &FEA0-&FEBF return the previous bus value (fast 2MHz open bus — capacitance holds)
   - Reads to &FE18 return 0x00 (slow 1MHz open bus — pull-down resistors discharge)
   - Writes to both regions are ignored (fall through to no-op)
   - NMI is never asserted from the Econet source
   - The NFS ROM detects this state and skips NFS initialisation

   **When populated** (`--station N` specified):
   - Delegates ADLC register access (&FEA0-&FEA3 via `Mirror<0x03>`) to the `Mc6854`
   - Station ID register (&FE18) returns the configured station number
   - NMI gating logic (INTON/INTOFF) is active
   - ADLC is ticked on every 2MHz half-cycle

   **Key difference from `DiscControllerSocket`**: The FDC socket uses runtime polymorphism (`unique_ptr<DiscControllerInterface>`) because multiple controller types can be installed (8271, WD1770, Opus, Watford). The Econet socket always contains the same hardware (MC68B54 ADLC + glue logic), so it uses `unique_ptr<Mc6854>` (created by `enable()`, destroyed by `disable()`) with a boolean `enabled_` flag. No virtual dispatch needed for the ADLC; virtual dispatch is used only for the `NetworkBackend` interface.

   ```
   EconetSocket
   ├── adlc_                        // Mc6854 instance (always present, but only active when enabled)
   ├── enabled_                     // Whether Econet hardware is "fitted"
   ├── station_id_                  // Station number (from --station N)
   ├── nmi_enable_ff_               // INTON/INTOFF flip-flop (IC97 on Model B)
   ├── ADLC Region (MemoryMappedDevice for &FEA0-&FEBF)
   │   ├── read(offset)             // When enabled: adlc_.read(). When empty: last bus value (fast open bus)
   │   └── write(offset, value)     // When enabled: adlc_.write(). When empty: ignored
   ├── Station ID Region (MemoryMappedDevice for &FE18-&FE1F)
   │   ├── read(offset)             // When enabled: station_id_ + INTOFF. When empty: 0x00 (slow open bus)
   │   └── write(offset, value)     // Ignored (read-only register)
   ├── on_inton()                   // Called when &FE20 is accessed (INTON side-effect)
   ├── nmi_pending() -> bool        // enabled_ && nmi_enable_ff_ && adlc_.irq_output()
   ├── tick_rising()                // Delegates to adlc_ when enabled; no-op when empty
   └── tick_falling()               // Delegates to adlc_ when enabled; no-op when empty
   ```

3. **NMI gating (INTON/INTOFF)** — glue logic within `EconetSocket`

   The NMI gating is not part of the ADLC itself — it's external glue logic (IC97 on the Model B, a flip-flop on the Econet carrier board on the Master). It lives in the `EconetSocket` because it's part of the Econet hardware upgrade, not the base machine.

   - **INTOFF**: Triggered as a side-effect of reading the station ID register (&FE18). Clears `nmi_enable_ff_`. On real hardware, the address decoding for &FE18 drives the flip-flop's reset pin.
   - **INTON**: Triggered as a side-effect of accessing the Video ULA range (&FE20). Sets `nmi_enable_ff_`. This is a quirk of the BBC's address decoding — the Econet hardware taps the same select line.
   - On Master: INTOFF at &FE38, INTON at &FE3C (different addresses, same mechanism)
   - When INTON fires with a pending ADLC IRQ: NMI asserts on the next poll cycle

   **Integration with Video ULA**: The INTON side-effect must be triggered on *any* access to &FE20, not just Econet-specific accesses. This means the Video ULA's memory-mapped region needs a hook that notifies the `EconetSocket`. Options:
   - The hardware's `write` handler for &FE20 calls both `video_ula.write()` and `econet_socket.on_inton()`
   - Or the memory map routing explicitly invokes both

4. **Memory mapping** — two non-contiguous address regions, conditionally present

   The Econet hardware occupies two separate ranges in SHEILA:

   ```
   &FE18-&FE1F: Station ID register (+ INTOFF side-effect)
                Mapped to EconetSocket::read_station_id() / write_station_id()
                When empty: returns 0x00 (slow 1MHz open bus — pull-downs discharge)

   &FEA0-&FEBF: ADLC registers
                Mapped to EconetSocket::read_adlc() / write_adlc()
                When empty: returns last bus value (fast 2MHz open bus — capacitance holds)
   ```

   **Critical: these regions must produce correct open bus values when Econet is not fitted.** Unlike the `DiscControllerSocket` which always returns 0xFF when empty, the Econet regions have different open bus characteristics:
   - &FEA0 (fast 2MHz): previous bus value, NOT 0xFF
   - &FE18 (slow 1MHz): 0x00, NOT 0xFF

   Some code relies on these open bus values to detect whether Econet hardware is present. Getting this wrong would break hardware detection.

   **Approach**: Always include both regions in the memory map via `EconetSocket`, but have the socket produce correct open bus values when disabled:
   - `read_station_id()` when disabled: return 0x00 (1MHz open bus — pull-downs)
   - `read_adlc(offset)` when disabled: return the last bus value (fast open bus — capacitance)

   For the ADLC region, the socket needs access to the last bus value. Options:
   - Pass `last_bus_value` from the memory map's read dispatch as a parameter
   - Have `EconetSocket` track the bus value independently (less clean — duplicates state)
   - Use a reference/pointer to the memory map's `last_bus_value_` member

   When enabled, these regions delegate to the ADLC and station ID register normally.

   No bus stretching required — &FEA0-&FEBF is confirmed "fast" at 2MHz.

   **Note on &FE08-&FE0F (Serial ACIA)**: This range is also currently unmapped. It's unrelated to Econet but adjacent to the station ID range. Care needed to not overlap when adding the &FE18 region.

5. **Concepts for hardware detection** (following `DiscConcepts.hpp` pattern)

   ```cpp
   // Concept to detect if hardware has an Econet socket
   template<typename T>
   concept HasEconetSocket = requires(T& hw) {
       { hw.econet_socket } -> std::same_as<EconetSocket&>;
   };

   // Helper to check if Econet hardware is fitted at runtime
   template<typename T>
   bool econet_present(const T& hw) {
       if constexpr (HasEconetSocket<T>) {
           return hw.econet_socket.enabled();
       } else {
           return false;
       }
   }
   ```

   Every current hardware variant (Model B, B+, B+ 128K, ROM/RAM board, ATPL Sidewise, Watford ROM/RAM, Integra-B) has `EconetSocket econet_socket` as a member of its MemoryMap. The Master series (future) would also have it, with different INTON/INTOFF addresses.

6. **CTS/DCD logic**
   - DCD (SR2b5): low when network backend is connected (clock present), high otherwise
   - CTS: `!(backend.is_connected() && CR2b7_RTS)` — same logic as BeebEm
   - CTS positive-edge stored; cleared by Clear TX Status

7. **Integration with Machine::step()**
   - Tick `EconetSocket` on every 2MHz cycle (rising + falling edges) — no-op when empty
   - `kEconetNmiDeviceMask = 0x02` alongside existing `kDiscNmiDeviceMask = 0x01`
   - Aggregate NMI: disc at 1MHz + Econet at 2MHz (different polling rates)
   - Byte trickle rate: one TX/RX byte every 128 half-cycles (configurable, ~32us per byte)

**All items above are implemented.** Key implementation differences from the original design:
- `EconetSocket` uses `unique_ptr<Mc6854>` (not `optional<Mc6854>`) because the `Mc6854` constructor requires a `NetworkBackend&` reference at construction time.
- The ADLC open bus value for the &FEA0 region is provided via `set_last_bus_value_ptr()` — the pointer-to-member approach from the options listed above.
- The `HasEconetSocket` concept and `econet_present()` helper live in `src/core/include/beebium/econet/EconetConcepts.hpp`; the server uses the concept to skip `--station` on a machine with no socket. The socket's `enabled()` / `nmi_pending()` / `tick_*()` methods are all safe to call when the socket is empty.
- Byte trickle rate is 128 half-cycles (32us per byte), not 128 E-cycles (64us per byte) as stated in BeebEm's comments. Both rising and falling edges advance the byte timer, so 128 half-cycles = 64 full E-clock cycles.

### Completed: Econet Protocol Layer (originally Phase 2)

1. **Frame assembly/disassembly**
   - TX: accumulate bytes from FIFO into frame buffer; send on TxLast
   - RX: trickle bytes from frame buffer into FIFO; set AP on first byte, FC on last
   - No CRC needed (UDP provides checksums; real Econet CRC not simulated by BeebEm)

2. **Four-way handshake state machine** (10 states)
   - Fakes scout/ack phases locally (AUN only does data+ack)
   - Scout timeout: 5,000 cycles (~2.5ms) before generating fake ack
   - Watchdog timeout: 500,000 cycles (~250ms) force-resets hung transactions
   - Scout payload sizes depend on control byte (0x82→8 bytes, 0x83-0x85→4 bytes, other→0)
   - Immediate operations: single exchange without scout phase
   - Broadcasts: fire-and-forget, no handshake

3. **Pseudo flag fill**
   - Set on send and on seeing traffic for other stations
   - Cleared on receiving packet for us, on timeout, or on handshake completion
   - Drives SR1b3 (Flag Detected)
   - Timeout: 500,000 cycles (~250ms)

4. **Idle detection**
   - Idle = RX not reset AND FIFO empty AND no FV AND no pending data AND no
     frame expected imminently
   - Drives SR2b2 (Inactive Idle). Independent of flag fill: on real hardware
     FD (SR1b3) and INACTIVE (SR2b2) are separate signals, and both are set
     when a network is idle with a working clock box. The original design
     gated INACTIVE on `!FlagFillActive`; that is not what the hardware does.

**All items above are implemented.** Key implementation difference: the four-way handshake is implemented as a **decorator** (`FourWayHandshake`) that implements `NetworkBackend`, rather than being embedded in the `Mc6854`. The ADLC talks to `FourWayHandshake` using raw Econet frames; `FourWayHandshake` translates to/from typed AUN packets on the wrapped `AunBackend`. This keeps the ADLC pure hardware emulation and the protocol bridging in a separate, testable class.

The flag fill and idle detection are also in `FourWayHandshake` (via `is_receiving_flags()` and `is_expecting_frame()` on the `NetworkBackend` interface), not in `Mc6854`. The ADLC queries the backend for these signals and reflects them in the status registers.

### Completed: AUN Network Layer (originally Phase 3)

1. **UDP transport**
   - Socket management on port 32768 (configurable)
   - Non-blocking receive via `select()` with zero timeout
   - AUN packet encoding/decoding (8-byte header + payload)
   - Transaction handle: 32-bit sequence number incremented by 4
   - Broadcast via `SO_BROADCAST` socket option

2. **Local subnet discovery** — built as mDNS / DNS-SD peer discovery under `_aun._udp`, rather than the AUN broadcast announcement originally sketched; see "AUN peer discovery via mDNS" above. No configuration is needed for same-LAN Beebium peers.

3. **Explicit address mapping** (for cross-subnet / bridge / non-announcing peers)
   - `--aun map=<net.stn@host@port>` (repeatable; the port is required), the per-user `aun-map.json`, and `AunService.AddPeer`
   - Operator mappings take precedence over discovered peers; see "Peer provenance and precedence"

4. **Pi Econet Bridge compatibility** — not a dedicated extension: PiEconetBridge speaks AUN, so `AunBackend` talks to it directly. `integration_tests/pieb-aun/` runs a real bridge — with no Pi, no Econet HAT and no kernel module — and drives login and catalogue operations against its emulated fileserver (see `docs/discussion/pieconetbridge-aun-interop-testing.md`); the published recipe is in "Connecting to a PiEconetBridge".

**All four items are implemented.**

### Completed: Configuration and Integration (originally Phase 4)

1. **Command-line options**:
   - `--station <n>|auto[:lo-hi]` - Enable Econet hardware and set (or automatically choose) the station number (no flag = no Econet)
   - `--aun [port=<n>|none][:net=<n>][:map=<net.stn@host@port>]...[:map-file=<path>|none][:subnet=<net@a.b.c.0/24>]...[:discovery=<mode>]` - AUN UDP transport; see "The `--aun` parameters"
   - `--piconet [device_path=<path>|auto]` - Piconet USB-CDC bridge to a real Econet wire
   - Both transports flow through the generic extension dispatch (see "Econet Transport Extensions" above).

2. **Frontend integration** — preset `econet` section, `EconetService` / `EconetTransportService` over gRPC, the AUN and Piconet typed RPCs over `ExtensionRpc`, the Python and TypeScript clients, and the macOS Network sidebar. See [Econet Across the Stack](#econet-across-the-stack).

3. **ROM management** — NFS/ANFS ROMs load into a sideways slot like any other, e.g. `--sideways slot=14:type=rom:image=acorn-anfs_4_18.rom`; the Econet presets carry DFS 2.26 and ANFS 4.18.

## Resolved: MC6854 FV/PSE Timing vs NFS ROM

### Summary

The integration test `test_econet_fileserver.cpp` connects to a real Acorn Level 3 File Server running in BeebEm on `127.0.0.1:32768`. The test boots a Beebium BBC with NFS 3.34, types `*NET` then `*.`, and expects "Who are you?" on the emulated screen. This now works correctly with push-time FV, inline refill, and a byte timer reset on FIFO read.

### Running the Integration Test

The test requires a BeebEm instance running as a file server. BeebEm's `Econet.cfg` must list station entries for both itself and Beebium:

```
AUNMODE 1
LEARN 0
AUNSTRICT 0
0 254 127.0.0.1 32768
0 101 127.0.0.1 10101
```

Run with:

```bash
cd build && cmake --build .
BEEBIUM_FILESERVER=0.254:127.0.0.1:32768 BEEBIUM_LOCAL_PORT=10101 ./tests/test_econet_fileserver
```

`BEEBIUM_LOCAL_PORT=10101` is essential — with LEARN off, BeebEm's `FindHost()` matches incoming UDP packets by both IP and port. An ephemeral port won't match the config entry and packets are silently discarded.

### The Two NFS ROM Code Paths

Two NFS ROM code paths have different expectations for when FV appears in SR2 relative to RDA:

#### Path 1: Scout Data Reading Loop ($9747-$976E)

This loop reads the body of an incoming scout frame, two bytes at a time:

```
$9747: LDA SR2         ; Check status
$974A: AND #$81        ; Test AP (b0) and RDA (b7)
$974C: BEQ $9744       ; Neither set → JMP $9A40 (discard scout)
$974F: BPL $9737       ; AP set but no RDA → check for errors
$9751: LDA RX_DATA     ; Read byte N
$9754: STA (ptr),Y
$9756: LDA SR2         ; Check status again
$9759: TAX             ; Save SR2 in X
$975A: BNE $9771       ; SR2 non-zero → scout completion path
$975C: INY             ; SR2=0 → loop (more data)
$975D: LDA RX_DATA     ; Read byte N+1
$9760: STA (ptr),Y
$9762: INY
$9763: CPY #$0C
$9765: BCS $9737       ; Buffer full → check/discard
$9768: LDA SR2         ; Check status for next iteration
$976B: AND #$81        ; Test AP|RDA
$976D: BMI $9751       ; RDA set → read next pair
$976F: BNE $9737       ; AP without RDA → check errors
$9771: ...             ; Scout completion
```

At $975A, the ROM checks whether SR2 is non-zero after reading a byte. FV must be visible here after the penultimate byte read so the branch to $9771 (scout completion) is taken.

#### Path 2: Reply Scout Handler ($9DB2-$9DFA)

When the NFS ROM receives a reply scout during a four-way handshake, a chain of NMI handlers processes it byte by byte:

```
$9DB2: LDA SR2         ; AP handler entry
$9DB5: AND #$01        ; Check AP
$9DB7: BEQ $9DCE       ; No AP → error path
$9DB9: LDA RX_DATA     ; Read byte 0 (dest station)
$9DBC: ...             ; Install $9DC8 as next handler

$9DC8: LDA SR2         ; Continuation handler
$9DCB: AND #$80        ; Check RDA (b7)
$9DCD: BEQ $9DCE       ; No RDA → error path
$9DCF: LDA RX_DATA     ; Read byte 1 (source network)
$9DD2: ...             ; Install $9DE3 as next handler

$9DE3: LDA SR2         ; Validation handler
$9DE6: BMI $9DEB       ; RDA (b7) set → read bytes
$9DE8: JMP error       ; No RDA → error
$9DEB: LDA RX_DATA     ; Read byte 2 (source station)
$9DEE: STA $0D3D
$9DF1: LDA RX_DATA     ; Read byte 3 (source network)
$9DF4: STA $0D3E
$9DF7: LDA SR2
$9DFA: AND #$02        ; Check FV (b1)
$9DFC: BEQ error       ; No FV → error
```

At $9DE3, the handler needs RDA visible (not masked by FV via PSE) to read the remaining two bytes. FV is only checked at $9DFA after all bytes are read.

### How the Conflict is Resolved

The apparent conflict was between push-time FV (needed by Path 1) and FV masking RDA via PSE (breaking Path 2). The resolution is that **inline refill** and **byte timer reset** together satisfy both paths without any PSE model changes:

1. **Push-time FV with inline refill** handles Path 1: when the CPU reads the penultimate byte at $9751, inline refill pushes the last byte from the frame buffer, setting FV immediately. At $9756, SR2 is non-zero (FV set at P1), so BNE at $975A branches to $9771.

2. **Inline refill chain** handles Path 2: the reply scout handler reads bytes consecutively via NMI re-entry ($9DB2→$9DC8→$9DE3). Each read triggers inline refill of the next byte. Byte 0 read → refills byte 1 (RDA). Byte 1 read → refills byte 2 (RDA). Byte 2 read → refills byte 3/LAST (FV set, but byte 3 is already in the FIFO). At $9DE3, the NMI handler sees RDA because the inline refill from the previous read already pushed byte 2 into the FIFO. FV isn't set until byte 3 is pushed during the byte 2 read, which happens *after* the $9DE3 check.

3. **Byte timer reset on FIFO read** (`byte_timer_ = 0` in `read_rx_fifo()`) prevents the byte timer from firing during the NFS ROM's tight polling loop. Without this reset, the byte timer could push the last byte mid-loop (e.g. between the $9751 read and the $9756 SR2 check), setting FV at an unexpected point and causing the loop to exit to the error handler at $9737 instead of the scout completion path at $9771. Resetting the timer on each read ensures a full byte period (128 half-cycles) must elapse before the next timer-driven push — much longer than the ~40 half-cycle loop iteration.

### Implementation Details

The `Mc6854.hpp` implementation uses:

- **Push-time FV**: `fv_deferred_` set immediately in `rx_push_one_byte()` when the LAST-flagged byte is pushed
- **Inline refill**: `read_rx_fifo()` pushes one byte from the frame buffer after each CPU read, keeping the FIFO populated
- **Byte timer reset**: `read_rx_fifo()` resets `byte_timer_ = 0` after each valid read, preventing timer-driven pushes from interleaving with the ROM's fast polling
- **Stateless PSE cascade**: `apply_pse_filter()` evaluates P1→P4 on each call; FV at P1 masks RDA at P4

### How BeebEm Differs

For reference, BeebEm uses a different approach that also works:

1. **No inline refill**: FIFO filled exclusively via byte timer (one byte per 128 CPU cycles)
2. **FV from FIFO output position**: FV set when last byte reaches output slot, not on entry
3. **PSE floor model**: `sr2pse` counter advances on `CLR_RX_ST`, resets when no SR2 bits active
4. **sr2pse resets when FIFO empties**: Between timer ticks, FIFO can empty, resetting the cascade

Beebium's inline refill + byte timer reset approach is functionally equivalent but avoids the need for BeebEm's more complex PSE floor model.

### FourWayHandshake Port-0 Classification

Not every port-0 frame is an Immediate operation: like BeebEm, `FourWayHandshake` treats port 0 with control bytes 0x02-0x05 (POKE, JSR, UserProc, OSProc) as Unicast scouts with extra payload, checking the masked control byte (`FourWayHandshake.hpp`):

```cpp
uint8_t masked_ctrl = ctrl & 0x7F;
bool is_port0_unicast = (masked_ctrl >= CTRL_POKE && masked_ctrl <= CTRL_OSPROC);
if (port == 0x00 && !is_port0_unicast) {
    // Immediate operation
}
```

### NFS ROM Code Reference

Key NFS 3.34 ROM routines for understanding the ADLC interaction:

| Address | Function |
|---------|----------|
| $96DC | `sub_c96dc`: Full ADLC reset (CR1=$C1, CR4=$1E, CR3=$00) |
| $96EB | `sub_c96eb`: RX listen mode (CR1=$82, CR2=$67 with CLR_RX_ST) |
| $96F6 | Initial RX scout handler: checks AP, reads dest station, installs $9715 |
| $9715 | Second byte handler: checks RDA, reads source network, installs $9747 |
| $9747 | Scout data reading loop: reads bytes in pairs, checks SR2 between reads |
| $9771 | Scout completion: turns off PSE (CR2=$84), checks FV and RDA, reads last byte |
| $9A40 | Discard path: calls $96EB (CLR_RX_ST), installs idle handler $96F6 |
| $9DB2 | Reply scout AP handler: checks AP, reads byte 0, installs $9DC8 |
| $9DC8 | Reply continuation: checks RDA, reads byte 1, installs $9DE3 |
| $9DE3 | Reply validation: checks RDA, reads bytes 2-3, then checks FV |

The addresses are NFS 3.34's. The labels above come from an earlier local disassembly that is not in this repository; the maintained annotated disassemblies of NFS 3.34 and the other NFS/ANFS versions are at <https://acornaeology.uk/acorn-nfs/>, where the routines carry descriptive names.

## Open Questions

1. ~~**Timing accuracy**~~ **Resolved.** Beebium takes a cycle-accurate approach on the E-clock domain (2MHz, both phases), departing from BeebEm's poll-based model. The ADLC is ticked every 2MHz half-cycle with status bits updated synchronously on E-clock edges and NMI asserting on the same cycle as the triggering condition. The serial bit-level domain (TxC/RxC) is abstracted to byte-level timed events since Beebium uses AUN-over-UDP, not a real Econet wire. Byte trickle rate remains configurable (default 128 half-cycles per byte, ~32 us). See "Cycle-Accurate ADLC Design" section for full details.

2. ~~**Clock detection**~~ **Resolved.** DCD (SR2b5) reflects `!backend.is_connected()`: high when disconnected (no clock), low when connected. CTS reflects `!(backend.is_connected() && CR2b7_RTS)`. The NFS ROM polls DCD during boot and reports "No Clock" when DCD is high. This is implemented and verified — see `test_boot_econet.cpp` for "No Clock" boot test.

3. **Multi-network support**: Any net number 0-255 can be mapped (`map=`, the map file, subnet rules) and a station declares its own net with `--aun net=N` (default 0); see "Local Econet net number". MASSAGENETS (bit-7 translation) is not implemented. Sufficient for current needs.

4. ~~**ROM licensing**~~ **Resolved.** The original copyright holder (Acorn Computers) is defunct. While the ROMs are technically still under copyright, there is no entity to enforce it. Widespread retro-computing community practice (distribution via mdfs.net, stardot.org.uk, etc.) demonstrates essentially zero risk. Beebium does not currently bundle NFS/ANFS ROMs but could do so if convenient.

5. ~~**Broadcast announcement format**~~ **Resolved differently.** Rather than an AUN broadcast announcement, peer discovery is done with mDNS / DNS-SD under the vendor-neutral `_aun._udp` service type, reusing the discovery machinery Beebium already had. See `docs/discussion/aun-mdns-peer-discovery.md`.

6. **Self-send prevention**: Not explicitly handled. The AunBackend will send packets to any configured peer address, including one that maps to the local station. In practice this hasn't caused problems because Beebium instances use different UDP ports.

7. ~~**NACK handling**~~ **Resolved.** A `Nack` arriving in `DataSent` now abandons the transaction rather than letting the timer synthesise a successful acknowledgement, and the line is left to fall idle so the guest learns the transmission failed. This is the route by which a transport that cannot know a station is absent until it has tried — Piconet, whose firmware runs the wire handshake — reports failure after the fact; `PiconetBackend` emits a `Nack` for every non-OK `TX_RESULT`. See `docs/discussion/aun-robustness.md` defect 2.

8. ~~**Immediate operation data sizes**~~ **Resolved.** Verified against the NFS 3.34 ROM disassembly and BeebEm's implementation. Implemented in `FourWayHandshake::scout_payload_size()`: control byte 0x02 (POKE) → 8 bytes, 0x03-0x05 (JSR, UserProc, OSProc) → 4 bytes, all others → 0 bytes.

## Design Considerations

### Station Configuration (Avoiding BeebEm's Sequential Model)

BeebEm uses a sequential consumption model where each new instance takes the next entry from `Econet.cfg`. This creates launch-order dependencies and makes it awkward to restart a specific instance.

**Adopted approach for Beebium:**

`--station N` both enables Econet hardware AND sets station number:
```
beebium-model-b --station 254    # File server, Econet enabled
beebium-model-b --station 1      # Workstation
beebium-model-b                  # No Econet hardware fitted
```

This mirrors physical hardware — you either have the Econet interface fitted or you don't. The NFS ROM auto-detects hardware presence and behaves accordingly.

**Peer configuration:**
Peers are discovered over mDNS on a LAN; `--aun map=` remains for hermetic tests, hosts without a working mDNS responder, and WAN deployments.

`--station auto` chooses a free number at launch instead (see "Choosing a free station number at launch"). Preset configuration, runtime configuration over gRPC (`EconetService.EnableEconet` / `DisableEconet` / `SetStationId`, `AunService.AddPeer`) and LAN discovery (mDNS) are all in place.

### Usage Examples

**Connecting to a BeebEm file server (tested and working):**
```bash
# Start BeebEm with Econet.cfg containing:
#   AUNMODE 1
#   LEARN 0
#   AUNSTRICT 0
#   0 254 127.0.0.1 32768
#   0 101 127.0.0.1 10101

# Beebium workstation connecting to BeebEm file server
beebium-model-b --station 101 --aun port=10101:map=0.254@127.0.0.1@32768

# On the workstation:
# *NET
# *I AM SYST
# *.
```

**Two Beebium instances on the same machine:**
```bash
# Terminal 1: File server (station 254, port 32768)
beebium-model-b --station 254 --aun port=32768:map=0.1@127.0.0.1@32769

# Terminal 2: Workstation (station 1, port 32769)
beebium-model-b --station 1 --aun port=32769:map=0.254@127.0.0.1@32768
```

**Cross-subnet with explicit mapping:**
```bash
# Workstation connecting to a remote file server
beebium-model-b --station 1 --aun map=0.254@192.168.2.50@32768
```

**No Econet (DFS only):**
```bash
# Without --station, no Econet hardware is fitted
beebium-model-b --fdc acorn-1770 --floppy 0:games.ssd
```

## References

### Documentation (OCR'd text in docs/manuals_text/, datasheets in docs/datasheets/; both are local reference material, gitignored and not in the repository)

- **MC68B54 ADLC Datasheet** (Motorola) - the 6854 section of `docs/datasheets/MOTOROLA MICROPROCESSORS DATA MANUAL.pdf`
  - Complete register specifications, timing diagrams, programming considerations
  - Key insight: Status priority - test lowest priority conditions first (most frequent)
  - Stored vs Present status: DCD, Rx Abort, Rx Idle are OR of stored + present conditions
  - FIFO: 3-byte TX and RX FIFOs with pointer-based frame boundary tracking
  - E clock constraint: period between successive E pulses must be less than period of RxC/TxC
  - Key diagrams: Block diagram (Fig 1), Bus timing (Fig 6), TX/RX state diagrams (Fig 8a/8b), Status priority tree (Fig 10)
  - Bus timing table: MC68B54 cycle time min 0.5 us (= 2MHz max), E Low min 210ns, E High min 220ns

- **AUN Manager's Guide** (Acorn, 1992) - `docs/manuals_text/AUN_Managers_Guide/full_text.md`
  - AUN uses UDP + proprietary two-way handshake (not Econet's four-way)
  - IP address format: `1.network.net.station` (Class A, netmask &FFFF0000)
  - Uses RIP for routing, RevARP for client address discovery
  - Default isolated network address: `1.0.128.station`

- **DNFS Manual** (Acorn, 1984) - `docs/manuals_text/DNFS_Manual/full_text.md`
  - DNFS ROM contains both DFS 1.20 and NFS 3.60
  - Keyboard switch 1 selects DFS vs NFS at boot
  - Auto-detects Econet/DFS hardware presence

- **BBC Micro Advanced User Guide, Chapter 25** - `docs/manuals_text/Advanced_User_Guide/25_25._Floppy_Disc_and_Econet.md`
  - ADLC register addresses (&FEA0-&FEA3), station ID register (&FE18)
  - "The 68B54 ADLC is the central component in the Econet Interface circuit"
  - NMI auto-enabled by reading station ID register

- **BBC Micro Advanced User Guide, Chapter 28** - `docs/manuals_text/Advanced_User_Guide/28_28._The_One_Megahertz_bus.md`
  - 1MHz bus timing, bus stretching mechanism, double-accessing problem
  - NNMI pin (pin 6) connected directly to 6502 NMI input, pulled up to +5V with 3K3 resistor
  - NMIs triggered on negative-going edges

- **BBC Master New Advanced User Guide, Chapter 11** - `docs/manuals_text/BBC_Master-New-Advanced-User-Guide/11_11._Hardware.md`
  - Master-specific INTON/INTOFF addresses (&FE38/&FE3C vs Model B's &FE18/&FE20)

- **BBC Master CMOS RAM layout** (from BeebEm `Rtc.cpp` lines 73-77)
  - Byte 0x0E: Econet station number (`*SETSTATION`)
  - Bytes 0x0F-0x12: File/printer server station and network numbers
  - Protected byte — cannot be written via OSBYTE 162; requires `*SETSTATION` or direct VIA access

- **AUN Manager's Guide** - `docs/manuals_text/AUN_Managers_Guide/full_text.md` (lines 2485-2522)
  - `*SETSTATION` command documentation (sets station number in CMOS, range 2-254)

- Econet Advanced User Guide (Acorn, 1988)

### Code References

- BeebEm Windows (primary reference): `/Users/rjs/Code/beebem-windows/Src/Econet.cpp` + `Econet.h`
  - Most recently maintained version (~2720 lines)
  - Full AUN support (added 2009), 10-state handshake FSM
  - ADLC integration via `BeebMem.cpp` (INTON/INTOFF, register read/write)
  - NMI handling in `6502core.cpp` (EconetPoll called after each instruction)
- BeebEm macOS: `/Users/rjs/Code/beebem-mac/Src/Econet.cpp`
  - Structurally identical to Windows; `#ifdef __APPLE__` for platform differences
- MAME: `/Users/rjs/Code/mame/src/devices/machine/mc6854.cpp` + `mc6854.h`
  - ~985 lines; cycle-accurate ADLC with both bit-level and frame-level interfaces
  - Clean `uint16_t` FIFO entries with metadata in upper bits (adopted for Beebium)
  - 7-state frame field machine tracking address/control/data phases (adopted for Beebium)
  - Full bit-level RX: zero deletion, flag detection, abort detection, shift register
  - Extended addressing (AEX) and extended control (CEX) field handling
  - Unimplemented: PSE, stored/present status, CRC (hardcoded), loop mode, NRZ
  - Used for Thomson nano-network extension (up to 32 computers at 500 Kbps)
- Pi Econet Bridge: https://github.com/cr12925/PiEconetBridge

### Beebium Integration Points

- `src/core/include/beebium/BusStretching.hpp` — Econet at index 5 marked "fast" (no stretching), confirms 2MHz
- `src/core/include/beebium/Machine.hpp` — `Machine::step()` tick ordering, NMI polling, `kDiscNmiDeviceMask`
- `src/core/include/beebium/NmiAggregator.hpp` — `NmiSource` concept, `NmiBinding`, multi-source NMI aggregation
- `src/core/include/beebium/ClockConcepts.hpp` — `ClockSubscriber`, `StaticRateSubscriber` concepts
- `src/core/include/beebium/ClockBinding.hpp` — `should_tick()` based on static/dynamic clock rate
- `src/core/include/beebium/Via6522.hpp` — Existing 2MHz peripheral model (both edges, both phases)

### NFS ROM Internals

- **NFS Workspace Layout** (J.G. Harston): https://mdfs.net/Misc/Source/Acorn/NFS/NFSWorkSp
  - &00C0-&00CB: 12-byte NetTx and NetRx control block for NetFS_Op
  - (&9A): Current NetTx control block pointer
  - (&A0): Block to be transmitted (NMI workspace)
  - (&9E): Private workspace 2 — receive buffers at offsets &00, &0C, &18, &24 (12-byte structures)
  - (&A4): Open port buffer pointer

- **What the ROM requires of the ADLC** — confirmed against the annotated
  disassemblies at `/Users/rjs/Code/acornaeology/acorn-nfs` (ANFS 4.18
  addresses). Read this before changing anything in `Mc6854`'s interrupt path:

  - **The handshake window has no software escape.** `poll_adlc_tx_status`
    opens with `ASL tx_complete_flag / BCC` (&98C9-&98CC), an unbounded spin on
    a flag written only by NMI paths. The ROM has watchdogs either side — the
    pre-transmit INACTIVE poll (24-bit counter → "Line Jammed") and
    `wait_net_tx_ack` (~22s → "No reply") — but `tx_retry_count`'s 255 retries
    bound nothing, because each attempt's spin is itself unbounded. An
    emulator that gets the TX-completion or line-idle interrupt wrong
    therefore produces a **hung machine**, not a wrong error.
  - **A receive control block is one-shot.** `rx_complete_update_rxcb` ORs &80
    into byte 0 of the RXCB (&83D8), and the slot scanner at
    `scout_ctrl_check` matches only control byte &7F exactly — so &FF matches
    nothing. A retransmitted reply walks the port list, matches no slot, and
    is discarded silently at `discard_no_match`. The guest can never answer a
    duplicate; the transport must.
  - **"not present" vs "not listening" names the reporting code path, not the
    failure.** `*I AM` probes with a MachinePeek (ctrl &88, port 0) whose
    return path `fixup_reply_status_a` rewrites &41 to &42 and selects
    " not present" (&982A) unconditionally; the general `send_net_packet` path
    selects " not listening" (&980F) at `classify_reply_error`. Neither string
    is diagnostic of what actually went wrong.

- **Page &0D Usage** (J.G. Harston): https://mdfs.net/Misc/Source/Acorn/NFS/PageD
  - &0D3D-&0D40: Incoming scout data (src_stn, src_net, ctrl, port)
  - &0D4A: Control status byte
  - &0D4B-&0D4C: Address in DNFS ROM of handler for next NMI
  - &0D62: OSWORD busy flag (0=busy, &80=idle)

### Online Resources

- J.G. Harston's Econet pages: http://mdfs.net/Docs/Comp/Acorn/Econet/
- Acorn NFS Disassembly https://acornaeology.uk/acorn-nfs/
- BeebWiki Econet documentation
- StarDot forums (retro computing community)
