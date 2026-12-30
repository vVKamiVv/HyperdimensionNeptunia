# Changelog

All notable changes to this project are documented in this file. The format follows
[Keep a Changelog 1.1.0](https://keepachangelog.com/en/1.1.0/), and releases will follow
[Semantic Versioning](https://semver.org/).

## Unreleased

### Added

- **Build:** Initial `CMakeLists.txt`, `sdk-pins.json`, and `config.toml` wiring `ps3recomp`
  (`e85647a3`) with `BaiserRSXRenderer` on Windows (`clang-cl` + Ninja).
- **Runtime:** Boot runner (`src/main.cpp`) with VFS root selection, `PS3_VFS_ROOT` sync, optional
  `NEP_MAX_SECONDS` watchdog, and `PORT_EXTENSIONS` support.
- **HLE:** Title-specific handlers for `cellKbRead`, `cellFont`/`cellFontFT`, `cellFsStRead*`,
  `cellL10n` (Shift-JIS and EUC-KR), `_cellGcmFunc15`, `cellSaveDataListDelete`,
  `sceNpTrophyAbortHandle`, `sceNpScore*`, and `cellMsgDialogOpenErrorCode`.
- **HLE:** PPC64 ABI overrides for `cellFont` functions whose floating-point or argument layouts
  differ from `ps3recomp`'s generic table.
