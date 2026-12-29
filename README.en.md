# TarBackupFlow

English | [简体中文](README.md)

A local archive and backup tool for Windows. It packages multiple folders into tar archives (uncompressed, gzip, or zstd), creates SHA-256 verification manifests, and extracts and verifies archives in batches. Written in C++17 with native Win32 controls and shipped as a single executable, with no Python, .NET, or other runtime required.

Version: 1.0　Author: 吕了了

![Backup tab](docs/screenshot-backup.png)

![Extract tab](docs/screenshot-extract.png)

## Features

- **Batch backup**: add and select multiple folders; each folder becomes its own tar archive, preserving directory structure and file modification times.
- **Streaming writes**: read and write on the fly without loading folders into memory or creating intermediate files. Unreadable or access-denied items are recorded as failures without stopping the rest of the task.
- **Compression options**: none (`.tar`), gzip (`.tar.gz`), or zstd (`.tar.zst`).
- **Integrity verification**: computes a whole-archive SHA-256 and writes a sibling `.mf` manifest (compression, entry count, file list and sizes, digest, creation time). Optional post-backup verification is available.
- **Batch extraction**: supports `.tar`, `.tar.gz`, `.tgz`, and `.tar.zst`. Each archive is extracted to a subfolder named after the archive in the destination directory; overwrite confirmation is shown when the subfolder is not empty.
- **Extraction verification**: optionally checks the whole-archive SHA-256, manifest entries and sizes, and the existence and size of extracted files. If no `.mf` manifest is found, verification is skipped automatically.
- **Path safety**: entries containing `..`, absolute paths, drive letters, or colons are rejected; unsupported entry types are skipped with a warning.
- **Native UI**: two tabs, freely resizable, system controls with modern visual styles.
- **Single-file release**: `TarBackupFlow.exe` is statically linked and depends only on system DLLs.
- **Cancellation**: backup and extraction tasks can be cancelled at any time; files already extracted are kept on cancellation.

## Download and Run

Download `TarBackupFlow.exe` from Releases and run it directly. The program requests administrator privileges via UAC at startup so it can read protected folders and restore to protected locations. If authorization is denied, the program will not start.

Archives and manifests are not encrypted. Protect sensitive data with disk encryption or encrypted containers.

## Usage

### Backup

1. On the **备份** (Backup) tab, click **添加文件夹…** to select one or more folders.
2. Check the folders to include. **全选** selects all, **全不选** clears the selection, and **移除选中** removes the selected rows.
3. Choose an output directory and a compression option, and keep **打包后校验** checked if post-backup verification is desired.
4. Click **开始备份**. Progress, results, and errors appear at the bottom of the window. Each archive gets a sibling `.mf` manifest.

Compression guide:

- **zstd**: recommended default; fast compression and extraction, with a ratio comparable to or slightly better than gzip.
- **gzip**: best compatibility with other systems and tools.
- **none**: fastest; suitable for data that is already compressed (videos, images, installers, etc.).

### Extraction

1. On the **解包** (Extract) tab, click **添加归档…** to select one or more archives.
2. Check the archives to extract.
3. Choose a destination directory and keep **解压后校验** checked if verification is desired.
4. Click **开始解包**. Each archive is extracted to `destination\archive-name\` (for example, `data.tar.zst` is extracted to `destination\data\`).

The verification manifest must sit next to the archive with the same base name (`data.tar.zst.mf` for `data.tar.zst`). Verification compares the whole-archive SHA-256, manifest entries and sizes, and the existence and size of extracted files. Any mismatch is reported in the log.

### Compatibility

Archives use the tar container format. The `.mf` manifest format is compatible with the upstream project `tar-backup-gui`, so archives and manifests from either tool can be extracted and verified by the other.

## Command Line

```
TarBackupFlow.exe              Start the graphical interface
TarBackupFlow.exe --selftest   Run headless self-tests (backup, compression, verification, extraction)
TarBackupFlow.exe --version    Show version
TarBackupFlow.exe --help       Show help
```

`--selftest` runs in a temporary directory, prints "自检通过。" on success, and returns exit code 0.

## Requirements

- Runtime: Windows 10 or later (x64)
- Build: Windows with MinGW-w64 providing `g++` (C++17), `gcc`, and `windres`

## Build from Source

Install MinGW-w64 and add `g++`, `gcc`, and `windres` to `PATH`, or edit `CXX`, `CC`, and `WINDRES` at the top of `Makefile`. Then run:

```bat
mingw32-make
```

The output is `dist\TarBackupFlow.exe`. The build scripts use built-in PowerShell to create directories and publish the binary.

```bat
mingw32-make clean      :: remove build outputs
mingw32-make selftest   :: build and run self-tests
```

## Layout

```
Makefile              Build script (MinGW-w64)
publish.ps1           Publish step (copies the executable to dist)
src/                  Source code, resources, icon, and application manifest
third_party/zlib/     zlib 1.3.1 sources
third_party/zstd/     zstd 1.6.0 amalgamated sources and licenses
docs/                 Screenshots for this README
dist/                 Build output (not version-controlled)
```

## License and Acknowledgements

Licensed under the [MIT License](LICENSE). Copyright (c) 2026 吕了了.

- Features and the `.mf` manifest format are inspired by the open-source project `tar-backup-gui` (MIT License, Copyright (c) 2026 Nicole). Its license notice is included in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- License details for zlib 1.3.1 and zstd 1.6.0 are provided in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and their respective `third_party` directories.
