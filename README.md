# SCI-PS3

![SCI-PS3 collage](sci-ps3-collage.png)

Dedicated standalone emulator for **Special Criminal Investigation** (Taito Z, 1989) built natively for **PlayStation 3** (`PSL1GHT` + `RSX` + `Cell PPU`).

- **Title ID:** `SCI000001`
- **Content ID:** `UP0001-SCI000001_00-0000000000000001`
- **Performance:** Locked **59.8–60.0 FPS** across **480i/480p (4:3 CRT)**, **720p**, and **1080p** on real PS3 hardware (including fullscreen `16:9 WIDE` + Lite CRT beam shaders)

> **Note:** This repository does **not** include any copyrighted arcade ROMs. Provide your own legally obtained `sci.zip` set.

## Features

- Dual **M68000** (`FAME` core, 12 MHz) + **Z80** (`CZ80` core, 4 MHz)
- **YM2610** FM + ADPCM-A/B + **SSG** (`MAME 0.135` derived) with exact 4-channel `taito_z` stereo pan matrix and +10.9 dB soft-knee audio normalization
- **TC0100SCN** (BG/FG + dynamic 2bpp TX), **TC0150ROD** (dual road layers), **TC0140SYT**, **TC0220IOC**, and zoomed 16x8 sprite renderer (`pdrawgfx` occlusion)
- Hardware-scaled RSX presentation on PS3 (`rsxSetTransferScaleSurface` + resolution-independent **Lite CRT beam** `fp40` shaders) with full support for **480i/480p (real 4:3 CRT)**, **720p**, and **1080p** (`Z24S8` 64-byte aligned pitch)
- **True 16:9 Widescreen (`426x240` wider POV):** non-stretched expansion of `TC0100SCN` (BG/FG/TX), `TC0150ROD` dual road layers, and roadside sprites (`+53 px` left/right, `HUD` stays in the 4:3 safe area), toggleable live with automatic buffer clear *(letterboxed automatically on real 4:3 CRTs)*
- **5 Video Filters** (`L3` or Quick Menu): `NEAREST`, `BILINEAR`, `SCANLINE`, `CRT-FLAT`, `CRT-CURVE`
- **Quick Menu (`Select + Start`):**
  1. `LOAD STATE` (5 slots)
  2. `SAVE STATE` (5 slots, pointer-free full live `YM2610` snapshot, bit-exact audio/video/CPU, compatible across `4:3` & `16:9 WIDE`)
  3. `VIDEO FILTER` (live preview)
  4. `ASPECT RATIO` (`4:3` / `16:9 WIDE` true widescreen, live preview)
  5. `DIP SWITCHES` (persistent `dipsw.bin`, including `SERVICE MODE`, difficulty, timer, turbos, steering radius, siren volume)
  6. `RESTART GAME`
  7. `EXIT GAME`
- Toggleable in-game debug overlay (`R3`: `OFF -> PERF -> LOG`) and persistent runtime log (`/dev_hdd0/game/SCI000001/USRDIR/sci_runtime.log`)

## Screenshots

![SCI-PS3 true 16:9 widescreen](sci-ps3-wide-collage.png)

*True 16:9 Widescreen mode (426×240 wider POV) — stages 1–5 and briefing screen.*

## Controls (DualShock 3)

| Button | Action |
|---|---|
| Left Analog X / D-Pad Left–Right | Steering |
| `Cross (X)` | Accelerate (`ACCEL`) |
| `Square` | Brake (`BRAKE`) |
| `Circle (O)` | Turbo (`TURBO`) |
| `R1` | Fire (`FIRE`) |
| `L2` / `R2` | Toggle Gear (`LOW` ↔ `HIGH`) |
| `Select` / `Start` | Coin 1 / Start 1 |
| `Select + Start` | Quick Menu |
| `L3` | Cycle Video Filter |
| `R3` | Cycle Debug Overlay |
| `PS` | Exit to XMB |

## ROM Placement

Copy `sci.zip` (World set 1, loaded by CRC32) to any of:
- `/dev_hdd0/game/SCI000001/USRDIR/sci.zip`
- `/dev_hdd0/ROMS/sci.zip`
- `/dev_usb000/sci.zip`
- `/dev_usb001/sci.zip`

## Building (Docker `ps3dev` / `PSL1GHT`)

```powershell
docker run --rm -v "C:/Documents/SCI-PS3:/build" ghcr.io/fendimaharsi0-sketch/another_pcsx_rearmed_for_ps3:latest bash -c "cd /build && bash build_ps3.sh"
```

Outputs:
- `build/ps3/pkg/USRDIR/EBOOT.BIN`
- `build/ps3/sci-ps3.pkg`

## License & Third-Party Notices

Original `SCI-PS3` code (core integration, loader, video pipeline, overlay, and PS3 frontend) is licensed under the **GNU General Public License v2.0** — see [LICENSE](LICENSE).

Third-party components retain their respective authors' notices:
- **FAME** M68000 core (`src/cpu/fame/`): © Oscar Orallo Pelaez (PicoDrive fork)
- **CZ80** Z80 core (`src/cpu/cz80/`): © Stéphane Dallongeville (modified by NJ)
- **FM / YM2610 / Delta-T** (`src/sound/fm.*`, `src/sound/ymdeltat.*`): © Tatsuyuki Satoh, Jarek Burczynski, Hiromitsu Shioya (MAME 0.135)
- **TC0140SYT** (`src/sound/taitosnd.*`): derived from MAME 0.135
- **Lite CRT beam shaders** (`shaders/post.vcg`, `shaders/post.fcg`, `shaders/fpcheck.py`): adapted from `another_pcsx_rearmed_for_ps3` (GPLv2)

Arcade ROMs are not distributed with this repository. *Special Criminal Investigation* is a trademark/copyright of Taito Corporation.
