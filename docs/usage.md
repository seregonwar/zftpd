# Usage guide

- [Speed](#speed)
- [FTP apps](#ftp-apps)
- [FTP commands](#ftp-commands)
- [Web file manager](#web-file-manager)
- [Web downloads](#web-downloads)
- [Starting zftpd twice on a console](#starting-zftpd-twice-on-a-console)

## Speed

Measured with one transfer over wired Gigabit Ethernet:

| Direction | Speed |
|---|---|
| Download | 117 MB/s |
| Upload | 108 MB/s |
| Limit of the cable | 125 MB/s |

zftpd sends files straight from the disk to the network with `sendfile` where the system supports it. It uses normal buffered reads when that is not possible or not safe:

- on PS4 and PS5 for exFAT/FAT, PFS and nullfs mounts;
- when a speed limit or encryption is on;
- when `sendfile` fails during a transfer, so the download continues.

### Get the best speed

- **Use a cable.** Wi-Fi, powerline and MoCA adapters add delays that slow long transfers. The best setup is a cable straight from the console to the PC, with fixed addresses such as `192.168.100.1` and `192.168.100.2`.
- **Avoid other traffic.** Do not transfer while the console downloads games or updates.
- **Leave encryption off** on a network you trust. `AUTH XCRYPT` makes the speed depend on the processor.

### PS5 internal storage

On PS5, writing to the internal drive (`/data/...`) depends on the firmware. These uploads were measured on several consoles over Gigabit Ethernet:

| Firmware | Upload to internal storage |
|---|---|
| 4.03 | about 20 MB/s |
| 8.60 | about 50 MB/s |
| 9.00 | about 85 MB/s |
| 10.00 | about 113 MB/s |

USB storage (`/mnt/usb0/...`) reached about 113 MB/s on every firmware, so use it on older versions.

### Linux with very fast disks

The default settings are enough for Gigabit. For faster networks you can raise the socket limits, as root:

```bash
sysctl -w net.core.rmem_max=134217728
sysctl -w net.core.wmem_max=134217728
sysctl -w net.ipv4.tcp_rmem="4096 87380 134217728"
sysctl -w net.ipv4.tcp_wmem="4096 65536 134217728"
```

Add them to `/etc/sysctl.conf` to keep them after a restart.

## FTP apps

| App | System | Notes |
|---|---|---|
| FileZilla | Windows, macOS, Linux | Good general choice. Allow several connections for folders with many files |
| WinSCP | Windows | Fast, recovers well from errors |
| lftp | Linux, macOS | Command line. `pget -n 4` downloads one file in parallel parts |
| Cyberduck | macOS, Windows | Fine for occasional transfers |

Avoid the FTP support built into the operating system: it is slow and cannot resume.

Use **binary** mode and **passive** mode. Both are normally the default.

## FTP commands

| Group | Commands |
|---|---|
| Login | `USER` `PASS` `QUIT` `NOOP` |
| Folders | `CWD` `CDUP` `PWD` |
| Listing | `LIST` `NLST` `MLSD` `MLST` |
| Transfer | `RETR` `STOR` `APPE` `REST` |
| Files | `DELE` `RMD` `MKD` `RNFR` `RNTO` |
| Copy on the server | `CPFR` `CPTO` `COPY` |
| Data connection | `PORT` `PASV` `EPSV` |
| Information | `SIZE` `MDTM` `STAT` `SYST` `FEAT` `HELP` |
| Parameters | `TYPE` `MODE` `STRU` `OPTS` `CLNT` |
| Permissions | `SITE CHMOD` |
| Encryption | `AUTH XCRYPT`, in builds that include it |

On PS4 and PS5, `FEAT` lists `XZFTPD-RETR RAW-ONLY`. It means that binary FTP downloads return the exact bytes on disk, including the original container of SELF files. The web download settings do not change this.

## Web file manager

The web file manager has no login. Use it on a network you trust.

- **Download as ZIP:** select files or folders. The archive is built while it downloads, so the device needs no free space.
- **Permissions:** right-click an item and choose **Permissions…**. The window shows the mode the disk really kept: FAT and exFAT accept the change and ignore it.
- **Protected files on PS4 and PS5:** downloads return the original bytes. To decrypt SELF files, turn on *Settings → Downloads → Decrypt protected files*. If a file cannot be decrypted, zftpd says why instead of sending the encrypted one.
- **Notifications:** `GET /api/notify?text=Hello` shows a message on the console, for example from Home Assistant. See the [REST API](API.md).
- **Eject the disc:** in the System page, on consoles with a drive. It comes from [BD-EJ](https://github.com/seregonwar/BD-EJ).

## Web downloads

On PS4 and PS5, paste a link in the Transfers page and the console downloads the file by itself.

| Link | PS4 | PS5 |
|---|---|---|
| HTTP, HTTPS, FTP, FTPS | yes | yes |
| `nfs://` | no | yes |
| `magnet:` | no | yes, in release builds |

Two downloads run at once and the others wait in a queue of up to 16. You can pause, cancel, retry or start over.

Unfinished files are named `<name>.zftpd.part` and get their final name when complete. Magnet downloads use a folder with the same ending until every piece is checked. The queue is saved in `/data/zftpd/transfers.state`, so downloads continue after a restart from the bytes already on disk. Paused downloads stay paused. Removing a completed download from the list does not delete the file.

## Starting zftpd twice on a console

If you send zftpd while it is already running on PS4 or PS5, the new copy asks the old one to stop and takes its place.

If the old copy does not stop, the new one starts anyway:

- FTP uses the first free port from `2120` to `2129`. The notification shows which one, for example `Old zftpd still running: use FTP port 2121`.
- The web port does not change. If the old copy still holds it, a second notification says `ZHTTP port 8888 busy (old zftpd)`. Restart the console to free it.

A leftover `/data/zftpd/instance.pid` after a crash or a restart does not stop zftpd from starting.
