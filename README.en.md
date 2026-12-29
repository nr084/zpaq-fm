<img src="assets/zfm-icon.png" width="84" alt="ZPAQ-fm">

# Z-PAQ File Manager

[Русский](README.md) · [English](README.en.md) · **ZPAQ-fm 1.1** · © 2026 nr084

A two-panel file manager for Windows, Linux and macOS. Open a ZPAQ archive like a directory, mark files and copy them to the opposite panel. Both engines are built in.

![Archive and destination panel](docs/images/archive-en.png)

## Download ZPAQ-fm 1.1

| Platform | Architecture | Download |
|---|---|---|
| Windows | x64 | [zfm-x64.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.1/zfm-x64.exe) |
| Windows | ARM64 | [zfm-arm64.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.1/zfm-arm64.exe) |
| Windows | x86 | [zfm-x86.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.1/zfm-x86.exe) |
| macOS | Intel + Apple Silicon | [ZPAQ-fm-macos-universal.dmg ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.1/ZPAQ-fm-macos-universal.dmg) |
| Ubuntu / Debian | amd64 | [zfm_1.1_amd64.deb ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.1/zfm_1.1_amd64.deb) |
| Ubuntu / Debian | arm64 | [zfm_1.1_arm64.deb ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.1/zfm_1.1_arm64.deb) |
| RHEL / Fedora | x86_64 | [zfm-1.1-1.x86_64.rpm ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.1/zfm-1.1-1.x86_64.rpm) |

[Website](https://nr084.github.io/zpaq-fm/en.html) · [SHA-256](https://github.com/nr084/zpaq-fm/releases/download/v1.1/Checksums.sha256) · [BSD-2-Clause](LICENSE)

## What’s new since 1.0

Version 1.1 lets you save a large folder in one snapshot, keep using both panels and verify the result against multiple checksum lists. The ZPAQ format is unchanged.

- **Large files** — Version 1.0 loaded each file into memory. F2 now processes data in blocks and saves the entire selection, including empty folders, in one snapshot. Adjust block size and content comparison.
- **History and recovery** — Browse versions by number or UTC date. Switch between changes and the complete tree. F8 records a deletion in a new snapshot. The --restore command appends an earlier state while preserving history.
- **Background jobs** — Enable background mode and press B to view or cancel jobs. F4 extracts multiple archives in sequence. Copy and extract dialogs show throughput and processed bytes. Resizing the terminal redraws the panels.
- **Writes and timestamps** — FM checks the size of staged files before replacement. Optional SHA1 readback and directory modification time restoration are available. Regular copies preserve subsecond precision where supported.
- **Checksums** — Press Enter on a list or enter *.sha;*.sfv through F9. The live report shows algorithms, matches, mismatches and reasons for skipped checks. Press F2 to isolate issues.
- **Inside archives** — Search for case-sensitive UTF-8 text, read multipart sets and configure NTFS alternate data streams on Windows. F3 previews files up to 10 MiB.
- **Settings and help** — F9 → Settings gives direct access to ZPAQ packing, encryption, history, extraction and background jobs. A box below the list explains each setting. Set a password for the session or enter one for each new archive. Clicking a menu item highlights the selected command before its dialog opens. F7 selects the new folder without opening it. After F8 deletes the current item, the cursor moves to the next remaining row or to the previous one at the end of the list. Import a WCX zpaq.ini profile, verify extracted files and restore directory timestamps. F1 covers archive commands, background jobs and checksums.

![Verifying SHA1 and CRC32 across four lists](docs/images/checksums-en.png)

## Getting started

- **Windows** — run the x64, x86 or ARM64 executable from a terminal.
- **Linux** — install the amd64 or arm64 DEB, or the x86_64 RPM. Run `zfm`.
- **macOS** — open the DMG, copy `zfm` to a writable directory and run `./zfm` in Terminal. One binary supports Intel and Apple Silicon.

## Working with archives

1. Open the destination directory in one panel. Press Tab and locate the archive in the other panel.
2. Press Enter on a .zpaq file. Use the arrow keys to navigate and Space to mark files.
3. Press F5 to copy the selection or F4 to extract. Enter a mask such as `*.txt;*.pdf` to filter files.
4. To create or update an archive, mark the source files and press F2. Open F9 to access history.

ZPAQ stores modification times in UTC to the second. Local times may look different in another time zone. Enable “Restore directory timestamps” under ZPAQ · Extraction to restore recorded times for nested and empty folders. Filtered extraction also restores newly created parent folders. Archives do not restore creation or last access times. Ordinary copies retain fractional seconds where supported and preserve creation times on Windows.

Copy and extraction dialogs show the transfer rate over the last second beside the name. Units adjust automatically. Copying measures bytes transferred, extraction measures ZPAQ block processing. In the progress window, Enter, Esc, F10 or clicking Cancel asks for confirmation. No is selected by default. Use the arrow keys or Tab to change the answer. Enter confirms it and Esc resumes the operation. Completed copies remain on disk.

The progress window and panels redraw on resize and refresh once a minute. FM checks each staged file size before replacement. Enable “Verify written files (SHA1)” under ZPAQ · Extraction to read the output back. This optional extra pass is off by default. A mismatch stops the current batch before replacement. Use Alt+V with an independent SHA1 list to compare against the original files.

During extraction the lower left shows the data processed and the right shows the percentage for the current archive. Narrow windows omit the total. Shared blocks can make the workload differ from the combined file sizes.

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

Press F1, then 2 for creation instructions or 3 for verification. In Help, ← → switches topics, ↑ ↓ and PgUp / PgDn scroll the text, Esc returns to the index and F10 closes Help.

1. Select a file on disk or mark several with Space. Extract archived files with F5 first.
2. Press `Alt+H` or choose F9 → Command → Create checksums. Press Home in the algorithm list to select CRC32.
3. For a single list, leave both separate-file options off. Press Enter and confirm `Checksums.sfv`. Tab changes sections and Space toggles a checkbox.
4. On `Checksums.sfv`, press F3 to view the values or Enter to verify. You can also use `Alt+V` or F9 → Command → Verify checksums.

The header shows the list count and checksum types. Checked includes matches and mismatches. Not checked covers missing files, errors and lists skipped (SKIP) because they contain no valid sums or exceed the size limit.

Press Enter or click a checksum file to start verification. For a batch, choose F9 → Command → Verify checksums and accept the default mask `*.sha` or change it to another pattern such as `*.sha;*.sfv`. Matching is limited to the specified directory. Mask searches skip and report files over 2 MiB. Open larger lists directly. Files without a valid checksum entry are flagged in the report.

The active row shows a spinner and percentage. F2 toggles the issue filter, ↑ ↓ and PgUp/PgDn scroll, ← → reveal long lines and End follows new results. Esc stops verification. Press it again to close. In .sha files a 40-digit hexadecimal digest identifies SHA1.

The terminal clears on exit. CRC32 uses SFV order (filename then checksum). Legacy FM lists remain readable. Use the suggested extensions for SHA3 and BLAKE3.

OK means a match, BAD a mismatch, MISSING a missing file and ERROR an invalid line, a read failure or a file changed during hashing. To test an archive without an external list, choose Test archive.

New profiles use SHA1 (`Checksums.sha1`). Your last choice is saved. Generated extensions are lowercase. Existing lists with uppercase extensions remain readable.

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

Clicks and arrow keys move the cursor without scrolling while it stays in view. The wheel scrolls the panel under the pointer by three rows per notch without switching the active panel. Each panel shows free space and drive capacity in its lower right corner. Inside an archive the figures refer to its drive. Units scale independently in steps of 1024. Narrow panels show free/total or just free space. A dash means the information is unavailable. Color.SpaceForeground in zfm.ini follows the theme when set to auto.

Windows stores zfm.ini next to the executable. Linux uses the program directory if writable. Otherwise Linux and macOS use $XDG_CONFIG_HOME/zpaq-fm/zfm.ini or ~/.config/zpaq-fm/zfm.ini. Set ZPAQ_THEME to norton, green, amber or mono to change the theme.

## ZPAQ options in 1.1

Open F9 → Settings and choose a ZPAQ section. The Setting description box below the list explains what the selected option changes. Click a row or use the arrow keys, then press Enter to change its value. Settings are saved in zfm.ini. Place zpaq.ini beside the profile to import WCX defaults. Saved FM settings take priority. To import explicitly, run zfm --import-wcx zpaq.ini.

- Packing. F2 writes the selection as one snapshot, including empty directories. Large files are split into blocks. Automatic block sizes are 16 MiB for levels 0–1 and 64 MiB otherwise. Enable content comparison if files may change without a change in size or timestamp.
- History. Enable all versions and open an archive. Folders use version numbers or UTC dates. They show changes by default. Enable full snapshots to restore the complete tree. Optional folders show the latest state and a custom version. F8 in normal view records a deletion. Earlier snapshots remain available. Ordinary F2 updates preserve other entries. Choosing an earlier base version undoes later changes in a new snapshot after confirmation.
- ZPAQ · Extraction. F3 previews a file up to 10 MiB. Asterisks mark the ends of the viewer title bar. F5 extracts a selection. The Command menu includes history, verification and case-sensitive UTF-8 content search. Set the digit count to three for part001.zpaq and open the first volume. Multi-volume archives are read-only. Windows can store and restore NTFS streams with the base file when ADS options are enabled.
- Background jobs. Enable background packing and extraction to continue using the panels. Press B to view jobs or cancel a selected job. Multiple archives selected in a single F4 operation are extracted sequentially. Cancelling a pack operation from the panels discards the unfinished update.

Under ZPAQ · Encryption choose Set password until exit. Enter the password, press Enter and confirm it. After restart FM asks again when creating an archive. Choose Ask when creating an archive to use different passwords. No encryption clears the session key. Only the encryption flag is saved in the INI file. Existing archives retain their original protection. For CLI operations use the ZFM_PASSWORD environment variable and clear it afterwards. Avoid placing passwords on the command line.

Additional commands

    zfm --set engine=classic BlockSize=4
    zfm --add backup.zpaq notes.txt images
    zfm --search backup.zpaq Report
    zfm --delete backup.zpaq notes.txt
    zfm --restore backup.zpaq 1

BlockSize is a power of two in MiB. Use 4 for 16 MiB or 255 for automatic sizing. --restore appends a new snapshot matching the selected version. --rollback only extracts that version into a directory.

## Version 1.0

Two panels, engine selection, archive history, masked extraction and checksum verification. Updated product name, Windows icon and automatic checksum filenames. The ZPAQ format is unchanged.

## Acknowledgements

Thank you to Matt Mahoney for creating [ZPAQ](https://github.com/zpaq/zpaq) and the libzpaq library, and to Franco Corbelli for developing [zpaqfranz](https://github.com/fcorbelli/zpaqfranz) and its m4.5 compression method.

[NOTICE.txt](NOTICE.txt)
