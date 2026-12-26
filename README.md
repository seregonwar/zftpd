<div align="center">

<img src="assets/zftpd-logo.png" alt="zftpd" width="75%" />

<br/><br/>

**A zero-copy FTP daemon built for speed, correctness, and portability.**  
Runs anywhere POSIX runs. Saturates Gigabit. Ships a console payload too.

<br/>

[![C11](https://img.shields.io/badge/C-11-informational?style=flat-square&logo=c&logoColor=white)](https://en.cppreference.com/w/c/11)
[![MIT](https://img.shields.io/badge/license-MIT-informational?style=flat-square)](LICENSE)
[![Downloads](https://img.shields.io/github/downloads/seregonwar/zftpd/total?style=flat-square&color=brightgreen)](https://github.com/seregonwar/zftpd/releases)
[![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20macOS%20%7C%20Windows%20%7C%20PS3%20%7C%20PS4%20%7C%20PS5-blueviolet?style=flat-square)](#build)

<br/>

[Overview](#overview) · [Performance](#-performance) · [Features](#-features) · [Best Setup](#-best-setup) · [Build](#-build) · [Running](#-running) · [Configuration](#-configuration) · [ZHTTP](#-zhttp)

<br/>

</div>

---

## Repository architecture

The C code is split into responsibility-based modules (`ftp`, `http`, `transfer`,
`archive`, `runtime`, `platform`, and `app`) rather than a flat `src/`/`include/`
namespace. Generated assets live under `build/`, not in the source tree. See
[`docs/architecture.md`](docs/architecture.md) for the dependency rules and layout,
and [`CHANGELOG.md`](CHANGELOG.md) for the release history.

## Overview

`zftpd` is a high-performance FTP server written in C11. It was designed around a single idea: **the data path should be as fast as the hardware allows**, with no unnecessary work anywhere between file and socket.

In practice, this means using `sendfile` where the OS supports it, keeping the hot path free of allocations, and handling TCP backpressure correctly so the pipe never stalls under load. The result is an FTP daemon that **saturates a full Gigabit Ethernet link** in both directions — on Linux, macOS, or any POSIX-compliant system — without any client-side tuning.

The same binary model also targets PS4 and PS5 as console payloads, with on-screen notifications and an optional browser-based file explorer. This is an extension of the same codebase, not a fork — the POSIX foundation is identical.

```
Philosophy
  ├── Keep the data path fast          →  sendfile fast path, zero-copy where available
  ├── Handle TCP correctly             →  partial sends, EINTR, backpressure-aware buffers
  ├── Stay portable                    →  C11, POSIX, standard toolchain
  ├── Be predictable under load        →  no dynamic allocation per transfer, no surprises
  └── Extras are opt-in               →  encryption, rate limiting, web UI — all compile-time
```

---

## ⚡ Performance

> `zftpd` saturates a full Gigabit Ethernet link — **~117 MB/s sustained** in both directions.

This is the physical ceiling of a 1 GbE connection. It is achieved out of the box, with no kernel tuning required.

```
  Benchmark — single stream, wired 1 GbE, plain transfer

  Download  ████████████████████████████████████████████  117 MB/s
  Upload    █████████████████████████████████████████     108 MB/s
                                                          ────────
  Physical ceiling (1 GbE)                                125 MB/s
```

**What makes it fast:**

| Technique | What it does |
|---|---|
| `sendfile` kernel fast path | Moves file data directly to the socket — zero userspace copies |
| Partial-send loop | Handles short writes without stalling or corrupting the stream |
| EINTR-safe I/O | Signal interrupts are absorbed cleanly in the hot loop |
| Allocation-free transfer path | No `malloc`, no locking per packet or per transfer |
| Token-bucket limiter is opt-in | Adds zero overhead when rate limiting is not needed |

> **On encryption:** enabling `AUTH XCRYPT` (ChaCha20) disables `sendfile` and switches to buffered I/O. Throughput becomes CPU-bound. For maximum speed on a trusted network, use plain transfers — that is what `sendfile` is there for.

---

## ✦ Features

<table>
<tr>
<td width="50%" valign="top">

**Transfer engine**
- `sendfile` zero-copy fast path (Linux · BSD · macOS)
- PS4/PS5 FTP and HTTP downloads use buffered reads on exFAT/FAT, PFS and
  nullfs mounts, and when mount detection fails, to avoid incompatible vnode
  pagers. Other filesystems retain the zero-copy path.
- Fallback to buffered I/O when encrypted, rate-limited, or when `sendfile`
  fails mid-transfer — a download never dies because the zero-copy path gave up
- Backpressure-aware send loop, EINTR-safe
- Upload resume: `REST` + `STOR`
- Append mode: `APPE`
- Server-side copy: `CPFR`/`CPTO`, `COPY` *(async background thread)*
- Cross-device move: `RNTO` fallback with async copy
- Transfer rate limiting via token bucket *(compile-time, opt-in)*

**Connection handling**
- Active mode: `PORT`
- Passive mode: `PASV`, `EPSV`
- Control and data channel timeouts
- Session idle timeout
- Up to `FTP_MAX_SESSIONS` concurrent sessions

</td>
<td width="50%" valign="top">

**Security**
- Path canonicalization — no traversal possible
- Optional blocklist for `/dev`, `/proc`, `/sys`
- Optional ChaCha20 stream cipher with PSK (`AUTH XCRYPT`)

**Observability**
- Structured per-session logging
- Transfer stats: bytes sent/received, files transferred
- Per-command logging *(compile-time toggle)*

**Platform extras**
- Linux, macOS, PS3 *(experimental)*, PS4, PS5
- On-screen IP/port notification on PS4 and PS5
- Rest Mode resilience — listener recreate + daemon `instance_id` *(see [docs/restmode.md](docs/restmode.md))*
- ZHTTP web file explorer *(compile-time, see [ZHTTP](#-zhttp))*

</td>
</tr>
</table>

<details>
<summary><b>Complete FTP command reference</b></summary>

<br/>

| Group | Commands |
|---|---|
| Authentication | `USER` `PASS` `QUIT` `NOOP` |
| Navigation | `CWD` `CDUP` `PWD` |
| Directory listing | `LIST` `NLST` `MLSD` `MLST` |
| File transfer | `RETR` `STOR` `APPE` `REST` |
| File management | `DELE` `RMD` `MKD` `RNFR` `RNTO` |
| Server-side copy | `CPFR` `CPTO` `COPY` — async background thread |
| Data connection | `PORT` `PASV` `EPSV` |
| Metadata | `SIZE` `MDTM` `STAT` `SYST` `FEAT` `HELP` |
| Transfer parameters | `TYPE` `MODE` `STRU` |
| Negotiation | `OPTS` `CLNT` |
| Site extensions | `SITE CHMOD` — change Unix permission bits |
| Encryption | `AUTH XCRYPT` — ChaCha20 with PSK *(opt-in)* |

On PS4 and PS5, `FEAT` includes the vendor feature `XZFTPD-RETR RAW-ONLY`.
It means binary FTP downloads return the bytes stored on disk, including
the original container for SELF files. An absent feature leaves this
behavior unknown. HTTP download settings do not affect FTP.

</details>

---

## 🛠 Best Setup

### Network — wired is the only choice

`zftpd` performs at the physical limit of your network. The bottleneck is almost always the medium, not the software. **Wi-Fi is the bottleneck** — even Wi-Fi 6 introduces retransmissions and variable latency that collapse sustained FTP throughput. Use a wired connection.

The optimal topology is a direct Ethernet cable between source and destination, eliminating every unnecessary hop:

```
  [Source machine]
        │
  Ethernet cable
        │
  [Destination machine]
```

If a switch is needed, any Gigabit switch works. Avoid powerline adapters and MoCA bridges — they introduce jitter that disrupts sustained transfers.

**Assign static IPs on both ends** (e.g. `192.168.100.1` / `192.168.100.2`). This removes DHCP latency and keeps the setup fully deterministic.

---

### FTP clients

| Client | Platform | Recommendation |
|---|---|---|
| **FileZilla** | Windows · macOS · Linux | Best general-purpose choice. Enable parallel transfers for directory trees. |
| **WinSCP** | Windows | Excellent throughput and error recovery. |
| **lftp** | Linux · macOS | Best CLI option. `pget -n 4` enables parallel chunked downloads. |
| **Cyberduck** | macOS · Windows | Solid for occasional transfers. |
| OS built-in FTP | any | ❌ Avoid — artificially capped speeds, no resume support. |

**Things that matter on the client side:**

- **Transfer mode must be Binary** (`TYPE I`). `zftpd` defaults to Binary, but a misconfigured client can override this silently — always verify.
- **Use passive mode** (`PASV`). It's the default and works cleanly behind NAT and firewalls. Active mode requires the server to reach back to the client and is frequently blocked.
- **Enable parallel connections** for large directory trees. FileZilla exposes this under Site Manager → Transfer Settings. It will not increase single-file speed, but dramatically reduces total time for many small files.
- **Disable client-side CRC or integrity checks** if offered. TCP guarantees delivery; checksumming again adds latency for no benefit.

---

### Linux — optional kernel tuning

`zftpd` reaches full Gigabit speed with default kernel parameters. If you are feeding a very fast NVMe drive into the network and want to raise the ceiling further:

```bash
# Raise socket buffer limits — run as root, optional
sysctl -w net.core.rmem_max=134217728
sysctl -w net.core.wmem_max=134217728
sysctl -w net.ipv4.tcp_rmem="4096 87380 134217728"
sysctl -w net.ipv4.tcp_wmem="4096 65536 134217728"
```

To make these persistent, add them to `/etc/sysctl.conf`.

<details>
<summary><b>PS4 / PS5 — console-specific notes</b></summary>

<br/>

- `zftpd` requires a payload loader to run on console (WebKit / PPPwn / GoldHEN on PS4; etaHEN or equivalent on PS5). The daemon itself does not require a resident HEN.
- Launch after the system is fully booted and the loader is ready. The on-screen notification will display the IP and port.
- For maximum throughput: direct cable from console to PC, static IPs, no router in between.
- Avoid initiating transfers while background downloads or system updates are active — the network stack is shared.
- If you see **"payload already loaded"**: a previous instance is still active. The new payload asks it to shut down on its control port (`127.0.0.1:28888`) and the previous instance runs its own teardown even when its threads are blocked, so it always releases the FTP, HTTP and MCP ports. Instances that predate the control port — or one wedged after accepting it — are identified by thread name and stopped, never signalling the loader's process group. If the old payload survives that, the new instance does **not** abort: it starts anyway and takes the first free FTP port in `2120–2129`, shown in the on-screen notification (`Old zftpd still running: use FTP port 2121`). The web UI has a fixed port, so when it stays with the old instance a second toast says so (`ZHTTP port 8888 busy (old zftpd)`). A stale `/data/zftpd/instance.pid` left by a reboot or a crash no longer blocks startup either — deleting it is only useful to silence the takeover attempt.

</details>

</details>

<details>
<summary><b>PS5 — firmware-dependent transfer speed</b></summary>

<br/>

Transfer speed to the **internal storage** (`/data/...`) varies significantly across PS5 firmware versions. This is **not** a `zftpd` limitation — it is caused by Sony's kernel-level I/O driver improvements across firmware updates.

```
  Upload speed to internal storage (wired 1 GbE, measured across multiple consoles)

  FW  4.03   ████████                                      ~20 MB/s
  FW  8.60   ████████████████████                           ~50 MB/s
  FW  9.00   ██████████████████████████████████              ~85 MB/s
  FW 10.00   ████████████████████████████████████████████   ~113 MB/s
                                                             ────────
  Physical ceiling (1 GbE)                                   125 MB/s
```

**Why it happens:**
- The PS5 internal storage uses the PFS (PlayStation File System) with mandatory block-level encryption. Every `write()` syscall goes through the kernel's crypto + NVMe pipeline.
- Sony has incrementally improved this pipeline (write scheduling, page cache, NVMe queue depth) across firmware releases. On FW 10.00 the kernel saturates Gigabit.
- This is **not** related to PFS crypto cost alone — if it were, speeds would be constant across all firmware. The scaling pattern proves the bottleneck is kernel I/O scheduling, not encryption.

**External USB storage** (`/mnt/usb0/...`, typically exFAT) bypasses PFS entirely and consistently reaches **~113 MB/s** regardless of firmware version.

**What this means for users:**
- On older firmware (< 9.00), internal storage writes are kernel-limited. No FTP server (zftpd, ftpsrv, GoldHEN) can exceed these speeds — the limit is in the OS.
- For maximum speed on older firmware, transfer to **external USB-C storage** instead.
- On FW 9.00+ the internal storage speed approaches Gigabit saturation.

</details>

---

## 📦 Build & commands

**Make targets (host auto-detection, best-effort toolchains):**

- `make` — build default target (Linux on Linux host, macOS on macOS host) release.
- `make release-all` — release build per platform detected (macos, linux, ps3, ps4, ps5).
- `make debug-all` — debug build per platform detected.
- `make release-matrix` — release build per platform *and* variant `ENABLE_ZHTTPD=0/1`, producing ELF/BIN dove applicabile.
- `make TARGET=<platform> BUILD_TYPE=<release|debug> [ENABLE_ZHTTPD=0|1] clean all` — build singolo.

**Useful Makefile variables:**

- `TARGET`: `linux`, `macos`, `ps3`, `ps4`, `ps5` (auto su host). Case-insensitive.
- `BUILD_TYPE`: `release` (default), `debug`.
- `ENABLE_ZHTTPD`: `1` abilita web UI zhttp (default 0 su console, 1 su PC). Influenza naming: es. `zftpd-ps5-zhttp-v1.3.0.bin`.
- `ARTIFACT_PREFIX`: prefisso binari (default `zftpd`).
- `ffi_langs`: opzionale, per build dei binding FFI.

**Output naming (release):**
- ELF: `build/<target>/release[/ -zhttp]/zftpd-<platform-tag>[-zhttp]-v<version>.elf`
- BIN (console): `... .bin`

**Execution (binaries host):**

```
./build/macos/release/zftpd-macos-$(uname -m)-v1.3.0 -p <port> -d <root>
./build/linux/release/zftpd-linux-$(uname -m)-v1.3.0.elf -p <port> -d <root>
```

Supported options:
- `-p <PORT>`  (default 2121)
- `-d <DIR>`   root FTP
- `-h`         help


---

## 📦 Build

Output artifacts are versioned and platform-tagged, placed in `build/<target>/<build_type>/`.

### Requirements

| | |
|---|---|
| Compiler | C11 — `gcc` or `clang` |
| Build system | `make` |
| `.bin` generation | `objcopy` (binutils or llvm-objcopy); PS4: `orbis-objcopy`; PS5: `prospero-objcopy` |
| PS3 | [ps3dev](https://github.com/ps3dev/ps3dev/releases/tag/nightly-2026-07-26) package (toolchain and PSL1GHT) in `PS3DEV` (default `/usr/local/ps3dev`) |
| PS4 | `PS4_PAYLOAD_SDK` set in environment; zhttp builds with downloads use the PacBrew PS4 portlibs, installed by `tools/fetch_pacbrew_ps4.sh` |
| PS5 | `PS5_PAYLOAD_SDK` set in environment; zhttp builds require the PacBrew SDK bundle with libcurl + libnfs. Firmware 14.40/14.42 needs an SDK at commit `dfcd88c5` or later |

### Commands

```bash
# Targets
make TARGET=linux
make TARGET=macos
make TARGET=ps3
make TARGET=ps4
make TARGET=ps5

# Modifiers
make TARGET=linux BUILD_TYPE=debug
make TARGET=linux ENABLE_ZHTTPD=1     # enable web UI (off by default on POSIX)
make TARGET=ps5   ENABLE_ZHTTPD=0     # disable web UI (on by default on console)

# Tests (POSIX only)
make TARGET=linux test
make TARGET=macos test
```

### Console web downloads

PS4 and PS5 zhttp builds use the maintained PacBrew ports of **libcurl**
(PS5 also **libnfs**). The downloader supports HTTP/HTTPS/FTP/FTPS and
`nfs://` NAS sources; HTTPS certificate verification stays enabled and the
PacBrew Mozilla CA bundle is embedded into the payload at build time.
See [`docs/dependencies.md`](docs/dependencies.md).

PS5 zhttp releases also accept `magnet:?` links. They use a native
libtorrent-rasterbar engine inside the payload; no companion computer is
required. For local PS5 builds, install a PS5 SDK, then run
`bash tools/build_ps5_libtorrent.sh "$PS5_PAYLOAD_SDK"` followed by
`make TARGET=ps5 ENABLE_LIBTORRENT=1 clean all`. The release workflow builds this
dependency automatically.

PS5 extracts ZIP archives with its built-in reader. To enable other formats
supported by libarchive, install PacBrew `ps5-payload-libarchive` in the PS5
SDK and build with `make TARGET=ps5 ENABLE_LIBARCHIVE=1`. ZIP files continue
to use the built-in reader in that build.

PS4 builds detect the PacBrew package through the target toolchain only
(`orbis-pkg-config` / `orbis-curl-config` inside `PS4_PAYLOAD_SDK`, or the
`OPENORBIS` environment), never through the host's libcurl. When the package
is missing the downloader is disabled at build time and the rest of zftpd is
unaffected; the same behaviour is available explicitly with
`ENABLE_LIBCURL=0`. Override `PS4_PKG_CONFIG`, `PS4_CURL_CONFIG` and
`PS4_CA_BUNDLE` to point at a custom install.

#### Download queue and resume

Links pasted into the Transfers view line up in a FIFO queue: `TRANSFER_MAX_CONCURRENT`
downloads run at a time (2 by default, override at build time with
`-DTRANSFER_MAX_CONCURRENT=<n>`) and the rest wait, showing their position.
Queued jobs can be held back or cancelled before they ever start; up to
`TRANSFER_MAX_ACTIVE` (16) jobs are tracked.

HTTP/FTP/NFS downloads write to `<name>.zftpd.part` and rename it after
`fsync()`. Magnet downloads write a `<name>.zftpd.part` directory containing
the torrent files; the directory is renamed after every piece is verified.
Download status, destination and progress are recorded
atomically in `/data/zftpd/transfers.state` (falling back to `/tmp/zftpd/`).
BitTorrent resume data is stored alongside that state file. On startup zftpd
restores the visible list and resumes unfinished jobs from the bytes already
on disk. Paused jobs stay paused, and failed
jobs remain visible for retry. The Transfers view can delete a saved partial
and its record, or use Start over to delete it and start the same link from
zero. Removing a completed record leaves the completed file untouched.

On PS5, `/data/zftpd/instance.pid` is a saved control identity, not a lock.
After a reboot its PID may belong to another process, so startup verifies a
candidate by thread name and by the random token stored next to the PID before
it sends anything. A PID that is not alive, not a zftpd payload, or that fails
the `STOP <token>` handshake is treated as stale and the identity is removed.
Even a genuine previous payload that survives `SIGTERM` — the case that used to
end with `zftpd: previous instance is stuck; restart console` — no longer stops
startup: the new instance runs beside it and falls back to the next free FTP
port instead of dead-ending. `transfers.state` is retained for download
recovery and never acts as an instance lock.

### Artifacts

| Platform | Output |
|---|---|
| Linux | `build/linux/release/zftpd-linux-<arch>-v<ver>.elf` |
| macOS | `build/macos/release/zftpd-macos-<arch>-v<ver>` |
| PS3 | `build/ps3/release-zhttp/zftpd-ps3-zhttp-v<ver>.self` · `.elf` |
| PS4 | `zftpd-ps4-v<ver>.bin` · `zftpd-ps4-v<ver>.elf` |
| PS5 | `zftpd-ps5-v<ver>.bin` · `zftpd-ps5-v<ver>.elf` |

---

## 🚀 Running

### Linux

```bash
./build/linux/release/zftpd-linux-<arch>-v<version>.elf [-p <port>] [-d <root>]
```

### macOS

```bash
./build/macos/release/zftpd-macos-<arch>-v<version> [-p <port>] [-d <root>]
```

### PS3

Experimental: tested in the RPCS3 emulator, not yet on a console.  
On a homebrew-enabled console, install the `.pkg` and start zftpd from the XMB,
or start the `.self` from a file manager. A `.self` renamed to `EBOOT.BIN` does
not start from the XMB: use the `.pkg`. The screen shows the addresses: connect
to `<console ip>:2121` over FTP or open `http://<console ip>:8888/` in a browser.
The root lists the console mount points (`dev_hdd0`, `dev_usb000`, ...). The
server runs until you press the confirm button.

![Installing the package on PS3: copy it to a USB drive, install it from the XMB, start zftpd, connect from a PC](docs/images/ps3-install.png)

The web UI covers files, uploads, copies and ZIP archives. Not available on PS3:
installed games, PKG installation, downloads from a URL, exFAT image extraction,
fan control, and memory, temperature and uptime readings.

### PS4

Send `.bin` to your payload loader, or `.elf` if the loader accepts ELF directly.  
On startup: on-screen notification displays IP and port.

### PS5

Send `.bin` or `.elf` depending on your loader.  
On startup: `FTP: <ip>:<port>` notification.

---

## ⚙️ Configuration

All configuration is compile-time, in [`include/ftp/ftp_config.h`](include/ftp/ftp_config.h).

| Macro | Default | Notes |
|---|---|---|
| `FTP_DEFAULT_PORT` | `2121` (POSIX) · `2120` (console) | Listening port |
| `FTP_MAX_SESSIONS` | — | Maximum concurrent client sessions |
| `FTP_SESSION_TIMEOUT` | — | Idle session timeout |
| `FTP_TRANSFER_RATE_LIMIT_BPS` | *disabled* | Token-bucket average rate cap |
| `FTP_TRANSFER_RATE_BURST_BYTES` | *disabled* | Token-bucket burst allowance |
| `FTP_LOG_COMMANDS` | — | Log every received command |

---

## 🌐 ZHTTP

ZHTTP is a lightweight HTTP server embedded in `zftpd` that serves a browser-based file explorer. It allows browsing, downloading, and optionally uploading files from any browser on the local network — no FTP client required.

| Target | Default | To override |
|---|---|---|
| PS3 / PS4 / PS5 | ✅ on | `make TARGET=ps5 ENABLE_ZHTTPD=0` |
| Linux / macOS | ❌ off | `make TARGET=linux ENABLE_ZHTTPD=1` |

Once the daemon is running, open `http://<ip>:<port>/` — the HTTP port mirrors the configured FTP port.

Upload support is enabled automatically alongside ZHTTP (`ENABLE_WEB_UPLOAD=1`).

> **Security:** ZHTTP has no authentication beyond network access. It is designed for local-network use. Do not expose it on a public interface.

After console Rest Mode, ZHTTP auto-reconnects via `/api/status` (see [docs/restmode.md](docs/restmode.md)).

Custom console toasts are available via `GET /api/notify?text=Hello` (useful for Home Assistant and similar local automation — see [docs/API.md](docs/API.md)).

The System view also drives the hardware: fan threshold, network-listener restart and **Blu-ray eject** (`POST /api/system/eject`, hidden on Digital Edition consoles). The eject path comes from [BD-EJ](https://github.com/seregonwar/BD-EJ).

HTTP downloads and previews return raw file bytes by default. The web interface offers an optional setting for console **SELF containers**: enable *Settings → Downloads → Decrypt protected files* (or pass `?decrypt=1` to `/api/file/get`). The kernel pager is swapped in for that transfer only, so every other file — and every other client — keeps getting the on-disk bytes untouched.

Some containers cannot be decrypted by the kernel pager (no loadable segments, unsupported layout). These used to be sent as the encrypted container with no hint at all; now the request stops with `422` and a JSON body naming the reason, and `GET /api/file/decrypt_check?path=…` reports `{"self":…,"decryptable":…,"reason":…}` so the browser can warn before the download starts. Disabling the option still gives you the untouched container.

Right-click an item (or use the selection bar) and choose **Permissions…** to read and set its Unix `rwx` bits — the same operation as `SITE CHMOD`, now available without an FTP client (`POST /api/chmod?path=…&mode=755`). The dialog shows the mode the filesystem actually kept, because FAT/exFAT mounts accept `chmod()` and ignore it.

Selecting many items (folders included) offers **Download as ZIP**: the archive is built *while* it streams (`/api/archive/zip`), so nothing is written to the console and even multi-gigabyte selections need no free space.

---

## Acknowledgements

I would like to express our sincere thanks to:

- **hippie68** — for the PS4 FTP reference implementation  
- **John Törnblom** — for the PS5 payload framework  
- **Drakmor** — for the inspiration in the implementation of PFR / CPTO / COPY  
- **The PlayStation homebrew community** — for testing, feedback, and ongoing support  

---

## Contributors

Special thanks to **M///Class** for contributing to the project through testing and for the steady commitment shown in following its development.

---

<div align="center">

Released under the [MIT License](LICENSE)

</div>
