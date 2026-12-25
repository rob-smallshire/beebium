## Get Beebium

The full BBC Micro emulator, ready to run. On macOS the app, the emulator servers, the ROMs, presets and extensions are all in one download; on Linux and Windows the app and the servers are two.

### macOS

Download, open the DMG, drag **Beebium** into your Applications folder, and launch it.

- **Apple Silicon** (M1/M2/M3 and later): [Beebium-@@V@@-macos-arm64.dmg](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/Beebium-@@V@@-macos-arm64.dmg)
- **Intel**: [Beebium-@@V@@-macos-x86_64.dmg](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/Beebium-@@V@@-macos-x86_64.dmg)

Or install with Homebrew:

```
brew install --cask rob-smallshire/beebium/beebium-gui
```

Requires macOS 13 (Ventura) or newer.

### Linux

Each Linux distribution has its own app package, built against that distribution's own Qt and gRPC; choose the one for your system. Download the app and the servers for your architecture, then install both with apt, which fetches the app's libraries from the distribution. The example installs arm64; use the amd64 files on a PC.

#### Debian 13 (trixie) and Raspberry Pi OS (trixie)

- **amd64**: [beebium-client_@@V@@.debian13_amd64.deb](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-client_@@V@@.debian13_amd64.deb) and [beebium-server_@@V@@_amd64.deb](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server_@@V@@_amd64.deb)
- **arm64**: [beebium-client_@@V@@.debian13_arm64.deb](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-client_@@V@@.debian13_arm64.deb) and [beebium-server_@@V@@_arm64.deb](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server_@@V@@_arm64.deb)

```
sudo apt install ./beebium-client_@@V@@.debian13_arm64.deb ./beebium-server_@@V@@_arm64.deb
```

#### Ubuntu 26.04 LTS

- **amd64**: [beebium-client_@@V@@.ubuntu26.04_amd64.deb](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-client_@@V@@.ubuntu26.04_amd64.deb) and [beebium-server_@@V@@_amd64.deb](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server_@@V@@_amd64.deb)
- **arm64**: [beebium-client_@@V@@.ubuntu26.04_arm64.deb](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-client_@@V@@.ubuntu26.04_arm64.deb) and [beebium-server_@@V@@_arm64.deb](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server_@@V@@_arm64.deb)

```
sudo apt install ./beebium-client_@@V@@.ubuntu26.04_arm64.deb ./beebium-server_@@V@@_arm64.deb
```

### Windows

Download the installer and run it: [x64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/Beebium-@@V@@-windows-x64-setup.exe) · [Arm64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/Beebium-@@V@@-windows-arm64-setup.exe). It installs the app and the servers it runs machines in, for your account only, and needs no administrator.

Or with [Scoop](https://scoop.sh):

```
scoop bucket add beebium https://github.com/rob-smallshire/scoop-beebium
scoop install beebium-gui
```

Or without installing: extract the app ([x64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/Beebium-@@V@@-windows-x64.zip) · [Arm64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/Beebium-@@V@@-windows-arm64.zip)) to a folder of its own, extract the servers ([x64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-windows-x64.zip) · [Arm64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-windows-arm64.zip)) to a folder named `server` in it, and run **Beebium.exe**.

Neither the app nor its installer is signed, so Windows may warn before it first runs a downloaded copy: choose **More info**, then **Run anyway**. Requires Windows 10 version 1809 or newer; on Arm64, Windows 11.

---

## Headless emulator servers

For developers and advanced users: drive Beebium from the **Python** or **TypeScript** client, from **CI**, from your own **gRPC** client - or from the **macOS application** above, which can connect over the network to a server running on another machine (it discovers them on your LAN automatically via mDNS/Bonjour). Each package puts every server (Model B, B+, B+ 128K, Model B with the ROM/RAM, ATPL Sidewise, Watford ROM/RAM and Integra-B boards, and the Master 128) on your `PATH`, with the ROMs and extensions bundled.

### Python — any platform

```
pip install beebium beebium-server
```

`beebium` is the client library; `beebium-server` ships the servers. Start here: the [Python client README](https://github.com/rob-smallshire/beebium/tree/v@@V@@/clients/beebium-python-client).

### Linux

Self-contained for `amd64` and `arm64` — no gRPC/protobuf to install.

- **Debian 13, Ubuntu 26.04, Raspberry Pi OS trixie, or newer (glibc 2.41)** — `sudo apt install ./<file>.deb`: [amd64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server_@@V@@_amd64.deb) · [arm64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server_@@V@@_arm64.deb)
- **Fedora / RHEL / openSUSE** — `sudo dnf install ./<file>.rpm`: [x86_64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-1.x86_64.rpm) · [aarch64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-1.aarch64.rpm)
- **Other distros with glibc 2.41 or newer** — extract anywhere and add `bin/` to your `PATH`: [amd64 .tar.gz](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-linux-amd64.tar.gz) · [arm64 .tar.gz](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-linux-arm64.tar.gz)

### macOS

```
brew install rob-smallshire/beebium/beebium-server
```

Or a self-contained tarball: [arm64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-macos-arm64.tar.gz) · [x86_64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-macos-x86_64.tar.gz).

### Windows

```
scoop bucket add beebium https://github.com/rob-smallshire/scoop-beebium
scoop install beebium-server
```

Or a self-contained zip: [x64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-windows-x64.zip) · [Arm64](https://github.com/rob-smallshire/beebium/releases/download/v@@V@@/beebium-server-@@V@@-windows-arm64.zip).
