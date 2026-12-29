<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/logo-dark.png">
  <img src="docs/images/logo-light.png" alt="zftpd" width="240" />
</picture>

### Move files to and from your PlayStation, Mac or Linux machine, as fast as the cable allows.

An FTP server with a built-in web file manager. One small program, nothing else to install.

[![Latest release](https://img.shields.io/github/v/release/seregonwar/zftpd?style=flat-square&color=14b8ac)](https://github.com/seregonwar/zftpd/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/seregonwar/zftpd/total?style=flat-square&color=0a4f93)](https://github.com/seregonwar/zftpd/releases)
[![Release build](https://img.shields.io/github/actions/workflow/status/seregonwar/zftpd/release.yml?style=flat-square&label=build)](https://github.com/seregonwar/zftpd/actions/workflows/release.yml)
[![MIT license](https://img.shields.io/badge/license-MIT-555?style=flat-square)](LICENSE)

**[Download](https://github.com/seregonwar/zftpd/releases/latest)** · [Install](#install) · [Connect](#connect) · [Features](#features) · [Documentation](#documentation)

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/web-dark.png">
  <img src="docs/images/web-light.png" alt="The zftpd web file manager showing a list of folders and files, with buttons to upload and create" width="860" />
</picture>

</div>

## Install

Get the file for your system from the [latest release](https://github.com/seregonwar/zftpd/releases/latest). Files with `zhttp` in the name include the web file manager; the others are FTP only.

| System | Download | Start it |
|---|---|---|
| **PS5** (firmware up to 14.42) | `zftpd-ps5-zhttp-*.elf` | Send it to your payload loader |
| **PS4** | `zftpd-ps4-zhttp-*.elf` or `.bin` | Send it to your payload loader |
| **PS3** (experimental) | `zftpd-ps3-zhttp-*.pkg` | [Install it from the XMB](#ps3) |
| **macOS** (Apple silicon) | `zftpd-macos-arm64-zhttp-*.app.tar.gz` | [Run it from the Terminal](#macos-and-linux) |
| **Linux** | `zftpd-linux-ftp.tar.gz` | [Run it from the terminal](#macos-and-linux) |

### PS4 and PS5

Start your payload loader, then send zftpd to it. A notification shows the address to connect to. If you send zftpd again while it is running, the new copy replaces the old one.

### PS3

![Install zftpd on PS3 in four steps: copy the package to a USB drive, install it from the XMB, start zftpd, connect from a PC](docs/images/ps3-install.png)

You need custom firmware. On a real console with firmware 4.93 and Cobra 8.5, the screen and FTP work since 1.9.0-beta.3; get [1.9.0-beta.6](https://github.com/seregonwar/zftpd/releases/tag/v1.9.0-beta.6). Please report how it goes on yours in [issue 24](https://github.com/seregonwar/zftpd/issues/24). To start zftpd from a file manager instead, use the `.self`.

To keep FTP on while you play, install 1.9.0-beta.6 and press □ (Run in background) on the zftpd screen. It needs HEN or a custom firmware with Cobra, lasts until you restart the console, and leaves the web file manager off. To stop it, open zftpd again and press □. FTP in the background works on a real console since beta 4, but there games did not start while it was on. Beta 6 uses much less memory to fix that, and has not been tried on a console yet: if a game does not start, stop the background server, or restart the console if it freezes.

Not available on PS3: installed games, PKG installation, downloads from a link, exFAT image extraction, fan control and hardware readings.

### macOS and Linux

```bash
# Linux
tar -xzf zftpd-linux-ftp.tar.gz && cd linux-ftp
./zftpd-linux-*.elf -d ~/share

# macOS
tar -xzf zftpd-macos-arm64-zhttp-*.app.tar.gz
./zftpd-macos-*.app/Contents/MacOS/zftpd -d /
```

| Option | Meaning | Default |
|---|---|---|
| `-d DIR` | Folder to share | current folder |
| `-p PORT` | FTP port | `2121` |
| `-w PORT` | Web port, in `zhttp` builds | `8888` |

The Linux download is FTP only. To get the web file manager too, [build it yourself](docs/building.md) with `make TARGET=linux WERROR=0`.

> [!NOTE]
> On macOS and Linux the web file manager currently opens on `/`. If you share another folder, it says "Access denied" until you open that folder by its full path: `http://<address>:8888/#/files/home/you/share`. FTP is not affected.

## Connect

| | PS4 and PS5 | PS3, macOS, Linux |
|---|---|---|
| **Browser** | `http://<address>:8888` | `http://<address>:8888` |
| **FTP app** | `<address>`, port `2120` | `<address>`, port `2121` |

[FileZilla](https://filezilla-project.org/), [WinSCP](https://winscp.net/) and `lftp` all work well. Any user name and password are accepted.

> [!WARNING]
> Anyone who can reach these ports can read, change and delete your files. Use zftpd on a network you trust and never expose it to the internet.

## Features

**Fast transfers**
- Reaches about 117 MB/s down and 108 MB/s up over wired Gigabit Ethernet, with one transfer and no tuning.
- Resumes interrupted uploads and downloads.
- Copies and moves files on the device itself, without sending them through your PC.

**Web file manager**
- Upload, preview, rename, copy, move and delete from any browser on your network.
- Download a whole selection as one ZIP, built while it downloads, so it needs no free space.
- Extract archives and change file permissions.
- In English, Brazilian Portuguese and Italian. [Add your language](docs/translations.md).

**On PS4 and PS5**
- Download from HTTP, HTTPS, FTP and FTPS links straight to the console, with a queue that survives a restart. PS5 also takes NFS and magnet links.
- See your installed games and [install PKG files](docs/pkg-install.md).
- Set the fan threshold, eject the disc and send [notifications from scripts](docs/API.md).
- Reconnects after [Rest Mode](docs/restmode.md).

**For developers**
- C11 and POSIX, with [bindings](docs/ffi_usage.md) for Rust, Python, Go and Java.
- A [REST API](docs/API.md) behind everything the web file manager does.

## Slow transfers?

1. Use a cable. Wi-Fi is the most common cause.
2. On a PS5 with firmware older than 9.00, copy to USB storage: writing to the internal drive is slower on those versions.
3. For many small files, allow several connections at once in your FTP app.

[More on speed, FTP apps and common problems](docs/usage.md)

## Documentation

| | |
|---|---|
| [Usage guide](docs/usage.md) | Speed, FTP apps, FTP commands, web downloads, "payload already loaded" |
| [Building](docs/building.md) | Requirements, commands and build options for each system |
| [REST API](docs/API.md) | Every web endpoint |
| [Translations](docs/translations.md) | Correct a translation or add a language |
| [Architecture](docs/architecture.md) | How the code is organised |
| [Changelog](CHANGELOG.md) | What changed in each version |

## Help and contributing

Found a bug? [Open an issue](https://github.com/seregonwar/zftpd/issues) with your system, its firmware and the zftpd version. Pull requests are welcome: run `make test` on Linux or macOS first.

## Thanks

- **hippie68** for the PS4 FTP reference implementation
- **John Törnblom** for the PS5 payload framework
- **Drakmor** for the ideas behind server-side copy and move
- **M///Class** for steady testing and support
- **The PlayStation homebrew community** for testing and feedback

Released under the [MIT License](LICENSE).
