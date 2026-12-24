# Chase H.Q. II for 3DS

> **Version 1.0.** Chase H.Q. II (Sega Genesis, USA) running natively on New 3DS / New 2DS XL at full speed. Not an emulator: the game's 68000 code is recompiled to C and runs on a small Mega Drive runtime made for the 3DS.

![cover](images/cover.png)

## Support

Donations are very much appreciated, but never required: ☕ [ko-fi.com/mercuryuwu](https://ko-fi.com/mercuryuwu)

## Download

- [Download 1.0 from Releases](../../releases/latest) (`.cia` for FBI and `.3dsx` for the Homebrew Launcher), or [directly from this repo](downloads/ChaseHQII-3DS-v1.0.zip).

**No game is included.** You need your own Chase H.Q. II (USA) ROM, dumped from your own cartridge. Please don't ask for ROMs or post them in issues.

## Install
Your 3DS needs custom firmware (Luma3DS).
1. Install `ChaseHQII.cia` with FBI, or start `ChaseHQII.3dsx` from the Homebrew Launcher.
2. Put your Chase H.Q. II (USA) ROM (.md/.bin/.gen, any name) in `/3ds/ChaseHQII/` (or `/roms/genesis/`, `/roms/megadrive/`).

## New in 1.0
- First full release: the same build as 0.1, with a new version number.
- Touch menu on the bottom screen with State slot 1-3, Save state, Load state, Screen (Original / Wide), Sound On/Off and Reset game. States survive a power-off.

## Controls

| 3DS | Does |
|---|---|
| B | Gas |
| A / R / X | Turbo |
| Y / L | Brake |
| D-Pad / Circle Pad | Steer / gears |
| START | Start / pause |
| Touch screen | Menu: save states, screen size, sound, reset |

## Source code

The 3DS-specific code, patches and build notes are in [`source/`](source/) (see `BUILD.txt` there). No game code or data is included: the build recompiles your own ROM.

## Report a bug

Open a [bug report](../../issues/new?template=bug_report.yml) with your 3DS model, the app version and the log file `/3ds/ChaseHQII/log.txt` or a photo of the screen.

## More 3DS ports

- [Beetle Adventure Racing! (N64)](https://github.com/MercuryUwU/beetle-adventure-racing-3ds)
- [Ogre Battle 64: Person of Lordly Caliber (N64)](https://github.com/MercuryUwU/ogre-battle-64-3ds)
- [Quest 64 (N64)](https://github.com/MercuryUwU/quest-64-3ds)
- [Blast Corps (N64)](https://github.com/MercuryUwU/blast-corps-3ds)
- [Hybrid Heaven (N64)](https://github.com/MercuryUwU/hybrid-heaven-3ds)
- **Chase H.Q. II (Genesis)** ⬅ this repo
- [007 The World Is Not Enough (N64)](https://github.com/MercuryUwU/007-the-world-is-not-enough-3ds)
- [1080 Snowboarding (N64)](https://github.com/MercuryUwU/1080-snowboarding-3ds)
- [Super Robot Taisen 64 (N64)](https://github.com/MercuryUwU/super-robot-taisen-64-3ds)
- [Final Fantasy (NES)](https://github.com/MercuryUwU/final-fantasy-3ds)
- [Sonic The Hedgehog (Genesis)](https://github.com/MercuryUwU/sonic-the-hedgehog-3ds)
- [Sonic The Hedgehog 2 (Genesis)](https://github.com/MercuryUwU/sonic-the-hedgehog-2-3ds)
- [Digimon Rumble Arena (PS1)](https://github.com/MercuryUwU/digimon-rumble-arena-3ds)

## Credits and licenses

- 3DS port and testing: [MercuryUwU](https://github.com/MercuryUwU)
- Musashi 68000 core by Karl Stenerud
- [ymfm](https://github.com/aaronsgiles/ymfm) YM2612 by Aaron Giles (BSD-3)
- z80 core by Nicolas Allemand (MIT)
- OpenDSP by Cellenseres (BSD-2)
- [devkitPro](https://github.com/devkitPro), libctru and citro3d
- Icon: original artwork made for this project (no game art used)

This project is MIT (see LICENSE); third-party parts keep their own licenses.

Chase H.Q. II is a trademark of its owners. This is a free fan project, not made, approved or supported by Nintendo, Sega or the game's publishers. **No ROMs or game files are included or shared here.**
