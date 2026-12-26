# Building zftpd

```bash
make TARGET=linux      # or macos, ps3, ps4, ps5
```

Without `TARGET`, `make` builds for the machine you are on. The result goes to `build/<target>/release-zhttp/`, with the version in the file name.

## Requirements

All targets need `make` and a C11 compiler (`gcc` or `clang`). The consoles also need their SDK:

| Target | Needs |
|---|---|
| PS3 | The [ps3dev](https://github.com/ps3dev/ps3dev/releases/tag/nightly-2026-12-18) package, with `PS3DEV` pointing to it (default `/usr/local/ps3dev`) |
| PS4 | `PS4_PAYLOAD_SDK`. Web downloads also need the PacBrew PS4 portlibs: run `tools/fetch_pacbrew_ps4.sh` |
| PS5 | `PS5_PAYLOAD_SDK`, from the PacBrew bundle with libcurl and libnfs. Firmware 14.40 and 14.42 need an SDK at commit `dfcd88c5` or later |

[External dependencies](dependencies.md) lists the pinned versions.

## Build options

Add these to the `make` command, for example `make TARGET=ps5 ENABLE_ZHTTPD=0`.

| Option | Effect | Default |
|---|---|---|
| `BUILD_TYPE=debug` | Debug build | `release` |
| `ENABLE_ZHTTPD=0` | FTP only, without the web file manager. The output folder loses `-zhttp` | `1` |
| `ENABLE_LIBCURL=0` | No downloads from links | on for consoles when the library is found |
| `ENABLE_LIBARCHIVE=1` | PS5: extract more archive formats than ZIP. Install PacBrew `ps5-payload-libarchive` first | `0` on PS5 |
| `ENABLE_LIBTORRENT=1` | PS5: magnet links. Run `bash tools/build_ps5_libtorrent.sh "$PS5_PAYLOAD_SDK"` first | `0` |
| `WERROR=0` | Do not stop on compiler warnings. Use it if your compiler is newer than ours | `1` |
| `ARTIFACT_PREFIX=name` | Start of the output file name | `zftpd` |
| `ffi_langs=rust,python` | Build [language bindings](ffi_usage.md) | none |

Run `make clean` with the same options when you change them.

## Several builds at once

| Command | Builds |
|---|---|
| `make release-all` | Every platform whose toolchain is found |
| `make debug-all` | The same, as debug builds |
| `make release-matrix` | Every platform found, with and without the web file manager |

## Output files

| Target | Files |
|---|---|
| Linux | `.elf` |
| macOS | program without extension |
| PS3 | `.pkg` (XMB, with the `zftpd.sprx` background plugin), `.self` (file managers), `.elf` |
| PS4, PS5 | `.elf`, `.bin` |

## Tests

```bash
make TARGET=linux test     # or TARGET=macos
```

Tests run on Linux and macOS only.

## PS4 web downloads

The PS4 build looks for libcurl through the target toolchain only: `orbis-pkg-config` or `orbis-curl-config` in `PS4_PAYLOAD_SDK`, or the `OPENORBIS` environment. It never uses the libcurl of your computer. If the library is missing, the build goes on without web downloads.

For a custom installation, set `PS4_PKG_CONFIG`, `PS4_CURL_CONFIG` and `PS4_CA_BUNDLE`.

## Compile-time settings

Server settings are in [`include/ftp/ftp_config.h`](../include/ftp/ftp_config.h) and [`include/http/http_config.h`](../include/http/http_config.h). The most useful ones:

| Setting | Meaning | Default |
|---|---|---|
| `FTP_DEFAULT_PORT` | FTP port | `2120` on PS4 and PS5, `2121` elsewhere |
| `HTTP_DEFAULT_PORT` | Web port | `8888` |
| `FTP_MAX_SESSIONS` | Clients connected at once | `8` on PS3, `32` elsewhere |
| `FTP_SESSION_TIMEOUT` | Seconds before an idle client is disconnected | `7200` on PS4 and PS5, `300` elsewhere |
| `FTP_TRANSFER_RATE_LIMIT_BPS` | Speed limit. Always off on PS5 | `0` (no limit) |
| `FTP_LOG_COMMANDS` | Log every FTP command | `1` |
| `FTP_ENABLE_CRYPTO` | ChaCha20 encryption with `AUTH XCRYPT` | on for Linux and macOS, off on consoles |
| `FTP_CRYPTO_PSK` | Key for `AUTH XCRYPT`. The default is public: change it before you rely on encryption | in the file |
| `TRANSFER_MAX_CONCURRENT` | Web downloads running at once | `2` |
