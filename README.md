# B2recomp — Android Port (`arm64-v8a`)

*Upstream project by [K0NL](https://github.com/K0NL) · Android port by [cash-to-burn](https://github.com/cash-to-burn)*

**B2recomp** (short for *Bayonetta 2 Recompiled*) is an unofficial static recompilation of *Bayonetta 2* (Nintendo
Switch). This branch is the **Android (`arm64-v8a`) port fork** of K0NL's B2recomp: it translates the Switch version's
AArch64 program code to C **on your own PC**, from **your own** legally dumped copy of the game, and compiles it into a
native Android APK with a re-implemented system layer (threads, file system, audio, touch/gamepad input, and the NVN
graphics API on Vulkan).

It is not an emulator (no CPU interpreter, no JIT) and it is **not a way to get the game**.

> **This repository contains no game code, no game assets, no Nintendo SDK code, no firmware, no system fonts and no
> encryption keys, and it does not tell you where to get any of them.** It cannot do anything without a copy of the
> game you dumped yourself from a console and a game you own. Everything derived from the game (the translated code,
> the compiled `libgame.so` / `B2recomp.apk`, `game.dll`, icons, shaders, textures) is generated on your PC from your
> dump and must stay there. Please do not share it, and do not open issues asking for it.

## The game is never downloaded (no prebuilt APK)

There is **no prebuilt `B2recomp.apk`**, no `libgame.so`, no `game.dll`, no `game_native.exe`, and **no prebuilt
Android builder package** on the Releases page — and there never will be. Because the game's code is statically
recompiled directly into `libgame.so` inside the APK, you **must compile `B2recomp.apk` yourself on a Linux PC** from
this source tree using **your own extracted Bayonetta 2 v1.2 (update v131072) dump** (plain ExeFS and RomFS files;
encrypted `.nsp`/`.xci`/`.nca` packages are refused).

**See [BUILDING.md — Building for Android (`arm64-v8a`)](BUILDING.md#building-for-android-arm64-v8a) for the complete
prerequisites, dependency setup, build commands, and tuning reference.**

## Android port (`arm64-v8a`)

Targets **Android 10+ (API 29+)** on **64-bit ARM (`arm64-v8a`)** devices with **Vulkan 1.1+**.

### Supported devices & status

| Device / GPU | Status |
|---|---|
| **ARM Mali (Vulkan 1.1)** | Playable (tested on mid-range Mali hardware): ~28–45 fps gameplay at `1.00x` (720p) / up to ~57 fps at `0.50x` (360p); 26–30 fps sustained in heavy cutscenes at `0.50x` with exact A/V lip-sync (`0` shader holds once cached) |
| **Snapdragon (Adreno + Mesa Turnip)** | **Supported** (community testing welcome): stock Qualcomm Vulkan drivers and custom Mesa Turnip `.zip` / `.adpkg` / `.so` drivers via bundled `libadrenotools` (native BC1–BC7 + Vulkan 1.3 paths on Turnip) |

Expect bugs on untested devices and later chapters.

### Features
- **Pre-launch configuration menu**: choose resolution scale (`0.50x`–`1.00x`+), present mode (`fifo` / `mailbox` /
  `immediate`), aspect ratio, async shader skip, FPS overlay, and custom Vulkan GPU driver packages.
- **Controls**: on-screen touch controls that automatically hide whenever a physical Bluetooth or USB gamepad is
  connected.
- **Custom Vulkan drivers (Mesa Turnip)**: import `.zip` / `.adpkg` / `.so` drivers on Snapdragon devices via bundled
  [`libadrenotools`](https://github.com/bylaws/libadrenotools) (with automatic fallback to the system driver if
  initialization fails).
- **Mobile GPU & A/V sync optimizations**:
  - Balanced safe `mediump` (`fp16`) fragment shader pass (`SSBU_VK_FS_MEDP=4`) and straight-line `highp` vertex shader
    SSA/algebraic optimization (`SSBU_VK_VS_OPT=1`).
  - Hardware BC1/BC3 → ASTC 4×4 texture transcoding (`SSBU_VK_BC2ASTC=1`) on GPUs without native BCn compression (and
    native BC1–BC7 when exposed, e.g. Mesa Turnip).
  - Dedicated present queue (when the GPU exposes ≥ 2 queues), mid-frame pass-boundary GPU kickstart
    (`SSBU_VK_SPLIT=250`), TBDR `LOAD_OP`/`STORE_OP` pass lookahead, zero-drain circular stream ring, and real-time
    cutscene A/V clock synchronization (`RECOMPS_CINE_SYNC=1`).

### Quick build steps (Linux host)

> **Full guide:** See **[BUILDING.md — Building for Android (`arm64-v8a`)](BUILDING.md#building-for-android-arm64-v8a)**
> for all required Linux host prerequisites (`android-ndk`, `android-sdk`, `SDL3-src`, `glslang-src`, `Vulkan-Headers`,
> and optional `libadrenotools-src`), detailed step-by-step build and install instructions, and the complete Android
> tuning & kill-switch environment variable table (`SSBU_VK_FS_MEDP`, `SSBU_VK_VS_OPT`, `SSBU_VK_SPLIT`,
> `SSBU_VK_BC2ASTC`, `SSBU_VK_GPL`, `RECOMPS_CINE_SYNC`, etc.).

```sh
# 1. Prepare your Bayonetta 2 v1.2 (v131072) dump and lift to C (see BUILDING.md)
# 2. Build Android runtime dependencies (libSDL3.so, libssbu_glslang.so) once:
sh scripts/package/android_deps.sh

# 3. Compile lifted game objects for arm64-v8a:
TOOLCHAIN=android python3 scripts/compile_main.py

# 4. Link libgame.so + libmain.so (and libadrenotools if deps/libadrenotools-src is present):
python3 scripts/build_runtime_android.py

# 5. Package, sign, and install build-android/B2recomp.apk:
python3 scripts/build_apk.py
adb install -r build-android/B2recomp.apk
```

### On-device folder layout (`/sdcard/B2recomp/`)

After installing `B2recomp.apk`, copy your own converted files onto the device and grant "All files access" when
prompted on Android 11+:

```
/sdcard/B2recomp/exefs/main.elf          converted from your own Bayonetta 2 v1.2 dump
/sdcard/B2recomp/exefs/sdk.elf           converted from your own Bayonetta 2 v1.2 dump
/sdcard/B2recomp/romfs/                  your extracted Bayonetta 2 v1.2 RomFS
/sdcard/B2recomp/drivers/                optional: custom Turnip .zip / .adpkg / .so drivers
/sdcard/B2recomp/userdata/               saves (created automatically)
/sdcard/B2recomp/build/play/stdout.txt   runtime log & performance telemetry
```

`targets/`, `build/`, `build-android/` and `cache/` (and the generated files in `runtime/gen/`) hold material made from
your copy of the game. They are ignored by git: never commit, upload or share them.

---

<details>
<summary><strong>Windows / PC upstream documentation (K0NL's desktop build & launcher)</strong></summary>

## Status (Windows / PC)

Measured on the upstream developer's PC (Windows 11, 16 threads, a Vulkan 1.3 GPU):

| What | Result |
|---|---|
| Title screen, attract sequence, new game | runs |
| Prologue (cutscenes, chapter card, first fights) | played through: 900 s, no crash, every system call the game makes handled |
| Chapter 1 with a controller (DualSense, Xbox, Switch Pro and other SDL3 pads) | played by hand past the first part |
| Standard test run (`scripts/bench.py`: tutorial and the first fight, scripted) | 59.5 fps at 60 and 119 fps at 120 (the display rate), 0 faults |
| Frame rate 120 (beta) | the test fight at 119 fps on a 238 Hz monitor, each frame shown for two refreshes; combos, hit-stop, Witch Time, slow motions and stick-motion moves (back-forward, double tap) keep their 60 fps timing |
| HDR (Windows HDR on) | the picture goes out as HDR10, as bright as Windows' *SDR content brightness*, at no measurable cost (tested on an NVIDIA card) |
| PlayStation / Xbox button pictures (with the prompt mod) | with Face buttons by printed letter they follow the printed letters, the action prompts in play included (tested with a DualSense) |
| Later chapters | being played and tested |
| Other PCs and GPUs | run by players on AMD Radeon cards (RX 560 to RX 9070 XT), on Windows 10 and on handheld PCs; fixes for their reports are in v0.2.1 to v0.2.6 and v0.3.4 |

Expect bugs. Builds are compared with a scripted test run (`python scripts/bench.py`, see [BUILDING.md](BUILDING.md)).

## What you need (Windows / Linux)

- **Your own extracted copy of Bayonetta 2, version 1.2 (update v131072) applied** (the ExeFS and RomFS as plain files; see
  [BUILDING.md](BUILDING.md#what-you-extract-from-your-own-console)). The build checks that it is exactly that version
  and explains a mismatch. Encrypted packages (`.nsp`, `.xci`, `.nca`, ...) are refused: this project decrypts nothing
  and reads no keys.
- Windows 10/11 x64 and a GPU with a Vulkan 1.3 driver (or Linux).
- **AMD Radeon RX 400 / 500 cards (Polaris):** AMD's Windows driver for these cards lacks Vulkan features that
  B2recomp's renderer normally uses (dynamic vertex input and pipeline libraries), and it offers no mailbox vsync.
  B2recomp works around that on Windows: the game runs (confirmed on an RX 560), but its first runs build more shaders
  while you play, so expect short hitches until they are cached, and vsync waits for the screen (FIFO). This is the
  driver, not your card: on **Linux** the Mesa driver (RADV) has all of these features, so the same card runs the full
  renderer there. If you have Linux on that PC, the Linux version is the better choice for these cards. (Their speed
  in fights is often set by the processor these PCs have: a 4-core CPU from around 2013 gives a steady 30 fps there.)
- From source: Python 3.10+ and the free tools listed in [BUILDING.md](BUILDING.md#what-you-need-on-your-pc).

## Getting started on Windows (upstream)

**1. Have your dump ready.** One folder that holds `exefs\` and `romfs\`, extracted from your own copy of the game
with update 1.2 applied (plain files, not an `.nsp` or `.xci`). Put it where it can stay: the game reads `romfs\`
from there every time it runs. Optional: `sysdata\fonts\` with your console's system font
([BUILDING.md](BUILDING.md#system-fonts)); without it a font of your PC stands in.

**2. Build from source (or use the upstream Windows builder).**

```
git clone <URL of the B2recomp repository>
cd B2recomp
python scripts/setup.py --dump <your dump folder>
```

It is one command with resumable steps; about **5 minutes** on a 16-thread PC and 0.8 GB in `build/`. Then start
`build\launcher.exe` (`scripts\play.ps1` starts the game from a console). Details, options, measured times and
troubleshooting: [BUILDING.md](BUILDING.md).

**3. Launcher settings.**

| Setting | What to choose |
|---|---|
| Window mode | **Borderless window** or **Fullscreen** to fill the screen; Windowed with a size you like |
| Resolution scale | **1.5** for a 1080p screen, **2.0** for 1440p, **3.0** for 4K (strong graphics cards only) |
| Aspect ratio | **Keep 16:9** (black bars on an ultrawide screen) or **Stretch** |
| HDR | **Auto**: with Windows HDR on, the game is shown in HDR10, as bright as Windows' *SDR content brightness* (Settings > System > Display > HDR); with HDR off nothing changes. **Off** keeps the old look |
| Frame rate (beta) | **60** is the game as made. Up to **120** for a high-refresh screen: timers, combos and slow motions keep their 60 fps timing, and on Windows a 120 Hz or 240 Hz screen shows every frame evenly. Still a beta: some effects and menus may run faster |
| Preset | **Low** only for a weak or laptop graphics chip |
| Vertical sync, Input latency | leave them as they are |

**4. Controls (PC).**
- **Controller** (DualSense, DualShock, Xbox, Switch Pro and most others): connect it before you press Play. "Face
  buttons" decides whether A is the right button (as on a Switch) or the button printed A (on a PlayStation pad, By
  printed letter makes Cross A, Circle B, Square X and Triangle Y).
- **PlayStation or Xbox button pictures** (optional): download *Controller Prompts Replacement (DS4/XBOX)* by Timo654
  ([GameBanana 360121](https://gamebanana.com/mods/360121), the **Switch** version), unpack it and put its
  `DS4Prompts` and/or `XBOXPrompts` folder into `mods\`.
- **Keyboard and mouse**: W A S D move, mouse camera, left/right mouse punch/kick, Space jump, E / middle mouse shoot,
  left Shift dodge, left Alt lock-on, Q Umbran Climax, Esc pause, Enter / Backspace confirm / back.

**5. Mods (optional).** Put mods made for the Switch version (emulator mod folders) into `mods\`, then click
**Mods...** to switch them on or off. Texture, model and sound mods work at the next start; code mods (`.pchtxt`,
`.ips`) need **Apply (rebuild)**. Details: [BUILDING.md](BUILDING.md#code-mods-pchtxt--ips).

**Troubleshooting (PC):**
- Black window or a Vulkan error at start: update your graphics driver.
- Too dark or too bright with Windows HDR on: adjust Windows' *SDR content brightness* slider or set **HDR** to **Off**.
- The build says the version is wrong: extract again with update 1.2 (v131072) applied.
- More: [BUILDING.md, Troubleshooting](BUILDING.md#troubleshooting).

</details>

## Credits and licence

- B2recomp is made by **K0NL**: the Bayonetta 2 port of the lifter and runtime, the launcher, the build (`setup.py`,
  llvm-mingw), the test run and the tools in `scripts/`.
- **Android port** by **cash-to-burn**: `arm64-v8a` NDK build & APK packaging, Android activity / pre-launch menu /
  touch controls, `libadrenotools` custom Turnip driver loader, balanced safe `mediump` fragment & straight-line vertex
  shader optimizations, TBDR/queue/ring optimizations, and cutscene A/V synchronization.
- AI helped in reverse engineering the game, with Ghidra and the open-source project REA.
- Reverse-engineering tools, with thanks: [Ghidra](https://github.com/NationalSecurityAgency/ghidra) (NSA, Apache-2.0)
  with Adubbz's [Ghidra-Switch-Loader](https://github.com/Adubbz/Ghidra-Switch-Loader), and
  [REA](https://github.com/morluto/rea) by morluto (MIT). None of them is included in this repository.
- The lifter (`lifter/`) and the runtime (`runtime/`) started as copies of
  [ssbu-recomp](https://github.com/Denkishi/ssbu-recomp) by Denkishi (commit `3a96916`), licensed GPL-3.0-or-later;
  every change is marked `[Recomps#1]` and listed in `runtime/UPSTREAM.md` and `lifter/README.md`.
- Contributions, with thanks: **Zexyen**, write watch on Linux: the kernel tracks which pages the game wrote, so the
  textures are no longer checksummed every frame (`runtime/linux/win32_compat.c`, userfaultfd + PAGEMAP_SCAN;
  [#48](https://github.com/K0NL/B2recomp/pull/48)).
- Other open-source components and references (including `bylaws/libadrenotools` and `liblinkernsbypass`, BSD-2-Clause):
  see [NOTICE.md](NOTICE.md).
- Copyright (C) 2026 K0NL, the contributors named above for their contributions, and the ssbu-recomp authors for the
  parts taken from it. This project as a whole is licensed under the **GNU General Public License, version 3 or (at your
  option) any later version**; see [LICENSE](LICENSE). The need for your own game dump is a technical requirement, not a
  licence term.

## Legal

B2recomp is not affiliated with, endorsed, sponsored or approved by Nintendo, PlatinumGames or SEGA.
*Bayonetta*, *Nintendo Switch* and related names are trademarks of their respective owners and are used here only to
say which software this project is compatible with. No copyrighted game data, Nintendo SDK code, firmware, system
data or console keys are included or linked, and this project does not describe how to obtain them. This is a
non-commercial project: no donations, paid builds or advertising.

Rights holders with a concern can open an issue on this repository's Issues page, or use GitHub's own takedown
process.
<!-- OPEN before publishing (notes/release-audit.md section 5): lawyer-reviewed wording of this section. -->
