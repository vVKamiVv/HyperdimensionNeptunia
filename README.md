# Hyperdimension Neptunia Recomp

A static recompilation of the PlayStation 3 release of **Hyperdimension Neptunia** (`BLUS30701`, USA),
built on [ps3recomp](https://github.com/sp00nznet/ps3recomp) and
[BaiserRSXRenderer](https://github.com/vVKamiVv/BaiserRSXRenderer).

> **Early stage (research & bring-up):** the game boots, mounts all 13 `.cpk` archives, runs its SPURS
> policy module, decodes MPEG-2 intro video, and renders frames on Direct3D 12 through
> `BaiserRSXRenderer` with zero unresolved boot imports. Textures are not implemented in
> `BaiserRSXRenderer` yet (every texture currently samples as plain white), and play beyond boot and
> the opening movie has not been tested.

**No game data, executables, or keys are included in this repository.** Running or building this
project requires files extracted from a legally owned copy of the game.

## Status

- **Target build:** `BLUS30701` (Hyperdimension Neptunia, USA, disc v01.00).
- **Platform:** Windows x64 (`clang-cl` + Ninja). Linux and macOS wait on `ps3recomp`'s move from
  SDL2 to SDL3 for `BaiserRSXRenderer`.
- **PPU / SPU lifting:** 19,865 PPU functions (14,475 detected functions plus tail-entry wrappers),
  1 embedded SPU ELF, and 1 raw 2,432-byte SPURS policy module.
- **Boot & HLE:** reaches rendered frames with 0 unresolved NIDs across boot (`cellSaveData`
  autoload, `sceNpTrophy` registration, `cellFont`/`cellFontFT`, `cellKb`, `cellFsStRead*`,
  `cellL10n` Shift-JIS/EUC-KR conversions).
- **Graphics:** renders through `BaiserRSXRenderer` (SDL3 GPU / Direct3D 12 and Vulkan) using
  translated vertex and fragment shaders compiled by DXC. Textures read as white until texture
  support lands in `BaiserRSXRenderer`.

## What It Does

- **Native PPU and SPU execution:** lifts the game's Cell PPU executable and embedded SPU/SPURS
  workloads to C/C++ via `ps3recomp`.
- **Hardware GPU rendering:** routes the raw RSX FIFO command stream into `BaiserRSXRenderer` via
  `rsx_raw_hooks`.
- **Title HLE layer:** fills in missing firmware imports (`cellFont`/`cellFontFT`, `cellFsStRead*`,
  `cellL10n`, `cellKbRead`, and dialog/score/trophy stubs) and fixes `cellFont` PPC64 ABI
  mismatches without modifying `ps3recomp`.

## Building from Source

### Prerequisites

- Windows x64 with Visual Studio Build Tools, LLVM (`clang-cl`), CMake 3.20+, Ninja, Git, and
  Python 3.10+.
- A separate checkout of [BaiserRSXRenderer](https://github.com/vVKamiVv/BaiserRSXRenderer).
- `dxcompiler.dll` from Microsoft's
  [DirectX Shader Compiler `v1.10.2611`](https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.10.2611)
  (`bin/x64/dxcompiler.dll`).
- Files from your own `BLUS30701` disc dump: the `PS3_GAME` folder and a decrypted `EBOOT.elf`.

### Steps

1. Clone `ps3recomp` at the pinned commit in [sdk-pins.json](sdk-pins.json) and apply
   `BaiserRSXRenderer`'s patches:

   ```sh
   git clone https://github.com/sp00nznet/ps3recomp.git third_party/ps3recomp
   git -C third_party/ps3recomp checkout --detach e85647a33ce5f9391788f0e3f52ab395a7fe6a89
   git -C third_party/ps3recomp apply <BaiserRSXRenderer>/patches/ps3recomp/0001-raw-hooks.patch
   git -C third_party/ps3recomp apply <BaiserRSXRenderer>/patches/ps3recomp/0002-select-baiser.patch
   ```

2. Place the extracted `PS3_GAME` directory under `game/` and the decrypted `EBOOT.elf` at
   `work/EBOOT.elf`.

3. Lift the PPU executable and SPU workloads:

   ```sh
   python third_party/ps3recomp/tools/ppu_loader.py work/EBOOT.elf -o work/loader
   python third_party/ps3recomp/tools/find_functions.py work/EBOOT.elf --json -o work/EBOOT.find_functions.json
   python third_party/ps3recomp/tools/ppu_lifter.py work/EBOOT.elf \
       --functions work/EBOOT.find_functions.json \
       --hle-stubs work/loader/EBOOT.imports.json \
       --chunks 24 --output work/recompiled
   ```

   Extract the embedded SPU ELF (`tools/extract_spu_images.py`), wrap the 2,432-byte SPURS policy
   module at guest address `0x0051BA80` (`tools/wrap_spu_elf.py --base 0xA00 --entry 0xA00`), and
   generate the SPU workload registry (`tools/build_spu_workloads.py --images work/spu_images
   --lifted work/spu_lifted --out work/spu_lifted/spu_workloads.c --constructor`).

4. Configure and build from a Visual Studio x64 Developer Command Prompt:

   ```sh
   cmake -S . -B build -G Ninja \
       -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl \
       -DCMAKE_BUILD_TYPE=Release \
       -DPS3RECOMP_RSX_BAISER=ON \
       -DPS3RECOMP_BAISER_DIR=<path-to-BaiserRSXRenderer> \
       -DBRR_DXC_DLL=<path-to-dxcompiler.dll>
   cmake --build build -j 6
   ```

5. Run with `PS3RECOMP_VM_WRITE_WATCH=1` enabled:

   ```sh
   set PS3RECOMP_VM_WRITE_WATCH=1
   build\HyperdimensionNeptunia.exe work\EBOOT.elf game
   ```

   For headless testing, set `BRR_HEADLESS=1` and `NEP_MAX_SECONDS=<seconds>`.

<details>
<summary>Repository layout</summary>

| Path | Contents |
|---|---|
| `CMakeLists.txt` | Build configuration linking `ps3recomp`, `BaiserRSXRenderer`, and local lifted sources |
| `src/main.cpp` | Runner entry point, guest VM setup, VFS root selection, frame clock, and watchdog |
| `src/stubs.cpp` | HLE registration entry point and keyboard, GCM, save data, trophy, score, and dialog handlers |
| `src/hle_font.cpp` | `cellFont` / `cellFontFT` handlers and PPC64 ABI overrides |
| `src/hle_fs_stream.cpp` | `cellFsStRead*` streaming read handlers |
| `src/hle_l10n.cpp` | Shift-JIS, EUC-KR, UCS-2, and UTF-8 string conversion handlers |
| `src/hle_common.h` | Shared PPC64 context and big-endian guest memory helpers |
| `src/port_extension.*` | Optional build-extension hook registry (`PORT_EXTENSIONS`) |
| `cmake/PortExtensions.cmake` | CMake hook for out-of-tree build extensions |
| `config.toml` | Reference metadata and module configuration for `BLUS30701` |
| `sdk-pins.json` | Pinned upstream `ps3recomp` revision |

</details>

## Credits and Licence

- Built on [ps3recomp](https://github.com/sp00nznet/ps3recomp) (MIT) and
  [BaiserRSXRenderer](https://github.com/vVKamiVv/BaiserRSXRenderer) (MPL-2.0). See
  [CREDITS.md](CREDITS.md) for full notices.
- Released under the [MIT License](LICENSE). See [CHANGELOG.md](CHANGELOG.md) for changes.

Not affiliated with Idea Factory, Compile Heart, NIS America, or Sony Interactive Entertainment.
