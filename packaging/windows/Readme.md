# Apolune 1K GSG

Apolune 1K GSG is a procedural evolutionary shoot-em-up for the GameStation Go. You start as a slow, fragile spore with one blaster, and every kill feeds your hull. At fixed milestones your ship climbs an echelon, of which there are a hundred, and gains speed, hull, energy and a new gun. Alien swarms evolve alongside you, so each locale brings harder hulls and new fire patterns.

This build runs in AGSGE's GameStation Go simulator on a Windows PC.

![Intro screen](screenshots/intro.png)

## System requirements

- Windows 10 or Windows 11, 64-bit
- Keyboard and mouse; a gamepad also works

Everything the game needs is in this folder, including the Visual C++ runtime, so nothing else has to be installed.

## Install and run

1. Unzip the archive anywhere, for example to your desktop.
2. Double-click `Play.bat`.

The simulator opens on the intro screen. Press Start (Enter) or Coin (C) to reach the title, then Start again to begin a run. To uninstall, delete the folder.

## Controls

The simulator draws a GameStation Go on screen, and you can also click or hold any control on it.

| GameStation Go | Keyboard and mouse | In the game |
|---|---|---|
| Paddle (spinner) | Mouse wheel, or `,` and `.` | Turns your ship's aim, endlessly, 81 notches per full turn; starts pointing up |
| D-pad | Arrow keys | Left and right turn, up thrusts, down brakes |
| Trackball | Middle-click to capture the mouse (Esc releases), then move it | Strafes your ship sideways (Settings can slow it or turn it off) |
| A or R1 | `X` or `E` | Fires your primary gun |
| B or L1 | `Z` or `W` | Fires your secondary gun |
| X or Y | `S` or `A` | Holds up your shield |
| R2 and L2 | `R` and `Q` | Cycle your primary and secondary guns |
| Keypad 0 to 9 | Number row or numpad | Each key holds a gun; hold it to fire |
| Keypad `*` | `[` or numpad `*` | `*` then a key loads that slot with a random gun |
| Keypad `#` | `]` or numpad `/` | `#`, a key, then a code from 01 to 45 loads a chosen gun |
| `**` or `##` | as above | Aborts a keypad sequence |
| `*` and `#` together | as above | Restores your ten best guns |
| Select | Right Shift | Picks a special |
| Start | Enter | Fires the special shown; starts a run on the title |
| Coin | `C` | Pauses play |
| Home | `H` | Opens Settings and the controls guide |

Volume is on `-` and `=`, and F11 toggles fullscreen.

## How to play

Kill aliens to fill your echelon bar. Each full bar is a rung: your ship climbs an echelon, the field jumps through hyperspace to a new locale, and a stronger swarm arrives. Every three echelons your hull becomes a new generation. If a large hull is destroyed, the smaller hull inside it survives, so a lost ship costs you a generation instead of the run.

Your shield blocks part of each hit and spends energy on what it blocks. Drops refill hull, energy and overshield, and heavy hulls can drop coins and specials.

Specials are held in reserve: chain lightning, boarding spike, Giant Homer and fatman. Select steps through those you carry, and Start fires the one shown under your bars. Crates drift in from echelon 5, and shooting one spills drops toward your ship.

A star merchant stops after rungs 5, 10, 15 and 20, then every ten rungs to 90. Pick a ware with the D-pad, paddle or a keypad digit, hold A for 3 seconds to buy it, and press B to send the merchant on. Coins buy guns, a battering ram, a hull drill, overshield, a fatman and friendly UFOs.

Watch for mines laid by miner aliens and, from echelon 13, pirates that steal drops.

**Practice runs:** on the title screen, type an echelon on the keypad (for example 1 then 5) and press Start to begin at that echelon. Practice runs do not enter the leaderboard.

## Settings and scores

Home opens Settings, where you can set music and effects volume, paddle aim, trackball on or off, strafe speed, screen shake and hit flash (a wave of blinking lights crosses the device from the side you were hit), and read the controls guide. Settings and the top-ten leaderboard are saved in the `gsg-data` folder next to `Play.bat`; delete that folder to reset both.

## Credits and support

Made by Lost Astronaut Studios: https://lostastronaut.com

Like it? Tip me on Ko-fi: https://ko-fi.com/lagames

Apolune 1K GSG runs in the AGSGE GameStation Go simulator (MIT License), which uses SDL2 (zlib License). Their license texts are in the `licenses` folder.

![Gameplay](screenshots/gameplay.png)
