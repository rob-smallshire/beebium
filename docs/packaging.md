# Packaging and Distribution

How the Beebium server is packaged for distribution, and how the clients are
distributed separately. The driving use case is running the headless emulator
as a **test environment for BBC Micro software in CI** (and locally): a user
installs the server, then drives it from the Python or TypeScript client.

For how an installed server discovers ROMs and presets at runtime, see
[Deployment and Resource Discovery](deployment.md). For embedding the servers in
the macOS `.app`, see [macOS App Packaging](macos-app-packaging.md).

## Distribution model

| Component | Channel | Status |
|-----------|---------|--------|
| Server (headless core) | Self-contained `.deb` (apt) + `.tar.gz` (everything else) | **Done** (Linux, both arches) |
| Server (macOS) | Homebrew tap `rob-smallshire/homebrew-beebium`, formula `beebium-server` | **Done** (arm64 CI-gated; Intel best-effort); tap pinned to each release automatically on publish |
| Server (Windows) | Self-contained `.zip` (built + smoke-tested in CI, attached to the release) + Scoop bucket + WinGet | **Done** (`.zip` in CI/release); Scoop bucket + WinGet pending |
| App (Linux GUI) | Per-distribution, per-arch `.deb` (`beebium-client`, release asset) for Debian 13 (trixie) with Raspberry Pi OS trixie, and Ubuntu 26.04 | **Done** (built and smoked in CI on every push, attached to the release) |
| App (macOS GUI) | Signed + notarized per-arch DMG (release asset) + Homebrew cask `beebium-gui` | **Done** (cask + DMG); Developer ID signed/notarized, cask synced automatically on publish; needs macOS 13+ |
| App (Windows GUI) | Self-contained per-arch `.zip` (x64, arm64; release asset) + Scoop `beebium-gui` | **Done**, unsigned; the manifest is synced automatically on publish |
| Python client | PyPI (`beebium`) | Planned |
| TypeScript client | npm (`@beebium/client`) | Planned |

The server and the clients are deliberately distributed through **different**
channels (system package manager for the server, language ecosystems for the
clients). A user installs the server one way and `pip install beebium` /
`npm install @beebium/client` separately; that is expected and fine.

## Releasing: tag to published channels

Cutting a release is `uvx bump-my-version bump <part>` (edits every embedded
version, commits, tags `v<version>`) then `git push --follow-tags`. **That is the
only manual step.** Pushing the tag fires `release.yml`, which runs the whole
tail automatically:

1. builds and verifies every server package (Linux `.deb`/`.tar.gz`/`.rpm`, the
   macOS formula and bundles, the Windows `.zip`) and every app package;
2. assembles a **draft** GitHub Release with the assets attached (the draft is
   the assembly point, behind the publish-boundary gate);
3. publishes the Python client and the beebium-server platform wheels to PyPI;
4. once **every** gate above is green, `publish-release` flips the draft to
   published (`gh release edit --draft=false`, workflow `GITHUB_TOKEN`);
5. `sync-channels.yml` runs in the same workflow (a `workflow_call` chain from
   `release.yml`) and pins both package managers to the version.

`sync-channels.yml`:

1. checks out the release **tag** (so the sync scripts and the canonical
   formula/manifest are the ones that shipped with that release);
2. pins the Homebrew tap (`rob-smallshire/homebrew-beebium`): the
   `beebium-server` **formula** (`packaging/homebrew/sync-tap.sh`) to the release
   source tarball + its `sha256`, and the `beebium-gui` **cask**
   (`packaging/homebrew/sync-gui-cask.sh`) to the two published DMG assets + their
   per-arch hashes — the cask is a clean no-op when a release carries no DMGs;
3. pins the Scoop bucket (`rob-smallshire/scoop-beebium`) to the published
   Windows `.zip` assets + hashes: `beebium-server`
   (`packaging/scoop/sync-bucket.sh`) and the app, `beebium-gui`
   (`packaging/scoop/sync-gui-bucket.sh`), a clean no-op when a release carries no
   Windows app;
4. commits (server and app separately, `beebium-server <v>` / `beebium-gui <v>`)
   and pushes each repo.

The workflow writes to those two repos over SSH using **deploy keys** (secrets
`HOMEBREW_TAP_DEPLOY_KEY` / `SCOOP_BUCKET_DEPLOY_KEY`, one per target repo),
passed through the `workflow_call` with `secrets: inherit`, not the workflow
`GITHUB_TOKEN`. Each job is **idempotent**: if the target already pins the
version it is a green no-op. Runs are serialised (`concurrency: sync-channels`).

**Why the chain is explicit.** `release.yml` calls `sync-channels.yml` directly
rather than letting the `release: published` event trigger it, because that event
does **not** fire for a release published by a workflow's `GITHUB_TOKEN` (GitHub's
anti-recursion rule keys off the release's creator, not its publisher — verified
live). `sync-channels.yml` keeps a `release: published` trigger as belt-and-braces
for **hand-made or PAT-created** releases, which the rule does not suppress.

**Failure mode.** Because publishing is gated on the entire release being green,
a failure anywhere leaves the release a **draft** and the channels untouched —
recoverable by publishing the draft and re-running the sync.

The old laptop steps — running `sync-tap.sh` / `sync-bucket.sh` by hand against
local tap/bucket checkouts after each release — are gone.

To re-sync a version by hand (e.g. after fixing a channel repo), use
`sync-channels.yml`'s `workflow_dispatch` with a bare `version` input (e.g.
`0.1.3`). The GitHub Release for that version must already be **published** —
dispatch fails early with a clear error if it is still a draft, because the Scoop
asset URL 404s for drafts.

Once released and synced, `release-smoke.yml` (manual, `version` input) installs
the version end-to-end from the public download URLs and package managers on
clean runners.

## Repositories and where things live

Packaging now spans **two repositories**. Knowing which is which avoids editing
the wrong copy of the formula.

### The monorepo — `rob-smallshire/beebium`

This repo (where you are reading) holds the source and **all the packaging
inputs**. Nothing here is the published Homebrew formula; this is where packaging
is authored and tested.

```
beebium/
├── CMakeLists.txt                 # install rules + CPack feed the packages
├── cmake/BeebiumPackaging.cmake   # CPack config (.deb + .tar.gz)
├── cmake/BeebiumCPackOptions.cmake# per-generator layout (deb=/opt, tgz=relocatable)
├── triplets/                      # static vcpkg triplets (linux/osx/windows-static-md)
├── docker/linux-bundle/           # static-bundle build (the Linux .deb/.tar.gz)
├── scripts/smoke-installed-tree.sh
├── scripts/verify-server-wheel.sh # install a server wheel + the client, run the user path
├── packaging/
│   ├── debian/{postinst,prerm}    # .deb maintainer scripts
│   ├── smoke/test_smoke.py        # client-drives-installed-server interaction smoke
│   ├── windows/make-zip.ps1       # assemble the Windows .zip from the install tree
│   ├── windows/make-client-zip.ps1   # publish and zip the Windows app
│   ├── windows/smoke-client-zip.ps1  # open the Windows app from its .zip and check it
│   ├── windows/beebium.iss           # the installer, for Inno Setup
│   ├── windows/make-installer.ps1    # make it from the app's and the server's .zips
│   ├── windows/smoke-installer.ps1   # install, run, replace and uninstall it
│   ├── scoop/
│   │   ├── beebium-server.json    # CANONICAL Scoop manifest (synced into the bucket)
│   │   ├── beebium-gui.json       # CANONICAL Scoop manifest of the Windows app
│   │   ├── sync-gui-bucket.sh     # pin a released app's .zips into the Scoop bucket
│   │   └── sync-bucket.sh          # pin a released .zip into the Scoop bucket
│   └── homebrew/
│       ├── beebium-server.rb      # CANONICAL formula (source of truth, reviewed/CI'd)
│       ├── test-formula.sh         # build/install/test/audit against the working tree (--audit-only: just the audit)
│       └── sync-tap.sh             # pin a release into the tap (below)
└── .github/workflows/
    ├── linux-packages.yml         # build + smoke the Linux packages
    ├── macos-package.yml          # build/test/audit the Homebrew formula (arm64)
    ├── windows-package.yml        # build + smoke the Windows .zip
    ├── release.yml                # tag -> all packages + verified draft Release
    ├── sync-channels.yml          # publish -> pin the tap + bucket to the release
    └── release-smoke.yml          # post-publish end-to-end install from public channels
```

### The tap — `rob-smallshire/homebrew-beebium`

A **separate GitHub repo** that Homebrew clones when a user runs
`brew tap rob-smallshire/beebium`. It holds the **published** formula and the tap
README. Locally it lives under the Homebrew prefix, not beside this repo:

```
/opt/homebrew/Library/Taps/rob-smallshire/homebrew-beebium/
├── Formula/beebium-server.rb   # the PUBLISHED formula users install
├── README.md                   # tap landing page (install instructions, status)
└── .github/workflows/          # bottle-building CI (brew test-bot / pr-pull)
```

### How the two formulae stay in sync

`packaging/homebrew/beebium-server.rb` (monorepo) is the source of truth;
`Formula/beebium-server.rb` (tap) is a published copy pinned to a release. They
are connected by `packaging/homebrew/sync-tap.sh <version> <tap-checkout>`, which
fetches the release source tarball, computes its `sha256`, and writes the pinned
formula into the tap's `Formula/`. **Edit the canonical copy in the monorepo**,
validate it (`packaging/homebrew/test-formula.sh`) — the tap is then pinned to
each release automatically by `sync-channels.yml` (see
[Releasing](#releasing-tag-to-published-channels)), never by hand-editing the
tap's formula. (The `head` spec in the canonical formula means
`brew install --HEAD beebium-server` builds from the monorepo's `master`
directly, independent of any pinned release.)

## The self-contained static bundle (Linux)

The Linux server is shipped as a **self-contained, statically linked bundle**:
gRPC, protobuf, abseil, OpenSSL, re2, c-ares and zlib are linked **statically**
(via vcpkg), so the only dynamic dependencies are the base system libraries
(`libc`, `libstdc++`, `libgcc_s`, `libm`). This decouples the bundle from
whatever versions of those libraries a given distro ships, so one artifact per
architecture runs across distros.

### Why static, not a system-integrated `.deb`

A `.deb` that `Depends:` on the distro's `libgrpc++`/`libprotobuf` would tie the
server to each distro's library versions and couple it to the host's glibc
generation. The static bundle avoids both: it runs on any distro with a
new-enough glibc, which is exactly the heterogeneity CI inflicts. It also pins
the server's gRPC at build time, which is the right behaviour for the
cross-language compatibility story (see
[Versioning and Protocol Compatibility](versioning-and-compatibility.md)).

### The glibc floor

The bundle still links glibc dynamically (a fully static glibc breaks `dlopen`
and NSS, and Beebium `dlopen`s its plugins). A binary linked against an *older*
glibc runs on any *newer*-glibc system, so the bundle is built in a
**`debian:trixie`** container (glibc 2.41). Trixie is the oldest distribution a
Beebium client ships for, and the floor covers Debian 13, Raspberry Pi OS
(Trixie), Ubuntu 26.04, current Fedora and Arch. It does not cover Ubuntu 22.04
or 24.04 (glibc 2.35 and 2.39) or Raspberry Pi OS (Bookworm): the bundle does not
run there. Building natively on the target distro would invert this and break
portability, so we never do that.

The image's compiler, GCC 14, is the compiler floor too. The self-hosted arm64
lane of `ci.yml` (Raspberry Pi OS Trixie) builds and tests with it natively, and
the bundle build proves it again; the hosted "Build and Test Server (Linux)"
lane builds with its Ubuntu image's default compiler, so it covers the newest
GCC. A move of the floor changes the Dockerfile's `BASE`, the arm64 runner's OS
and the wheel tags (`manylinux_2_41_*` in `release.yml`) together.

### mDNS advertisement without a runtime dependency

The Linux server advertises itself over mDNS (DNS-SD `_beebium._tcp`) via Avahi,
so frontends auto-discover it. To keep the "only base libraries" property above,
`libavahi-client` is **loaded at runtime with `dlopen`**, not linked: the Avahi
headers are used at build time (the build container installs
`libavahi-client-dev`), but the shipped binary has no `libavahi-client`
dependency, so `dpkg-shlibdeps` does not add one to the `.deb`. When
`avahi-daemon` and `libavahi-client.so.3` are present at runtime (the default on
Raspberry Pi OS, Debian, and Ubuntu) the server advertises; otherwise it
degrades silently to a no-op. See
[Service Advertisement](plans/service-advertisement.md) for the advertiser's
design and [networking.md](networking.md) for the browse-side status.

### Architectures

Both `amd64` and `arm64` are first-class. The `arm64` CPU floor is the
Raspberry Pi 4 / 400 (Cortex-A72, baseline ARMv8-A): the build uses default
`aarch64` codegen with no `-mcpu` tuning, so one `arm64` bundle runs across
Pi 4 / 400 / 5. Raspberry Pi support requires a 64-bit OS image (Pi OS 64-bit or
Ubuntu for Pi); the 32-bit default image is not supported.

## The Linux desktop client (`beebium-client`)

The Linux app (`clients/linux`, Qt 6) ships as a `.deb` of its own for each
distribution it is built for, `beebium-client_<version>.<distro>_<arch>.deb`
for `debian13` and `ubuntu26.04`, each for `amd64` and `arm64`, beside the
server packages and never overlapping them. The package's Version carries the
distribution as a tilde suffix (`0.16.0~debian13`), which sorts below a plain
`0.16.0`; the file name has a dot there instead, because GitHub rewrites `~`
to `.` in release asset names, so the file is named as it is published. The
suffix comes from the CMake cache variable `BEEBIUM_CLIENT_PACKAGE_DISTRIBUTION`,
the third argument of `build-package.sh`; a local build without it gets the
plain version and file name. Unlike the server it is an ordinary distribution
package:

- **What it installs, under `/usr`:** the program, `/usr/bin/beebium`; its
  desktop entry, `/usr/share/applications/org.beebium.Beebium.desktop`, which
  opens a saved machine's document, a `.beebium-preset` file or a
  `beebium://` link; the MIME types of those two documents,
  `/usr/share/mime/packages/org.beebium.Beebium.xml`; its AppStream metainfo,
  `/usr/share/metainfo/org.beebium.Beebium.metainfo.xml`; and the icon, "The
  Shape of Beebium" cut to the hicolor sizes by `scripts/logo`. The files are
  in `clients/linux/packaging/`, the install rules and the CPack stanza at the
  end of `clients/linux/CMakeLists.txt`.
- **Built per distribution, not static:** it links the distribution's Qt 6
  and gRPC, so it is built on each distribution it is for: Debian 13
  (trixie), which serves Raspberry Pi OS trixie too, as they share the
  archive's libraries, and Ubuntu 26.04 (#259). A package for one cannot
  install on the other: their abseil, gRPC and Qt are different builds.
  Ubuntu 24.04 and Debian bookworm ship a Qt older than the 6.7 it needs.
- **Depends:** derived by `dpkg-shlibdeps` from the program, never written by
  hand, apart from what Qt loads at run time, which it cannot see: the
  Wayland platform plugin (`qt6-wayland`) and the Vulkan loader
  (`libvulkan1`). The display uses QRhi, a semi-private Qt API, so the
  package depends on the exact Qt build (`qt6-base-private-abi`): a release
  is built against the archive's current Qt.
- **Recommends, not Depends, the servers:** the client finds them itself (its
  settings, `PATH`, `/opt/beebium/bin`), and says what to do when it finds
  none. It also recommends `avahi-daemon` and `libavahi-client3`, which
  discovery loads at run time, and `qt6-gtk-platformtheme`: the client sets
  no style, palette or font of its own and takes them from Qt's platform
  theme. Where a desktop sets none up for Qt 6 (plain Debian trixie under
  labwc or another wlroots compositor), the client falls to Qt's generic
  theme, Fusion with a light palette, whatever the GTK theme; with the GTK
  platform theme it follows the GTK theme. Raspberry Pi OS's own session
  sets qt6ct through `QT_QPA_PLATFORMTHEME`, which already carries its
  palette and font, so there the GTK theme is used only when that variable
  says `gtk3`.
- **No maintainer scripts:** the desktop, MIME and icon caches are refreshed
  by the distribution's dpkg triggers.

**The Qt private-ABI pin.** The display draws with `QRhiWidget`, part of Qt's
semi-private QRhi API, which Qt does not keep binary-compatible across its own
builds; Qt exports it as private API (the `Qt_6_PRIVATE_API` symbol version)
even in Qt 6.10. `dpkg-shlibdeps` therefore adds `qt6-base-private-abi (=
6.8.2)` on trixie and `(= 6.10.2)` on Ubuntu 26.04: the `.deb` installs only
beside the exact Qt build it was compiled against, which is why it is built
per distribution even though its other libraries could be bundled. Debian
stable (trixie) and Raspberry Pi OS trixie hold Qt at 6.8.2 for the life of the
release, taking patch fixes without changing that version, and an Ubuntu LTS
does the same, so their users are unaffected. On testing or unstable, whose Qt moves on, the package becomes
uninstallable until it is rebuilt, and that is not supported. If either
distribution ever moves its release to a new Qt point release, the client must
be rebuilt and re-released against it. That is why CI installs the archive's current packages
on every run and caches nothing built. The smoke job prints the Qt version the
package resolved to, so a mismatch shows in the log.

`.github/workflows/linux-client-package.yml` (on `workflow_dispatch`, and on
`workflow_call` from `ci.yml` on every push and from `release.yml`) runs these
steps for each distribution, in its container (`debian:trixie`,
`ubuntu:26.04`), on `ubuntu-latest` (`amd64`) and `ubuntu-24.04-arm`
(`arm64`). It checks the `.deb`'s Package, Version and Architecture against
its file name, uploads it as `linux-client-<distro>-<arch>`, and smokes it in
a fresh container of the same distribution, so the build's `-dev` packages
cannot satisfy a dependency the `.deb` fails to declare. Both distributions
use the same scripts and the same package names.

To build and check it locally, as CI does, in a Debian trixie or Ubuntu 26.04
container from the repository root:

```bash
clients/linux/ci/install-build-deps.sh      # as root: the build dependencies
clients/linux/ci/build-package.sh build 4   # configure, build, test, cpack (add debian13 or ubuntu26.04 for the suffix)
clients/linux/ci/smoke-package.sh build/beebium-client_*.deb  # as root, ideally a fresh container
```

The smoke installs the package with `apt` so its Depends resolve, runs it,
validates the desktop entry and metainfo, and removes it, failing if anything
is left under `/usr`.

## The macOS Homebrew formula

The macOS server is distributed through a Homebrew tap
(`rob-smallshire/homebrew-beebium`, formula `beebium-server`). Unlike the Linux
bundle, it is a **source build against Homebrew's own grpc/protobuf/abseil** —
the idiomatic Homebrew approach — rather than a static bundle.

### Tap layout and naming

A tap is a single GitHub repo (`homebrew-<name>`; the `homebrew-` prefix is
stripped in `brew` commands) that can hold any number of formulae and casks. One
repo — `rob-smallshire/homebrew-beebium`, tapped as `rob-smallshire/beebium` —
holds **everything Beebium ships through Homebrew**; separate repos are not
needed:

```
homebrew-beebium/
├── Formula/
│   └── beebium-server.rb     # headless backend (CLI, build-from-source)
└── Casks/
    └── beebium-gui.rb        # macOS GUI app (signed + notarized DMG)
```

The packages are installed independently:

```
brew install rob-smallshire/beebium/beebium-server   # backend only
brew install --cask rob-smallshire/beebium/beebium-gui   # macOS GUI app
```

**Naming decision:** the backend is `beebium-server` and the macOS GUI is
`beebium-gui`; the bare `beebium` token is left unclaimed. The names are
deliberately symmetric and descriptive so neither component squats the project's
bare name — consistent with Beebium's headless-core identity, where the GUI is
one of several frontends rather than "the" application. (A cask token
conventionally mirrors an app's display name, which would pull the GUI toward a
bare `beebium`; that is rejected here precisely because casks are macOS-only and
the bare name should not resolve to one platform's frontend.) The only hard
Homebrew constraint is that a formula and a cask in the same tap must not share a
token, or `brew install <token>` becomes an ambiguous formula-vs-cask choice;
distinct `-server`/`-gui` tokens avoid that entirely. The macOS app currently
embeds its own server binaries; if that changes, the cask can
`depends_on formula: "rob-smallshire/beebium/beebium-server"` while staying
separately installable.

### Why source-build, not static

Static-linking gRPC was historically forced on macOS by the "duplicate gRPC
runtime" crash: when both the server and a dlopened plugin embedded gRPC/abseil,
serving a plugin-hosted service segfaulted in `ExecCtx::Run`. Since the
**ExtensionRpc channel** landed, plugins no longer host gRPC services — they link
only `libbeebium_extension_api` and the shared `libprotobuf`, so only the core
links gRPC. The duplicate-runtime hazard is gone, and the formula can simply
`depends_on "grpc"` and friends and build from source.

The build needs no special toolchain: `CMakeLists.txt` already prefers CONFIG-mode
`find_package(Protobuf)` / `find_package(gRPC)` (Homebrew's), and
`nlohmann_json` is resolved the same way (`find_package(nlohmann_json CONFIG)`),
falling back to the pinned `FetchContent` copy only when no package is installed
— Homebrew's build sandbox forbids `FetchContent` network access, so the packaged
`nlohmann-json` is used there.

### Accepted gRPC-skew trade-off

A Homebrew-installed server links Homebrew's gRPC, which floats with the tap's
`grpc` formula, while a client may be installed independently (uv/pip, npm) or on
a different host/OS entirely. That skew is acceptable: gRPC keeps the wire
protocol cross-version compatible, and the connect-time **protocol-fingerprint
handshake** (see [Versioning and Protocol
Compatibility](versioning-and-compatibility.md)) rejects any *schema* mismatch.
Server and client version numbers need not match across the wire.

### Keg layout

The formula installs the whole relocatable tree under `libexec` and symlinks
the multi-call `libexec/bin/beebium-server` and every per-model name beside it
(`beebium-model-*` and `beebium-master-*`) into `bin`, so only the servers land
on the user's `PATH` (not `bin/extensions/`):

```
<keg>/
├── bin/{beebium-server, beebium-model-b, ...}  # symlinks -> ../libexec/bin/<name>
└── libexec/
    ├── bin/beebium-server                # the one real binary, all eight models
    ├── bin/{beebium-model-b, ...}        # relative symlinks -> beebium-server
    ├── bin/extensions/<name>/{<plugin>.dylib, manifest.json}
    ├── lib/{libbeebium_extension_api.dylib, libbeebium_extension_ui_proto.dylib}
    └── share/beebium/{roms,presets,discs}/
```

Discovery follows the `bin` symlink to the real binary's on-disk location (via
`_NSGetExecutablePath`), then resolves extensions, the ABI dylibs (via the
`@loader_path/../lib` install RPATH), ROMs and presets relative to it — the same
mechanism the Linux `/usr/bin` symlinks rely on.

`list-presets` is per model: each server lists only its own machine's presets,
so a variant's built-in presets show up only through that variant's binary (for
example, `model-b-integra-b-disc` via `beebium-model-b-integra-b list-presets`).

### Files and validation

- `packaging/homebrew/beebium-server.rb` — the canonical formula, kept in the
  monorepo for review and CI.
- `packaging/homebrew/test-formula.sh` — packages the working tree into a
  GitHub-style source tarball, pins a throwaway formula at it, then
  `brew install --build-from-source` + `brew test` + `brew audit --strict` +
  an extension-discovery check. Run locally or in CI; both run identical steps.
  With `--audit-only` it stops after `brew audit --strict`, installing nothing;
  `ci.yml`'s `homebrew-formula-audit` job runs that on every push, so an audit
  failure shows on master rather than first at a tag.
- `packaging/homebrew/sync-tap.sh <version> <tap-checkout>` — fetches the
  released source tarball, computes its `sha256`, and writes the pinned formula
  into the tap's `Formula/`. It is run by `sync-channels.yml` at release time,
  against a fresh clone of the tap; the workflow commits and pushes the result.

Publishing the GitHub Release pins the tap automatically (see
[Releasing](#releasing-tag-to-published-channels)); the old hand-run of
`sync-tap.sh` on a laptop is gone. Author + validate the canonical formula here,
then let the release drive it live.

### Current state and remaining macOS work

The tap (`rob-smallshire/homebrew-beebium`) is **live and synced to `v0.1.0`**:
the formula's `url` points at the `v0.1.0` source tarball with the real pinned
`sha256` (`packaging/homebrew/sync-tap.sh`), so the **stable
`brew install beebium-server`** path works today — it builds from source, puts
every server on `PATH`, and discovers all extensions. This is validated
end-to-end on a clean runner by the macOS leg of `release-smoke.yml`. (The
`--HEAD` build-from-`master` path also works, via the formula's `head` URL.)

The one remaining piece is performance, not availability:

- **Bottles.** Until bottles exist, every `brew install` compiles beebium-server
  from source (~1 min locally, a few minutes on slower runners) — acceptable for
  dev, undesirable at CI scale. The `brew tap-new` scaffolding already added a
  bottle-building workflow to the tap; enable it (PR -> `brew test-bot` builds
  bottles per macOS runner/arch -> `pr-pull` uploads them and adds the `bottle do`
  block to the formula). After that, installs pour a pre-built binary and only
  unsupported macOS versions (or `--build-from-source`) compile.

A self-contained macOS `.tar.gz` (Homebrew-free, for macOS CI that wants the same
download-and-run experience as Linux) is a possible later addition; it needs the
vcpkg-static build path rather than the Homebrew-deps build.

## Windows

The Windows server is shipped as a **self-contained `x64-windows-static-md`
ZIP**, built, smoke-tested and attached to the release **in CI**
(`windows-package.yml`), and installed via a **Scoop bucket**. The approach
mirrors the Linux/macOS strategy — a self-contained artifact plus a
package-manager front end. For people who just want the app there is an
**installer**, `Beebium-<version>-windows-<arch>-setup.exe`, with the app and the
server in it. What remains is WinGet and signing.

Note the two distinct Windows builds: the **normal CI** (`ci.yml`) still links
the vcpkg `x64-windows` libraries *dynamically* (copying the gRPC/protobuf/abseil
DLLs next to the executables to run the test suite); the **packaging** build uses
the static triplet below so the shipped `.zip` is self-contained.

### Server: a self-contained `.zip`

The primary artifact is a **self-contained ZIP**, the direct analogue of the Linux
`.tar.gz`: extract, put on `PATH`, run — no installer, no admin, ideal for CI. It
is produced by the same CPack machinery (the ZIP generator).

Self-containment uses a **static vcpkg triplet**, just like Linux/macOS, instead
of shipping a pile of DLLs:

- `x64-windows-static-md` — folds gRPC/protobuf/abseil into the executables and
  plugin DLLs but keeps the **dynamic CRT**, whose DLLs `make-zip.ps1` puts
  beside the server, so nothing has to be installed first.
- `x64-windows-static` — folds the CRT in as well: zero external dependency,
  larger binaries.

Either gives the Linux bundle's benefits: one artifact decoupled from system
library versions, with gRPC pinned at build time (good for the protocol
fingerprint story). The `x64-windows-static-md` overlay triplet
(`triplets/x64-windows-static-md.cmake`) sits alongside the four static
linux/osx triplets.

### Distribution channels

- **Scoop** — the best fit for a headless dev/CI tool: user-scoped, no admin, and
  a "bucket" is the exact analogue of the Homebrew tap (a small repo of JSON
  manifests pointing at the release ZIP, with autoupdate). A `scoop-beebium`
  bucket repo would mirror `homebrew-beebium`. Lead with this.
- **WinGet** — Microsoft's official manager, built into Windows 10/11, so the
  broadest reach. Submit a manifest to `microsoft/winget-pkgs` (PR-based) or
  self-host; automatable with `wingetcreate`. Second priority, for discoverability.
- **Chocolatey** — entrenched in enterprise CI but older and admin-oriented; not
  pursued.

### Code signing (Authenticode)

Unlike Linux, unsigned Windows executables trip SmartScreen/Defender on download —
the counterpart to macOS notarization. Since OV certificates without hardware
tokens were withdrawn in 2023, the current route is **Azure Trusted Signing**
(Microsoft's managed service, now called Azure Artifact Signing): about $10 a
month, no hardware token, with a GitHub Actions integration. It is open to
verified organisations in the UK, the EU, the US, Canada and some other
countries, and to individuals in the US and Canada only (December 2026). A
signature does not silence SmartScreen at once: the publisher earns a reputation
with downloads. Signing matters more for the GUI (end users download it) than
the server (devs/CI tolerate a warning), but is worth doing for both.

Nothing is signed yet: the certificate is a decision to be made. For the app the
step belongs in `make-client-zip.ps1`, between the publish and the zip, on
`Beebium.exe` and the project's own DLLs; for the server in `make-zip.ps1`; for
the installer in `make-installer.ps1`, on the installer and, through Inno Setup's
`SignTool`, its uninstaller.

### The Windows desktop client (`beebium-gui`)

The Windows app (`clients/windows`, WinUI 3) ships as
`Beebium-<version>-windows-x64.zip` and `-arm64.zip`:

- **Self-contained and unpackaged:** the .NET and Windows App runtimes are in the
  `.zip`, with the app at its root. It needs no redistributable. The servers are
  not in it: the app runs those in a folder chosen in the app, else in a folder
  `server` beside it (the installer's), else on the `PATH`.
  The two runtimes are Microsoft's, under their own licences (.NET MIT, the
  Windows App SDK runtime under Microsoft's terms); Beebium's GPL covers
  Beebium alone and claims nothing over them. The `.zip` carries their
  notices, and the README's License section says the same.
- **`packaging/windows/make-client-notices.ps1`** writes those notices,
  `THIRD-PARTY-NOTICES.txt`, for every package the publish's
  `Beebium.deps.json` lists, from the texts in the NuGet packages. For packages
  that ship none, `packaging/windows/client-licences/` has them. A package with
  neither stops the build: add its text there.
- **`packaging/windows/make-client-zip.ps1`** publishes and zips one
  architecture, on a host of either. The version is
  `clients/windows/Directory.Build.props`, which bump-my-version edits.
- **`packaging/windows/smoke-client-zip.ps1`** opens the app from its `.zip`: the
  home window, the registration with Windows, a second start handing over to the
  first, and `--unregister`.
- **`.github/workflows/windows-client-package.yml`** runs the first for both
  architectures on `windows-2022` and the second on a clean runner of each
  (`windows-2022`, `windows-11-arm`). `windows-client.yml` calls it when the
  client changes, `release.yml` to attach the `.zip` files.
- **`packaging/scoop/beebium-gui.json`** is the canonical Scoop manifest. It
  depends on `beebium-server`, makes the Start menu shortcut, and registers the
  app for `beebium://` links and saved machines, undoing that on uninstall.
  `sync-gui-bucket.sh` pins it to a published release, and does nothing for a
  release without the app.

### The Windows installer

`Beebium-<version>-windows-<arch>-setup.exe`, for x64 and ARM64, is made with
[Inno Setup](https://jrsoftware.org/isinfo.php) 6 (6.6 or later) from the client
and server `.zip` files, so it holds exactly what they do: the app in
`%LOCALAPPDATA%\Programs\Beebium` and the server in `server\` there.

- **For the current user only**, so it asks for no administrator. It makes the
  Start menu shortcut and, if asked, a desktop one, registers the app for
  `beebium://` links and saved machines, and Windows lists it under Installed
  apps. Uninstalling undoes all that and leaves the user's own files, in the
  per-user folder, alone.
- **A newer version replaces an older one in place**, found by the `AppId` in
  `packaging/windows/beebium.iss`, which must never change. The old `server\` is
  removed first, as a plugin or ROM left over would be found among the new ones.
- **A copy in use is never touched.** While the app or a server from it runs,
  setup and the uninstaller ask the user to close it, and a silent one fails.
- **`packaging/windows/make-installer.ps1`** makes one from its two `.zip` files,
  on a host of either architecture; **`packaging/windows/smoke-installer.ps1`**
  installs one, runs a machine with no other server or runtime on the `PATH`,
  and checks all of the above.
- **`.github/workflows/windows-installer.yml`** does both, on the `windows-2022`
  image, which has Inno Setup, and on a clean runner of each architecture.
  `release.yml` calls it, and `windows-packages.yml` makes everything for Windows
  by hand.
- Inno Setup is free to use; its authors ask commercial users to buy a licence.

An **MSIX** package, the modern Windows app
format, with clean install/uninstall, sandboxing and auto-update, may follow,
distributed through the **Microsoft Store** (which handles signing, trust and
updates) and/or **WinGet**. A WiX Toolset v5 **MSI** would only be added if traditional
enterprise deployment (Intune/SCCM/Group Policy) is needed.

### How the ZIP is built and shipped

- `triplets/{x64,arm64}-windows-static-md.cmake` — static gRPC/protobuf/abseil, dynamic
  CRT. `dumpbin /dependents` (asserted in CI) confirms only system DLLs + the
  VC++ runtime (shipped in `bin/`) + our own ABI DLLs, no gRPC/protobuf/abseil DLLs.
- `cmake --install` produces the right tree on Windows with no fixups: `bin/`
  (exes + ABI DLLs + `extensions/<name>/`), `share/beebium/{roms,presets}`.
- `packaging/windows/make-zip.ps1` installs to a staging prefix and zips `bin/` +
  `share/` (root-level) into `beebium-server-<version>-windows-<arch>.zip` (~30 MB;
  the `lib/` import libraries are omitted).
- `.github/workflows/windows-package.yml` runs all of the above on `windows-2022`
  (vcpkg static-md install with the NuGet binary cache, build with `--parallel 2`
  to fit the ~3 GB server-main compiles on a 16 GB runner, the `dumpbin`
  self-containment gate, then `make-zip.ps1`), uploads the ZIP, and — on a
  separate clean runner — extracts it and runs a server (the build-isolation
  smoke). It exposes `workflow_call`, so `release.yml` reuses it and attaches the
  ZIP to the draft.
- **ARM64** is built natively on `windows-11-arm`, never cross-compiled, so the
  tests and the smoke run what was built. `ci.yml` builds and tests it on every
  push, and a failure fails the run as on x64. `windows-package.yml` makes its
  ZIP when asked with `arm64: true`, as `release.yml` does. `sync-bucket.sh`
  leaves `arm64` out of the Scoop manifest for v0.28.1 and earlier, which have
  no such ZIP. The x64 jobs
  pin `windows-2022` and Visual Studio 2022. GitHub moves `windows-11-arm` from
  one Visual Studio to the next (2026 in December 2026, 2027 to follow), so the
  ARM64 jobs name no generator and CMake takes the newest it knows. A new version
  also needs a pinned vcpkg commit that knows it, and changes the compiler, so
  every library is built again once. ARM64 code is therefore compiled by a newer
  toolset than x64: a build that passes on one does not prove the other.
  On an ARM64 virtual machine with two processors, flat out, the native server
  ran a Model B at about 7 times real speed and one with the 65C102 at about 4.9;
  the x64 server, emulated by Windows, managed about 2.6 and 1.8. That is a
  guide only: the x64 server was a slightly older build.
- `packaging/scoop/beebium-server.json` — the canonical Scoop manifest. Its
  `bin` shims `bin\beebium-server.exe` once plainly and once per model as
  `[bin\beebium-server.exe, beebium-<model>, <model>]`, so Scoop's own shim
  passes the model as the first argument rather than going through the
  launcher; the smoke job checks the aliases against the launchers in the
  extracted ZIP. It has `checkver`/`autoupdate`; `url`/`hash` are placeholders
  pinned at release time, like the Homebrew `sha256`.
- `packaging/scoop/sync-bucket.sh <version> <bucket-checkout>` — downloads the
  published release `.zip` assets, computes their `sha256`s, and writes the pinned
  manifest into the bucket's `bucket/`. Run by `sync-channels.yml` on release
  publish (see [Releasing](#releasing-tag-to-published-channels)); the release
  must be published, not a draft, or the asset URL 404s.

### Remaining (Windows)

The `scoop-beebium` bucket (the Scoop analogue of the Homebrew tap) is **live and
pinned to `v0.1.0`** (`packaging/scoop/sync-bucket.sh`), so `scoop install
beebium-server` works. What remains:

1. A WinGet manifest, which can name the installer.
2. Azure Trusted Signing (decide whether to sign from the next release or later).
3. Later, the GUI MSIX + Store path.

The `static-md` vs full `static` decision is settled in favour of `static-md`
(dynamic CRT, its DLLs shipped beside the server). The sign-now vs
ship-unsigned-first decision is still open.

## Install layout

`cmake --install` produces one relocatable `bin`/`lib`/`share` tree; the package
formats differ only in *where* they place it (see
[Package formats](#package-formats)). Its `bin/` holds **one multi-call
executable**, `beebium-server`, that carries every machine model, and a relative
symlink `beebium-<model> -> beebium-server` per model (#298). The server
dispatches on the name it was invoked by, so `beebium-master-128 ...` runs the
Master 128; any other name, `beebium-server` included, takes the model as its
first argument (`beebium-server master-128 ...`). Statically linked, eight
separate executables carried eight copies of gRPC, protobuf and abseil; one
executable carries one.

The **`.deb`** installs the tree under `/opt/beebium` with a `/usr/bin` symlink
onto `beebium-server` and onto every per-model name it ships (each
`/opt/beebium/bin/beebium-model-*` and `beebium-master-*`), so they are on
`PATH`:

```
/opt/beebium/
├── bin/
│   ├── beebium-server                     # the one real binary
│   ├── beebium-model-b, ..., beebium-master-128   # relative symlinks -> beebium-server
│   └── extensions/<name>/{<plugin>.so, manifest.json}
├── lib/{libbeebium_extension_api.so, libbeebium_extension_ui_proto.so}
└── share/beebium/{roms,presets}/
/usr/bin/beebium-server -> /opt/beebium/bin/beebium-server
/usr/bin/beebium-model-b -> /opt/beebium/bin/beebium-model-b   (+ the other seven)
```

Windows has no symlink an ordinary user can rely on, so its `bin\` holds a small
launcher `beebium-<model>.exe` per model instead (`src/server/windows/`, about
13 KB each). A launcher runs the `beebium-server.exe` beside it with its own
command line unchanged, so the server sees the launcher's name in `argv[0]` and
the arguments byte for byte; the server shares the console, runs in a job object
that ends it when the launcher ends, and its exit code is the launcher's.

The **`.tar.gz`** ships the same `bin`/`lib`/`share` tree inside a single
relocatable directory (`beebium-server-<version>-linux-<arch>/`) that the user
extracts anywhere and adds the directory's `bin/` to `PATH`; `tar` keeps the
symlinks. The macOS keg and the Windows `.zip` use the same shape. In every case
the binaries resolve their
extension ABI libraries, plugins, ROMs and presets relative to their own on-disk
location (read from the OS, not `argv[0]`), so the symlinks work and the tree
relocates intact. See [Deployment](deployment.md) for the discovery details.

## Package formats

`cmake --install` produces the tree; CPack (`cmake/BeebiumPackaging.cmake`)
produces the two **Linux** distributable packages below. (The macOS keg is built
by Homebrew from the formula; the Windows `.zip` is assembled by
`packaging/windows/make-zip.ps1`, not CPack — see the [macOS](#the-macos-homebrew-formula)
and [Windows](#windows) sections.)

- **`.deb`** (`beebium-server_<version>_<arch>.deb`) - for Debian / Ubuntu /
  Raspberry Pi OS. Runtime dependencies are derived with `dpkg-shlibdeps`; since
  gRPC/protobuf are static, it depends only on `libc6 (>= 2.38)`, `libgcc-s1`,
  `libstdc++6 (>= 14)`. Those versions follow the symbols the binaries use, so
  they can sit below the build image's own (glibc 2.41); the supported floor is
  still trixie. The maintainer scripts create and remove the `/usr/bin` symlinks,
  one per installed `/opt/beebium/bin/beebium-server`, `beebium-model-*` or
  `beebium-master-*`; the smoke-deb job asserts every name is linked after
  install, that each per-model name resolves to `beebium-server`, and that none
  is left after removal (`scripts/check-server-path-links.sh`).
- **`.rpm`** (`beebium-server-<version>-1.<arch>.rpm`, arch `x86_64` /
  `aarch64`) - the RPM sibling of the `.deb`, for the **Fedora / RHEL family**
  (and openSUSE): `sudo dnf install ./<file>.rpm`. It lays the same `/opt/beebium`
  system tree with the same `/usr/bin` symlinks, created and removed by `%post`/
  `%preun` scriptlets. RPM's `find-requires` derives the base-library
  dependencies (and the versioned glibc floor, `libc.so.6(GLIBC_2.38)`)
  automatically from the ELF binaries, so no dependencies are declared by hand.
  Built by the same bundle image (which carries `rpmbuild`); see
  [linux-rpm-packaging.md](plans/linux-rpm-packaging.md) for the design and the
  planned Copr (`dnf install`) channel. The `.deb`/`.rpm` scriptlets differ only
  in their argument semantics (a `.deb` switches on an action word; an RPM gets
  an instance count).
- **`.tar.gz`** (`beebium-server-<version>-linux-<arch>.tar.gz`) — a
  **relocatable** bundle for distros with no native package here (Arch, NixOS)
  and bare containers. It unpacks to a single self-named directory
  (`beebium-server-<version>-linux-<arch>/`); extract it anywhere and put that
  directory's `bin/` on `PATH` (no root, no `tar -C /`). The system packages and
  the `.tar.gz` diverge here on purpose (`CPACK_PROJECT_CONFIG_FILE` =
  `cmake/BeebiumCPackOptions.cmake`): the `.deb`/`.rpm` are `/opt/beebium` system
  packages, the `.tar.gz` is a user-relocatable directory. (Or use the AUR
  package, when available.)

### ROMs

The full `roms/` tree is shipped in every package. The copyright holders for the
ROMs Beebium needs are all commercially defunct, so the enforcement risk is
treated as negligible; bundling them means there is no ROM-sourcing step in the
user's quickstart. Disc images are **not** shipped — the disc under test is the
user's own BBC software.

## Building the Linux bundle

(The macOS formula builds via `packaging/homebrew/test-formula.sh` /
`windows-package.yml` builds the Windows `.zip`; see those sections. This section
covers the Linux static bundle.)

`docker/linux-bundle/Dockerfile` builds the bundle for one architecture. On an
Apple Silicon (arm64) Mac, the `arm64` build is **native** (fast) and the
`amd64` build runs under emulation (slow):

```bash
docker buildx build --platform linux/arm64 \
    -f docker/linux-bundle/Dockerfile \
    --build-arg VCPKG_TRIPLET=arm64-linux-static \
    --target artifact --output type=local,dest=./_artifacts .
# amd64: --platform linux/amd64 --build-arg VCPKG_TRIPLET=x64-linux-static
```

Notes:

- vcpkg is pinned to the same commit the macOS CI uses, so all artifacts link
  identical gRPC/protobuf versions. Its dependency install is a separate layer
  keyed only on `vcpkg.json` + the static triplet overlays
  (`triplets/{arm64,x64}-linux-static.cmake`), with a binary-cache mount, so
  source-only changes do not re-trigger the ~30-40 min gRPC build.
- The server-main translation units instantiate the full `Machine<Hardware>`
  template against the static gRPC/protobuf headers and peak at ~2.5-3 GB each.
  A depth-1 Ninja job pool (`beebium_heavy_compile`) serialises just those, and
  the Dockerfile's `BUILD_JOBS` arg caps overall parallelism, so the build does
  not OOM on a memory-limited host (e.g. an 8 GB Docker VM).

## Persistent dependency caching — the build-env image

The expensive part of the Linux build is the vcpkg dependency install (the
static gRPC/protobuf/abseil/openssl/… stack, ~30–40 min native and far longer
emulated). Everything downstream — the server compile, packaging, smoke — is
minutes. So the goal is to build those dependencies **once per input change** and
reuse them, durably, across the multi-month gaps between releases.

The two caches the build previously leaned on are both non-durable on ephemeral
runners, which is why a release after any quiet period was a full from-scratch
build (~2 h):

- `--cache-from/--cache-to type=gha` (buildx layer cache) is evicted after 7
  days unused and capped at ~10 GB per repo; the last release before a gap
  finds it cold.
- the Dockerfile's `--mount=type=cache,target=/root/.cache/vcpkg` is
  **runner-local**, so it is always empty on a fresh hosted runner.

### The design

A per-architecture **builder base image**,
`ghcr.io/rob-smallshire/beebium-build-env:<tag>`, holds the toolchain, the
pinned vcpkg, and the fully-installed static dependency tree
(`/src/vcpkg_installed`). The release build starts *from* it, so the dependency
install never runs at release time.

- **Content-addressed tag.** `<tag>` is a hash of exactly the inputs that
  determine the dependency tree: `vcpkg.json`, the static triplet overlays under
  `triplets/`, the pinned vcpkg commit, and the Dockerfile's builder stage up to
  (and including) the `vcpkg install`. Any change to those inputs yields a new
  tag; nothing else does. Each architecture gets its own image (the tag carries
  the arch), keeping the arm64-native / amd64-emulated buildx layout unchanged.
- **Built only when missing.** `.github/workflows/build-env.yml` computes the
  tag, checks whether that image already exists in GHCR, and builds + pushes it
  only when it does not (plus a manual `workflow_dispatch`). It pushes with the
  workflow `GITHUB_TOKEN` (`packages: write`, already granted in `release.yml`).
  So the ~40-min dependency build happens once per input change, not once per
  release.
- **Reused with a from-scratch fallback.** The release Dockerfile's builder
  stage begins `FROM ${BUILDENV_IMAGE}`, where `BUILDENV_IMAGE` is a build-arg
  that **defaults to a locally-built stage** carrying the same dependency
  install. When the release workflow passes the GHCR tag, buildx pulls the
  prebuilt image and the local dependency stage is pruned as dead code — the
  install is skipped entirely. When no image is supplied (a fresh fork, or a
  plain local `docker buildx build`), the default builds the dependencies from
  scratch, so the checkout still builds with no registry access.

**First-run GHCR setup (one-time, manual).** The first push creates the
`beebium-build-env` package *private* under the user's GHCR namespace. For the
release build's `GITHUB_TOKEN` to pull it, the package must be linked to the
`beebium` repository (the package's *Manage Actions access* → add the repository
with read), or set internal/public. This is a one-time step per package. Until
it is done — or on any fork without the package — the release build simply takes
the from-scratch fallback above, so nothing breaks; it is only slower.

### Why this is durable where the runner caches are not

A GHCR image is content-addressed and permanent (it is not subject to the 7-day
Actions-cache eviction), and the tag rotates automatically only when the
dependency inputs change. Crucially, the Linux dependencies are built **inside
the pinned `debian:trixie` build floor**, so their ABI is fixed by that image,
not by the mutable hosted-runner image. This is the difference from the Windows
NuGet binary cache, whose keys ride the hosted `windows-2022` toolchain: there a
runner-image bump silently moves the vcpkg ABI hash and invalidates the cache
even when the compiler version string is unchanged. Building Linux in a pinned
container sidesteps that entirely, which is what makes a long-lived, content-
addressed build-env image safe here.

## Validation

Packaging is validated as a ladder of increasing fidelity, ending at the
principle that matters most: **test the artifact you ship, at the point you ship
it.** A green *build* proves the bundles are good; it does not prove the publish
path shipped the right bytes — so the last two layers validate the actual
published assets.

1. **`install_smoke`** (CTest, labelled `packaging`) — installs to a staging
   prefix and boots each server, asserting the ABI libs resolve via RPATH, the
   plugins are discovered, ROMs resolve, and the gRPC server comes up.
2. **`scripts/smoke-installed-tree.sh`** — the reusable primitive: validates an
   *extracted* bundle at a given prefix on any OS: `ldd` self-containment (no
   `libgrpc`/`libprotobuf`/…), plugin discovery, ROM discovery + boot, and a
   bare-command (PATH-symlink) check. Prefix-agnostic (canonicalised to absolute).
   `--layout tree` (the default) expects each model's name in `bin/` as a link to
   `beebium-server` and runs each model by its name; `--layout wheel`, for a
   wheel's `_bundle`, expects `beebium-server` alone and runs
   `beebium-server <model>`.
3. **Build-isolation smoke** (CI, a *clean* runner separate from the build,
   against the *just-built* artifact) — proves the artifact installs and runs
   without the build environment. Linux `smoke-deb` (install the `.deb` in a
   fresh `debian:trixie`, plus the Python-client interaction test),
   `smoke-rpm` (`dnf install` the `.rpm` in a fresh `fedora:latest`, same
   interaction test) and `smoke-tarball` (extract the relocatable `.tar.gz` in a
   fresh Arch); Windows `smoke` (extract the `.zip` on a fresh runner and run a
   server). macOS is inherently covered because `brew install` *is* the build +
   install.
4. **Publish-boundary gate** (the `Verify the publishable artifacts` step in
   `release.yml`, before the upload) — validates the *exact set of files about to
   be attached*: exactly the expected filenames (no missing/extra/dupes),
   each Linux `.tar.gz` is a single relocatable top-level directory (not `/opt`),
   each `.deb`'s `Architecture` and each `.rpm`'s arch match their filenames, each
   client `.deb` is `beebium-client` at the release version with the tilde
   suffix of the distribution its file name names, and
   the shipped amd64 server actually runs (`smoke-installed-tree.sh`). If any
   check fails the job stops and no draft is created with bad assets. This closes
   the gap that once published stale `/opt`-rooted tarballs while every smoke job
   stayed green.
5. **Published end-to-end smoke** (`release-smoke.yml`, `workflow_dispatch` with a
   `version` input, run **after** publishing + syncing the tap/bucket) — installs
   from the real public channels on clean per-platform runners: Linux downloads
   the `.deb`/`.tar.gz` from the Release URL; macOS `brew install beebium-server`
   from the tap; Windows `scoop install beebium-server` from the bucket. This is
   the only layer that exercises the actual download URLs, hashes and
   package-manager plumbing, so it must run post-publish (they do not exist
   before).

## Python server wheels (`beebium-server`)

The server binaries are also shipped on PyPI as `beebium-server`, so
`pip install beebium beebium-server` gives a working headless system: the Python
client launches a server from the wheel, with its bundled ROMs, presets and
extensions, and no environment variables. Design and rationale are in
`docs/discussion/beebium-server-wheels.md`; the client-side resolution (the
wheel is the default, behind `BEEBIUM_SERVER` and a checkout build) is in
`docs/deployment.md`'s server discovery.

A wheel is a **repackaging** of the release bundle, not a new compile:
`packaging/python-server/build_wheel.py <bundle-archive> <platform-tag>` unpacks
the `.tar.gz`/`.zip` verbatim into `beebium/server/_bundle/` and emits
`beebium_server-<ver>-py3-none-<platform-tag>.whl`, so the server bytes are
byte-identical to the GitHub Release and have passed the same install-smoke
layers. One wheel per OS/arch across all five platforms: Linux uses the PEP 600
tags `manylinux_2_41_{x86_64,aarch64}` for the trixie glibc floor the bundles
are built against; macOS uses `macosx_11_0_arm64` / `macosx_12_0_x86_64` (the
deployment floors the bundle build sets — see below); and Windows uses
`win_amd64` (repackaged from the self-contained `.zip`; the binaries append
`.exe`, the plugin DLLs sit beside the exes, and there is no `lib/` —
`build_wheel.py` preserves that exe-relative layout).

The one thing a wheel leaves out of the bundle is the per-model names in `bin/`.
A wheel is a zip, which cannot hold a symlink, and storing what a link points at
would put the whole server in the wheel once per model, which is what took the
0.21.0 Linux wheels over PyPI's 100 MiB file limit. So `bin/` holds
`beebium-server` alone (`build_wheel.py` drops the links, and the Windows
launchers, and refuses a per-model name that is a regular file on POSIX);
`beebium.server.executable_filepath(variant)` returns it for every variant, and
the console scripts run `beebium-server <variant> ...`.

In `release.yml`:

- **`server-wheels`** (needs `linux`, `windows` and `macos-bundle`) downloads the
  `bundle-*` artifacts, builds all five wheels, and — a publish-boundary gate
  before upload — asserts the exact wheel set with the right platform tags,
  that each wheel contains `bin/beebium-server` (`.exe` on Windows) and no
  per-model name, and that each is at most 95,000,000 bytes, a margin below
  PyPI's 100 MiB (104,857,600-byte) file limit.
- **`verify-server-wheels`** (a matrix on `ubuntu-latest` / `ubuntu-24.04-arm` /
  `macos-15` / the self-hosted Intel macOS runner) and **`verify-server-wheels-windows`**
  (`windows-2022`) install the matching server wheel plus the **client wheel
  built from the same checkout** into a fresh venv, then prove the whole user
  path: `import beebium.server`, that `ServerInstallation.default()` resolves to
  the wheel with no environment set, and `packaging/smoke/test_smoke.py`
  launching the wheel's server with no arguments. Linux and macOS do it all
  through `scripts/verify-server-wheel.sh <server-wheel> <client-wheel>`, which
  also runs `smoke-installed-tree.sh --layout wheel` against the installed
  `_bundle` and both READMEs' snippets. `ci.yml`'s `server-wheel-macos-arm64`
  runs the same script on every push, on a wheel built from
  `server-macos-arm64`'s CPack tarball, so the wheel is exercised before a tag
  as well. Windows has no bash
  equivalent, so the `beebium-model-b` console-script shim (which runs the exe
  and loads every plugin DLL) plus the full boot in `test_smoke.py` stand in for
  it. The macOS legs are where ad-hoc signing is proven on real runners:
  pip-installed binaries carry no quarantine attribute, so they execute without
  a Gatekeeper prompt.
- **`publish-server-wheels.yml`** (reusable + dispatch, PyPI Trusted Publishing
  in the `pypi`/`testpypi` environment) publishes the verified wheels. Unlike the
  client publish it genuinely needs the server builds, so it runs only after all
  five verification legs pass, and asserts each wheel's version matches the tag.
  `uv publish` checks the index's simple page first (`UV_PUBLISH_CHECK_URL`)
  and skips any file already there, so a re-run after a partial publish uploads
  only the rest.

**macOS deployment floor.** The bundle's floor is 11.0 on arm64 (the first
Apple-Silicon macOS) and 12.0 on x86_64 (a defensible modern Intel floor). It is
set twice, and the two must agree: `macos-bundle.yml` links with that
`CMAKE_OSX_DEPLOYMENT_TARGET`, and it builds the static vcpkg deps with triplets
of its own, `triplets/arm64-osx11-static.cmake` and `x64-osx12-static.cmake`,
whose `VCPKG_OSX_DEPLOYMENT_TARGET` is the same floor (#243). CI's
`*-osx-static` triplets set no deployment target, so their objects are built for
the runner's macOS; the bundle does not use them. `ld64` sets the binary's
`LC_BUILD_VERSION minos` from the link flag whatever its inputs were built for,
so the workflow proves the floor three ways: the triplet's floor equals the
deployment target, the link printed no "built for newer macOS" warning, and the
binary's `minos` equals the floor. The wheel tag matches that floor, so it is
honest.

The bundle's deps are cached under a key of their own, built from the floor
triplet, the runner's `ImageVersion` (`selfhosted` on the Intel runner) and the
hashes of `vcpkg.json` and the triplet. CI's caches do not warm it. The first
bundle run on a new hosted image rebuilds gRPC from source (about 30 min on
arm64); later runs on that image, including a tag's, are warm. Dispatching
`macos-bundle.yml` on master after an image update moves that cold build ahead of
the tag.

The `beebium[server]` extra (a pin to the exact same version) is deferred — an
exact pin on a sibling published later in the same release cannot resolve during
the release window (see the design doc, section 5.3); the two-package `pip
install beebium beebium-server` is the supported one-line-ish form.

## CI

`.github/workflows/linux-packages.yml` runs on `workflow_dispatch` (the
from-source static gRPC build is too expensive for per-push runs) and on
`workflow_call` (the release flow reuses it). It builds both architectures on
native runners (`ubuntu-latest` for `amd64`, `ubuntu-24.04-arm` for `arm64`, free
on public repos), then exercises the produced packages in clean `debian:trixie`
(`.deb`, with the Python interaction smoke), `fedora:latest` (`.rpm` via `dnf`,
same interaction smoke) and Arch (`archlinux` for x86_64, Arch Linux ARM for
arm64) containers. Each arch's build uploads **only its own arch's files** — two
globs, `_artifacts/*<arch>*` for the Debian-token names and
`_artifacts/*<rpm_arch>*` for the RPM's `x86_64`/`aarch64` name: the buildx cache
can leave stale cross-arch files in the output dir, and without the filter the
release job's artifact merge would collide same-named assets and publish the
wrong ones.

`.github/workflows/macos-package.yml` builds, installs, tests and audits the
Homebrew formula on `macos-15` (arm64) by running
`packaging/homebrew/test-formula.sh`. The source build is cheap (~1 min), so it
runs on PRs that touch the formula or the build system, plus on demand.

The Homebrew formula is **arm64 only**. Homebrew ships no Intel macOS bottles
for the formula's grpc, protobuf and openssl@3 dependencies (only Apple Silicon
and Linux), so on an Intel Mac `brew install` would have to build the whole gRPC
stack from source. Intel Mac users take the self-contained
`beebium-server-<version>-macos-x86_64.tar.gz`, the `beebium-server` wheel, or
the `macos-x86_64` DMG instead; `release.yml` builds all three on the
self-hosted Intel macOS runner (see [Building](building.md#cicd)), where
`ci.yml` also builds and tests the server.

`.github/workflows/windows-package.yml` builds the static-md `.zip` on
`windows-2022`, runs the `dumpbin` self-containment gate, and — on a separate
clean runner — the build-isolation smoke (see the [Windows](#windows) section).
It also exposes `workflow_call`.

`.github/workflows/release.yml` ties these together: pushing a `v*` tag (the
final step of the `bump-my-version` release) reuses `linux-packages.yml`,
`macos-package.yml` and `windows-package.yml` (via `workflow_call`) to build and
smoke every package, then the `release` job runs the **publish-boundary gate**
(the `Verify the publishable artifacts` step — see [Validation](#validation)) and
only if it passes creates a **draft** GitHub Release with the Linux `.deb`/
`.tar.gz` and the Windows `.zip` attached. The draft is published manually; the
Homebrew tap and Scoop bucket are then synced (`packaging/homebrew/sync-tap.sh`
and `packaging/scoop/sync-bucket.sh`), after which `release-smoke.yml` verifies
the live public install paths. Note the Scoop manifest points at the `.zip`
**release asset**, so `sync-bucket.sh` requires the Release to be *published*
first (unlike the tap, which builds from the source archive available for any
tag).

## Status

**Done:**
- **Linux:** self-contained static bundle for `amd64` and `arm64`; `.deb`
  (`/opt/beebium`, correct per-arch `Architecture`, minimal deps, `/usr/bin`
  symlinks), `.rpm` (the same tree for the Fedora / RHEL family, `%post`/`%preun`
  symlink scriptlets, arch derived by RPM `find-requires`) and **relocatable**
  `.tar.gz`, all validated by install-in-clean-distro on Debian, Fedora and Arch
  (x86_64 + Arch Linux ARM).
- **macOS:** Homebrew formula (`beebium-server`), source build against Homebrew's
  grpc/protobuf, validated in CI on arm64 (the formula is arm64-only; Intel Macs
  use the tarball, wheel or DMG). The tap `rob-smallshire/homebrew-beebium` is live and synced
  to `v0.1.0`; the stable `brew install beebium-server` works and is validated
  end-to-end by the `release-smoke.yml` macOS leg.
- **Windows:** self-contained `x64-windows-static-md` `.zip`, built + smoke-tested
  in CI (`windows-package.yml`) and attached to the release. The Scoop bucket
  `rob-smallshire/scoop-beebium` is live and pinned to `v0.1.0`, so
  `scoop install beebium-server` works (validated by `release-smoke.yml`).
- **Release pipeline:** `release.yml` builds all three platforms on a `v*` tag,
  runs the publish-boundary verification gate (now the **seven-file** set,
  including the two `.rpm`s), and produces a **draft** GitHub Release. The first
  release (`v0.1.0`) has been cut and **published**, with all channels live
  (Release `.deb`/`.tar.gz`/`.zip`, Homebrew tap, Scoop bucket) and re-verified by
  `release-smoke.yml`. `v0.1.0` **predates the `.rpm`**, which attaches from the
  next tagged release.

**Remaining (macOS Homebrew):**
- Wire the tap's bottle-building workflow so installs pour a pre-built binary
  instead of compiling from source (matters at CI scale; availability is done).
- Possibly add a Homebrew-free self-contained macOS `.tar.gz` for macOS CI
  (needs the vcpkg-static build path).

**Remaining (Windows):**
- WinGet manifest; Authenticode signing (Azure Trusted Signing); later the GUI
  MSIX + Store path.

**Remaining (other):**
- Cut the next tagged release so the Linux `.rpm`s attach to a published Release,
  then extend `release-smoke.yml` with a Fedora `dnf`-install leg.
- An AUR `beebium-bin` PKGBUILD that repackages the `.tar.gz` for Arch.
- A **Copr** project (`dnf copr enable rob-smallshire/beebium && dnf install
  beebium-server`) — the Fedora analogue of the Homebrew tap and Scoop bucket,
  taking the `.rpm` built here as its input; and a Fedora leg in
  `release-smoke.yml` once that channel is live. See
  [linux-rpm-packaging.md](plans/linux-rpm-packaging.md).
- Publishing the Python client to PyPI and the TypeScript client to npm.
- On-real-hardware validation on a 64-bit Raspberry Pi 4 / 400.
