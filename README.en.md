<img src="assets/zfm-icon.png" width="84" alt="ZPAQ-fm">

# Z-PAQ File Manager

[Русский](README.md) · [English](README.en.md) · **ZPAQ-fm 1.0** · © 2026 nr084

A two-panel file manager for Windows, Linux and macOS. Open a ZPAQ archive like a directory, mark files and copy them to the opposite panel. Both engines are built in.

![Archive and destination panel](docs/images/archive-en.png)

## Download ZPAQ-fm 1.0

| Platform | Architecture | Download |
|---|---|---|
| Windows | x64 | [zfm-x64.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm-x64.exe) |
| Windows | ARM64 | [zfm-arm64.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm-arm64.exe) |
| Windows | x86 | [zfm-x86.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm-x86.exe) |
| macOS | Intel + Apple Silicon | [ZPAQ-fm-macos-universal.dmg ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/ZPAQ-fm-macos-universal.dmg) |
| Ubuntu / Debian | amd64 | [zfm_1.0_amd64.deb ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm_1.0_amd64.deb) |
| Ubuntu / Debian | arm64 | [zfm_1.0_arm64.deb ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm_1.0_arm64.deb) |
| RHEL / Fedora | x86_64 | [zfm-1.0-1.x86_64.rpm ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm-1.0-1.x86_64.rpm) |

[Website](https://nr084.github.io/zpaq-fm/en.html) · [SHA-256](https://github.com/nr084/zpaq-fm/releases/download/v1.0/Checksums.sha256) · [BSD-2-Clause](LICENSE)

## Getting started

- **Windows** — run the x64, x86 or ARM64 executable from a terminal.
- **Linux** — install the amd64 or arm64 DEB, or the x86_64 RPM. Run `zfm`.
- **macOS** — open the DMG, copy `zfm` to a writable directory and run `./zfm` in Terminal. One binary supports Intel and Apple Silicon.

## Working with archives

1. Open the destination directory in one panel. Press Tab and locate the archive in the other panel.
2. Press Enter on a .zpaq file. Use the arrow keys to navigate and Space to mark files.
3. Press F5 to copy the selection or F4 to extract. Enter a mask such as `*.txt;*.pdf` to filter files.
4. To create or update an archive, mark the source files and press F2. Open F9 to access history.

| Key | Action |
|---|---|
| F1 / F3 | Help / view |
| F6 / F7 / F8 | Move / create directory / delete |
| F9 / F10 | Menu / quit |
| Tab / Esc | Switch panel or field / cancel |

![Extract by file mask](docs/images/extract-en.png)

## Engines and history

Classic ZPAQ 7.15 is the default and supports levels 0–5. Level 0 keeps deduplication without compression. Select zpaqfranz 66.1 to enable method 6 (m4.5). Both write ZPAQ archives. Selective extraction reads the required blocks, so a small file can still require decoding a full block.

![About ZPAQ-fm](docs/images/about-en.png)

## Checksums

Choose checksum creation from F9. The default name is `Checksums.sha1`. Write one list, one per directory or a separate checksum beside each file. CRC32 uses SFV and produces `Checksums.sfv`. SHA3-256 produces `Checksums.sha3-256`. Existing lists with uppercase extensions remain readable.

## Command line

```
zfm --version
zfm --add backup.zpaq notes.txt
zfm --list backup.zpaq
zfm --test backup.zpaq
zfm --history backup.zpaq
zfm --extract backup.zpaq out
zfm --rollback backup.zpaq 1 restored
zfm --checksum-create SHA1 Checksums.sha1 notes.txt
zfm --checksum-verify Checksums.sha1
```

Use --rollback to extract a snapshot into a directory while leaving the archive intact. The --repair command currently only reads the file list. Checksum verification returns 2 on failure. Run zfm --key-test to diagnose SSH keys.

## Settings and limits

Windows stores zfm.ini next to the executable. Linux uses the program directory if writable. Otherwise Linux and macOS use $XDG_CONFIG_HOME/zpaq-fm/zfm.ini or ~/.config/zpaq-fm/zfm.ini. Set ZPAQ_THEME to norton, green, amber or mono to change the theme.

The writer loads each input file into memory and accepts up to 2,147,479,540 bytes per file. This implementation limit does not apply to reading large archives.

## Version 1.0

Two panels, engine selection, archive history, masked extraction and checksum verification. Updated product name, Windows icon and automatic checksum filenames. The ZPAQ format is unchanged.

## Acknowledgements

Thank you to Matt Mahoney for creating [ZPAQ](https://github.com/zpaq/zpaq) and the libzpaq library, and to Franco Corbelli for developing [zpaqfranz](https://github.com/fcorbelli/zpaqfranz) and its m4.5 compression method.

[NOTICE.txt](NOTICE.txt)
