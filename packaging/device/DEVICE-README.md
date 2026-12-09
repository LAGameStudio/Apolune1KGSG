# Apolune 1K GSG for GameStation Go

Apolune 1K GSG is a procedural evolutionary shoot-em-up. You start as a slow, fragile spore with one blaster, and every kill feeds your hull. Each echelon you climb brings speed, hull, energy and a new gun, while alien swarms evolve alongside you.

This package runs natively on a GameStation Go. It has not yet run on real hardware, so it ships with a test checklist.

## Requirements

- GameStation Go with community custom firmware and its SD card package. Stock firmware cannot launch native code. AGSGE, the engine underneath, was tested on community firmware 1.2.
- Firmware guide: https://sites.google.com/view/agsg-community-firmware/firmware (it needs My Arcade firmware 1.20 first).
- For SSH installs: your Go on Wi-Fi with SSH enabled in the custom firmware, and its IP address.

Patching firmware can brick a device, and no recovery method is confirmed for GameStation Go. If your Go runs stock firmware, do not flash it just to test this game unless you accept that risk.

## Contents

| File | Purpose |
|---|---|
| `Install.bat`, `install-windows.ps1` | Installer for Windows 10 and 11 |
| `install-linux.sh` | Installer for Linux |
| `apolune1k_gsg/` | Game folder that goes on the card |
| `apolune1k_gsg/gsgrun` | AGSGE runner (ARMv7 hard-float, needs glibc 2.7 or newer; firmware has 2.24) |
| `apolune1k_gsg/apolune1k_gsg.so` | Game |
| `apolune1k_gsg/run-apolune1k_gsg.sh` | Launcher |
| `apolune1k_gsg/gsg-leds.txt` | SmartGlow light mapping, empty until probed |
| `apolune1k_gsg/licenses/` | AGSGE license (MIT) |
| `TESTER-REPORT.txt` | Test checklist to fill in |

## Install

Pick one of three ways. Each puts game folder at `/sdcard/bin/apolune1k_gsg/` on your Go, replaces only its own files and keeps an earlier install's settings and scores.

### 1. Installer (recommended)

**Windows:** double-click `Install.bat` and choose:

- **SD card:** power off your Go, put its microSD card in your PC and pick it from the list. Installer checks for firmware's `bin` or `Games` folder at card root, warns if neither is there, and asks before replacing an existing install. Eject card safely afterwards.
- **SSH:** type your Go's IP address. With no key file, `ssh` asks for password (up to three times; installer never sees or stores it). Installer copies folder, marks `gsgrun` and launcher executable, and with `-Check` reports glibc, SDL2 and key mode.

Same options as flags, from PowerShell in this folder:

```
.\install-windows.ps1 -Method SD -Card E:\
.\install-windows.ps1 -Method SSH -HostName 192.168.1.50 -Check
.\install-windows.ps1 -Method SSH -HostName 192.168.1.50 -KeyFile $HOME\.ssh\id_ed25519
```

Add `-DryRun` to see every step without changing anything, or `-Yes` to replace an existing install without a prompt. SSH uses OpenSSH Client built into Windows 10 and 11 (Settings, System, Optional features).

**Linux:** from a terminal in this folder:

```
sh install-linux.sh                                  # menu
sh install-linux.sh --sd /media/$USER/CARD           # or --sd alone to pick a mounted card
sh install-linux.sh --ssh 192.168.1.50 --check
sh install-linux.sh --ssh 192.168.1.50 --key ~/.ssh/id_ed25519
```

`--dry-run`, `--yes` and `--force` match Windows flags. Every failure ends with an `ERROR:` line and a non-zero exit code.

### 2. SD card by hand

1. Power off your Go and put its microSD card in your computer. Firmware's SD card package gives it a `bin` folder at its root.
2. Copy `apolune1k_gsg` folder into `bin`, so card holds `bin/apolune1k_gsg/run-apolune1k_gsg.sh`.
3. Put card back and start your Go.
4. FAT cards drop Linux's executable flag. If game does not start, run once over SSH:
   `chmod +x /sdcard/bin/apolune1k_gsg/gsgrun /sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh`

### 3. SSH by hand

From any computer with OpenSSH, replacing the address with your Go's:

```
scp -r apolune1k_gsg root@192.168.1.50:/sdcard/bin/
ssh root@192.168.1.50 chmod +x /sdcard/bin/apolune1k_gsg/gsgrun /sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh
```

If your firmware accepts your own SSH key, add `-i` and its path to both commands; otherwise each asks for password. On some builds card is mounted at `/mnt/sdcard` instead of `/sdcard`.

## Start and exit

- Over SSH: `/sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh`
- From your firmware's launcher: add `run-apolune1k_gsg.sh` as a native app, following your firmware's guide for adding ports.

Hold Home for one second to exit. Settings and leaderboard save to a `data` folder beside the game.

### Firmware key mode

Firmware key mode decides which codes the Go's built-in controls send. Launcher switches it to **mode 12** while the game runs and restores your previous mode when it exits, including after a crash.

Mode 12 sends spinner and keypad together, which this game needs for spinner aim and keypad gun slots at once; a tester confirmed it on a Go running community package 2.9.0. Mode 25 sends the spinner but leaves the keypad silent. To use another mode for one run, put it in front of the launcher:

```
GSG_KEY_MODE=25 /sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh     # known spinner mode
GSG_KEY_MODE=keep /sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh   # leave mode as it is
```

If spinner sends nothing in a mode, game stays fully playable: D-pad turns your ship, and spinner aim takes over again whenever it moves.

## Controls

| Control | In game |
|---|---|
| Spinner | Turns your ship's aim; one knob turn turns your ship exactly once, endless in both directions. D-pad turns too |
| D-pad | Left and right turn, up thrusts, down brakes |
| Trackball | Strafes sideways; Settings can slow it or turn it off |
| A or R1 | Fires primary gun |
| B or L1 | Fires secondary gun |
| X or Y | Holds shield up |
| R2 and L2 | Cycle primary and secondary guns |
| Keypad 0 to 9 | Each key holds a gun; hold to fire |
| Keypad `*` | `*` then a key loads that slot with a random gun |
| Keypad `#` | `#`, a key, then a code 01 to 45 loads a chosen gun |
| `*` and `#` together | Restores your ten best guns |
| Select | Picks a special |
| Start | Fires shown special; starts a run on title |
| Coin | Pauses play |
| Home tap | Opens Settings and controls guide. HIT FLASH there turns off the light wave on each hit |
| Home hold (1 s) | Exits to launcher |

First screen plays credits; Start, Select, Home or Coin moves on to title.

**Practice runs:** on title screen, type an echelon on keypad (for example 2 then 0) and press Start to begin at that echelon.

## Coin button

Coin's key code is unconfirmed on hardware. If Coin does nothing:

1. Run a probe (see Testing) and press Coin while it prints events.
2. Note the number after `KEY code=` printed for that press.
3. Add `export GSG_COIN_CODE=<code>` near the top of `run-apolune1k_gsg.sh`, below the first comment.

## Testing

Before you start, confirm custom firmware is already installed. Then:

1. Install with any method above (installer's SSH method with `-Check` or `--check` also reports glibc, SDL2 and key mode).
2. Over SSH, run a probe and save its output to SD card:
   `/sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh --probe 30 > /sdcard/bin/apolune1k_gsg/probe.txt 2>&1`
   It lists input devices, lights each LED for 0.7 s while printing its name, then prints input events for 30 s. During those 30 s, press every button, keypad key, Coin and Home, turn the spinner and roll the trackball. Write down which control glows for each LED name.
3. Start the game and play: one run from echelon 1, then a practice run from echelon 20 for heavy fights.
4. Game runs in key mode 12. In one run, check spinner aim and keypad gun slots both work. If either is dead, run once with `GSG_KEY_MODE=25` in front and note which controls work there.
5. If you can, also run AGSGE's Input Lab Key Modes page (press L1 on page 6). It tests modes 12, 18, 21 and 25 in about 35 seconds and writes `inputlab-report.txt`; send that file too. Input Lab is built from https://github.com/LAGameStudio/AGSGE with `tools/build-device.sh out examples/inputlab/inputlab.c`.
6. Fill in `TESTER-REPORT.txt` and send it back with `probe.txt`.

Launch errors print over SSH; for a launcher start, capture them with
`/sdcard/bin/apolune1k_gsg/run-apolune1k_gsg.sh > /sdcard/bin/apolune1k_gsg/run.txt 2>&1`.

| Symptom | Likely cause |
|---|---|
| `Permission denied` | Executable flag lost on FAT card; run the `chmod +x` line above |
| `libSDL2-2.0.so.0: cannot open shared object` | Firmware keeps SDL elsewhere; add its folder to `LD_LIBRARY_PATH` in launcher |
| Black screen, input works | Another process holds display; quit launcher, or start over SSH after stopping it |
| No spinner response | Mode 12 may not send it; try `GSG_KEY_MODE=25`. Also check probe output for `agpio-keys` and `rel0` |
| No trackball response | Check probe output for `XC Track Ball`, and that TRACKBALL is ON in Settings |
| No keypad response | Firmware key mode; see Firmware key mode and Testing step 4 |

## Credits and support

Made by Lost Astronaut Studios: https://lostastronaut.com

Like it? Tip me on Ko-fi: https://ko-fi.com/lagames

Source: https://github.com/LAGameStudio/Apolune1KGSG (AGPL v3). Runs on AGSGE (MIT License); license text is in `apolune1k_gsg/licenses`.
