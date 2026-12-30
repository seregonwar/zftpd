# Changelog

All notable changes to zftpd. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and releases use
[Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [1.9.0] - 2026-12-30

The first stable release of 1.9.0. The code is the same as 1.9.0-beta.6; the
beta entries below have the details of what changed since 1.8.1.

### Added

- PS3: FTP in the background, also during games. Confirmed on a console with
  firmware 4.93 and Cobra 8.5: a game started and a transfer worked while
  playing (#24).
- PS3: a full screen with addresses, QR code, transfer speed, clients and space.
- Brazilian Portuguese and Italian, on the web page and on the PS3 screen (#26).
- PS4 and PS5: the published files can install PKG files from the web page (#25).

### Fixed

- PS3: zftpd left the screen black, or stopped, on a real console (#24).

## [1.9.0-beta.6] - 2026-12-29

### Fixed

- PS3: with FTP in the background, a game could stop on a black screen or with
  error 80022D19 (#24). The likely cause is memory: the background server held
  about 780 KB of the XMB's memory. It now holds about 290 KB, and takes the
  rest only during a transfer. It still has to be confirmed on a console.
- PS3: the message that FTP is running in the background was sent before the XMB
  could show it. It now comes 5 seconds later.

### Added

- PS3: the log has the memory left to the XMB while FTP runs in the background.

## [1.9.0-beta.5] - 2026-12-28

### Added

- The web page is available in Brazilian Portuguese and Italian (#26). It uses
  the language of the browser; choose another in Settings → Appearance.
- PS3: the zftpd screen is in Portuguese or Italian when the console is.
- A guide to correct a translation or add a language: `docs/translations.md`.

## [1.9.0-beta.4] - 2026-12-28

### Fixed

- PS3: FTP in the background did not start on a console with Cobra, and could
  not be stopped (#24). Cobra starts a plugin on a thread without thread-local
  storage, which the C library needs. Tested with a copy of Cobra's loader in
  the emulator: it still has to be confirmed on a console.
- PS3: when an old background server does not stop, zftpd starts its own server
  instead of only showing an error.

### Added

- PS3: the log has the result of starting and stopping the background server.
- PS4 and PS5: the published files can install PKG files from the web page (#25).
  Installing from a link was tried on a PS5 with firmware 14.42; it has not been
  tried on a PS4.

## [1.9.0-beta.3] - 2026-12-27

### Fixed

- PS3: zftpd now loads the system module that reads the free space of a drive.
  Without it the screen stopped, and probably the web page too, on a real
  console (#24). The emulator does not need the module, so this fix still has to
  be confirmed on a console.

### Added

- PS3: when the screen stops for 20 seconds, zftpd records the step in
  `/dev_hdd0/zftpd-log.txt` and returns to the XMB. The next start skips that
  step. The log also says why the web server did not start.

## [1.9.0-beta.2] - 2026-12-27

### Changed

- PS3: when the GPU does not finish the first frame of the moving background,
  zftpd returns to the XMB, and the next start draws a still background without
  shaders. On a real console 1.9.0-beta left the screen black (#24): this
  release looks for the cause and may not fix it yet.
- PS3: the controller works even when the display does not open.

### Added

- PS3: `/dev_hdd0/zftpd-log.txt` records each step of the display start-up. It
  can be read over FTP when the screen stays black.

## [1.9.0-beta] - 2026-12-26

### Added

- PS3: a full screen in place of the plain message. It shows the addresses, a
  QR code that opens the web file manager on a phone, live transfer speed, FTP
  clients and free space, over a moving background.
- PS3: disconnect every FTP client from the controller. Quitting now asks first
  and warns when a transfer is running.
- PS3: the screen dims after three minutes without a button press.
- PS3: FTP can keep running in the background, also during games, as a plugin of
  the XMB (`zftpd.sprx`, inside the `.pkg`). Start and stop it from the zftpd
  screen. It needs HEN or Cobra and has not been tested on a console yet.
- PS3: an icon for the XMB, and QR codes to support the project.

### Changed

- Building for PS3 needs the ps3dev package of December 2026 or later.
- The README is shorter and starts from installing and connecting. The details
  moved to `docs/usage.md` and `docs/building.md`.

## [1.8.1] - 2026-12-26

### Added

- PS3: a `.pkg` to install zftpd and start it from the XMB. The `.self` alone
  cannot start from there and fails with error 80029530.

### Fixed

- PS3: zftpd shows its addresses on screen and quits with the confirm button.
  Before, the screen stayed black while it was running.
- PS3: zftpd asks for its own main stack instead of the console default.

## [1.8.0] - 2026-12-26

### Added

- **Experimental PS3 port** (`make TARGET=ps3`, PSL1GHT toolchain): FTP
  server and web UI. Tested in RPCS3, not yet on a console. Pages and controls
  that cannot work on PS3 are hidden there.

### Fixed

- The web UI keeps working after zftpd restarts. Before, every change was refused
  with "Invalid or missing CSRF token" until the page was reloaded.
- The web UI reports a lost connection when zftpd stops answering, instead of
  staying on "Connected".
- FTP uploads to Linux and macOS no longer hang when the machine is busy. Each
  hung upload also held two transfer buffers, until every new upload failed.
- A web request that arrived in the same instant as a download could share its
  response, so one side got the other's data and the download was cut short.
- Turning on the DNS filter no longer reports success when it could not start.

### Security

- Launching, installing, repairing and uninstalling titles, the fan threshold,
  and pausing or cancelling a copy now need POST with the CSRF token. Another
  website could trigger them before. Scripts that used GET must switch.

## [1.7.3] - 2026-12-25

### Added

- **PS5 firmware 14.40 and 14.42 support.**
- Installed Games finds titles installed on the M.2 drive, and launch and
  visibility repair work for them (#23).

### Fixed

- **The payload starts on PS5 14.xx.** Earlier releases were built with an SDK
  that stops at 13.60, so they exited at startup on every 14.xx console, even
  where the changelog listed the firmware as supported. Release builds now use a
  pinned, current `ps5-payload-dev/sdk`.
- PS5 HTTP downloads no longer repeat data (#22, #23).

### Changed

- Kernel addresses and structure offsets that the PS5 SDK exports are read from
  the SDK. Only the pager and syscall tables, which it does not export, are still
  listed per firmware in zftpd.

### Known issues

- **Decrypting protected files on PS5 14.xx can panic the console**, especially
  with large applications. Other projects report this on 14.10 and 14.23 with the
  same method. On 14.40 and 14.42 the offset was only checked against kernel
  images, not on a console. Leave *Decrypt protected files* off, and pass
  `"decrypt":0` for game dumps, if you cannot risk a restart.

## [1.7.2] - 2026-12-24

### Fixed

- **SELF decryption on PS5 firmware 14.00, 14.10, 14.20, 14.22 and 14.23.** The
  pager table offset for these releases was missing, so protected files could not
  be decrypted there. The optional net filter still refuses 14.xx.
- **The SELF pager swap can no longer leave the wrong pager behind.**
  `GET /api/debug/kernel` now takes the same lock as a decrypting download, and a
  payload that starts while another one has its swap active no longer remembers
  the temporary value.

## [1.7.1] - 2026-11-27

Storage that the console reported as *Other* and never gave back: packages
staged by the web installer could stay on disk forever, invisible to the user.

### Fixed

- **Staged PKGs are removed when an install fails, not only when it succeeds.**
  Packages uploaded from the web UI land in `/data/zftpd/pkg/`, a directory
  nobody browses. On PS5 they were deleted only after a successful install, so
  an installer `ERROR`, a helper that never connected, an unreachable ELF loader
  or a refused request left the whole PKG behind. Any final outcome now discards
  it. A helper that vanishes without a verdict leaves the file alone, since the
  system installer may still be reading it.
- **Declining "Already installed, replace it?" no longer leaves the upload
  behind.** The web UI deletes the staged package whenever the install does not
  start.
- **Interrupted web uploads are removed.** *Stop sending*, a dropped connection
  or a write error used to leave a truncated file at the target path; it is now
  deleted, as an interrupted FTP `STOR` already was.
- **Startup sweep of stale staged packages.** Files in `/data/zftpd/pkg/` older
  than six hours are removed when the payload starts, which also gives back the
  space lost before this release. On PS5 the sweep only runs once the previous
  instance has actually stopped.
- `pal_file_close()` no longer retries `close()` after `EINTR`. FreeBSD/OrbisOS
  release the descriptor before `EINTR` can be reported, so the retry could
  close a descriptor another session had just opened (an upload, a socket).

### Notes

- Deleting files over FTP was already correct: `DELE`/`RMD` unlink immediately
  and no transfer path keeps a descriptor on a deleted file. If space still looks
  used after an FTP delete, check `/data/zftpd/pkg/` and whether the figure
  updates after a reboot.

## [1.7.0] - 2026-10-28

Closes the four issues opened against v1.6.0 (#13, #14, #17, #18) and picks up
the FTP protocol fixes from upstream PRs #15, #16 and #19.

### Added

- **PS5 firmware 14.00 and 14.10 support**, alongside every firmware supported so
  far (1.00 … 13.60).
- **Permission editing from the web UI** (#14): a *Permissions…* dialog in the
  file manager, the `POST /api/chmod` endpoint behind it and the `mode` field in
  `/api/list`, so the `rwx` bits can be read and changed without an FTP client.
- **SELF decryption pre-check** (#17): `GET /api/file/decrypt_check` reports
  whether a container can be decrypted, and a single-file download asks before
  saving one that would arrive still encrypted.
- **Native PS5 uninstall** through the embedded installer helper: uninstall no
  longer needs a reboot on 13.60.
- `WERROR=0` make knob, for host toolchains whose optimiser warnings are not
  actionable; release builds keep `-Werror`.

### Changed

- **Startup no longer dead-ends on a previous instance** (#18). `instance.pid`
  is a control identity, not a lock: the saved token authenticates the
  cooperative stop, stale/reused/malformed identities are ignored, and a payload
  that survives SIGTERM is left running instead of demanding a console reboot.
  The new instance starts beside it on the first free FTP port in 2120-2129 and
  the toast names the port that works; a busy HTTP port is reported instead of
  failing silently.
- **Downloads degrade to buffered I/O** (#13) instead of aborting. When
  `sendfile()` is unavailable (encrypted data channel, rate limiter) or fails
  mid-transfer on a mount whose vnode pager cannot serve it, RETR and
  `/api/file/get` continue with `pread`/`read` + send.
- **FEAT replies follow RFC 2389** and multiline replies follow RFC 959: numeric
  intermediate lines are prefixed with a space (PR #15, #19).
- `SIZE` answers `550` for directories, FIFOs and other non-regular files instead
  of their metadata size (PR #19).
- PS5 install and uninstall error codes are parsed as signed native values, so a
  failure is no longer reported as success (PR #15, #16).

### Fixed

- #18, *previous instance is stuck, restart console*: a stale `instance.pid`
  naming a reused or vanished pid no longer blocks startup.
- #13, *PS5 hangs on FTP download from an exFAT image mount*: buffered fallback
  in both the FTP and the HTTP download path.
- #17, *Decrypt protected files does not decrypt `/decid_update.elf`*: an
  undecryptable SELF now answers `422` with the reason, logs a
  `[self] cannot decrypt` line and is never served as the encrypted container
  without saying so.
- #14, *Allow permission editing*: `rwx` bits are editable from the web UI.
- A browser that cancels a download no longer kills the process: socket writes use
  `MSG_NOSIGNAL` and `sendfile()` blocks and drains `SIGPIPE` on Linux, so the
  guarantee also holds for the FFI library and test harnesses that install no
  signal handler.
- Two host tests no longer overflow a `realpath()` buffer under `_FORTIFY_SOURCE`
  (`test_http_api_common`, `test_http_response_stream`); `test_transfer_queue`
  skips cleanly when libcurl is absent.

### Tests

- `test_instance_control` covers stale, reused, missing, zombie and malformed
  identities plus both conflict paths.
- New coverage for the console `sendfile` fallback, encrypted RETR, `chmod` and
  `decrypt_check`.
- Suite: 37 passed, 0 failed, 3 skipped (the libcurl-only tests).

### Notes

- PS5 zhttp builds still need the PacBrew `ps5-payload-curl` and
  `ps5-payload-libnfs` portlibs; without them `make TARGET=ps5` stops with a clear
  message. `ENABLE_LIBCURL=0 ENABLE_LIBNFS=0` builds the payload without the
  download backends.
- FAT/exFAT mounts accept `chmod()` and keep their own bits: `/api/chmod` reports
  the effective mode with `"supported": false`, and the web UI repeats it.

[Unreleased]: https://github.com/seregonwar/zftpd/compare/v1.7.1...HEAD
[1.7.1]: https://github.com/seregonwar/zftpd/compare/v1.7.0...v1.7.1
[1.7.0]: https://github.com/seregonwar/zftpd/compare/v1.6.0...v1.7.0
