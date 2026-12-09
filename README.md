# Apolune 1K GSG

![Apolune 1K GSG at echelon 18 in gsgsim](docs/apolune1k-gsg.png)

Single-player GameStation Go adaptation of Apolune 1K, a procedural evolutionary shoot-em-up. You start as a slow, fragile spore with one blaster. Kills feed your hull: at fixed milestones it climbs an echelon, of which there are a hundred, gaining turn rate, thrust, hull, energy, armour and a new gun, and every three echelons it becomes a new hull generation. Swarm genomes evolve alongside you, from two drifters at echelon 0 to forty mixed hulls at echelon 20.

Ships, aliens, locales, sound and music are generated in code, and cart loads no asset files. Gun, locale and progression tables, 5x7 font and star merchant's ship pixels are carried over from Apolune 1K as C data.

## Build and run

Apolune 1K GSG runs on [AGSGE](https://github.com/LAGameStudio/AGSGE), a GameStation Go game engine kept in its own repository. Clone AGSGE beside this repository, or point `AGSGE_DIR` at a checkout:

```sh
cmake -S . -B build -DAGSGE_DIR=path/to/AGSGE
cmake --build build
path/to/AGSGE/build/bin/gsgsim build/apolune1k_gsg.so
```

Pass `-DGSGSIM=path/to/gsgsim` as well and `ctest --test-dir build` runs a headless smoke test and a record/replay determinism check.

For a device, from AGSGE's folder: `tools/build-device.sh out path/to/Apolune1K-GSG/src/apolune1k_gsg.c`. `apolune1k_gsg.c` includes every other source file, so cart builds as one translation unit.

## Player packages

Device launcher runs the game in firmware key mode 12, declared by the `gsg:key-mode 12` line in `src/apolune1k_gsg.c`. Mode 12 sends spinner and keypad together, verified on a Go in AGSGE's key-mode sweep; mode 25 sends the spinner only. AGSGE's gsgsim simulates each mode (`--key-mode 12|18|21|25`, or the right-click Input Mode submenu). `GSG_KEY_MODE=25` (or `keep`) in front of the launcher overrides it for one run, and without a spinner the D-pad still turns the ship.

`packaging/make-packages.sh` builds two ZIPs from a clean, built commit: a Windows one that runs the cart in gsgsim, and a GameStation Go one cross-built through WSL with `tools/build-device.sh`. Device ZIP carries `Install.bat` / `install-windows.ps1` and `install-linux.sh`, which copy the game to a firmware SD card or over SSH, plus `DEVICE-README.md` and a tester checklist. Sources for those player files live in `packaging/`.

## Credits screen

Boot opens on a credits screen built from Apolune 1K's music-synthesis screen (`Main.gd` `_draw` 707-753, `_draw_loading_astronaut` 778). APOLUNE 1K GSG heads it in the title screen's lettering. Below, an astronaut floats on burnt-orange space over three drifting star fields, holding a red balloon on a string, with both bobbing out of step. Where the original showed SYNTHESIZING MUSIC and a row of progress dots, two centred lines read THIS FREE GAME WAS MADE BY LOST ASTRONAUT STUDIOS and, below it, LIKE IT? TIP ME ON THE WEB KO-FI.COM/LAGAMES. The title music plays behind it.

Every line decodes as it appears: each letter cycles random glyphs, dimmed, then locks into place with a white flash, left to right with a little jitter. The title settles by 1 s, the credit line by about 1.9 s and the Ko-fi line by 2.5 s, and a soft chime marks the end. Glyphs come from a hash of the tick, so replays draw identical frames. After 5 s a red INSERT COIN at double size decodes in 0.3 s, then blinks half a second on and half off.

The screen stays up until Start, Select, Home or Coin, then opens the title. That press only dismisses the credits: it does not start a run, open the leaderboard or open Settings. Headless runs of each of the four buttons all landed on the title.

![Credits screen](docs/attract.png)
![Credits screen at 4.75 s and at 6 s, with INSERT COIN](docs/attract-insert-coin.png)
![Text decoding at 0.5 s and 1.5 s, settled at 6 s](docs/attract-decode.png)

## Controls

![Controls guide in gsgsim, with face buttons and shoulders lit on a GameStation Go schematic](docs/device-guide.png)

| Action | GameStation Go control | gsgsim keyboard |
|---|---|---|
| Aim | Paddle | Mouse wheel, `,` and `.` |
| Turn | D-pad left / right | Arrow keys |
| Thrust / brake | D-pad up / down | Arrow keys |
| Strafe | Trackball | Middle-click to capture mouse |
| Jump | Double tap up (echelon 10), down (14), left or right (20) | Arrow keys |
| Fire primary gun | A (right face button) or R1 | X or E |
| Fire secondary gun | B (bottom face button) or L1 | Z or W |
| Shield (hold) | X or Y (top or left face button) | S or A |
| Next primary / secondary gun | R2 / L2 | R / Q |
| Fire a keypad slot | Keypad 0 to 9 | Number row |
| Load a random gun into a slot | `*`, then slot key | `[`, then number |
| Load a gun by code into a slot | `#`, then slot key, then code 01 to 45 | `]`, then numbers |
| Abort reprogramming | `*` or `#` again | `[` or `]` |
| Restore best ten guns | `*` and `#` together | `[` and `]` together |
| Star merchant: pick a ware | D-pad, paddle or keypad digit | Arrow keys, mouse wheel, number row |
| Star merchant: buy / leave | Hold A 3 s / B | Hold X 3 s / Z |
| Choose special | Select | Right Shift |
| Fire special | Start | Enter |
| Pause / resume | Coin (Start also resumes) | C |
| End run | Select while paused | Right Shift |
| Settings and controls guide | Home | H |

Face buttons follow their GameStation Go legends: A fires primary, B fires secondary and X or Y raises a shield. Shoulders mirror them, with R1 and L1 firing and R2 and L2 stepping guns. On device, a trackball's left click reports as A and so fires primary, unless Settings turns TRACKBALL off.

GameStation Go's spinner turns your heading one for one: a full turn of the knob turns your ship exactly once, in either direction and without end. In key mode 12 a knob turn is 81 steps, so each step is 360/81 = 4.44°; the game sums steps as whole numbers, so heading never drifts from the knob. Mode 25's steps per knob turn are unmeasured, so it uses the same scale. The D-pad turns your ship from there until the knob moves again. A USB paddle with stops instead sets heading outright: centre points up and either end points down, past a small deadband. Settings can turn paddle aim off. Trackball slides your ship in whichever direction it rolls without changing heading, so you can dodge and keep aim. Each count of roll moves it 1/16 px per STRAFE SPEED step (3 by default), at most 1.5 px a frame; positions keep fractions, so slow rolls still creep. Ten rolls of 10 counts at default speed slide it 15 px, a quarter of the original 60.

### Shield

Holding X or Y raises your full shield, which blocks its share of each hit as in Apolune 1K. It spends energy only on hits it absorbs, 1.25 per point blocked, and energy refills at 30% speed while it is up. SHD row at top left is a plain bar of the energy your shield draws on; it pulses toward white with a SHIELD readout while held, and overshield charge runs as a violet strip along its lower edge.

![SHD row with X held and an overshield](docs/hud-shield.png)

Gun lines in lower left name each button's gun followed by its keypad code, a shade dimmer, so you learn which code to dial: `A STARFALL 19`, `B ANNIHILATOR 20`. They sit above the slot strip so the longest name, `ELECTRIC RAILGUN 07`, clears it. Merchant wares show the same code after a gun's name.

![Gun lines with keypad codes, lower left](docs/hud-gun-codes.png)

### Keypad gun slots

Keys 0 to 9 hold ten guns, and holding a key puts its gun on primary fire and fires it. By default key 1 holds your best gun, key 2 the next best and so on to key 0, where "best" means latest to unlock, because guns unlock in order of echelon. With fewer than ten guns unlocked, the list repeats. Slots refill as new guns unlock, except slots you have reprogrammed.

Press `*` and then a slot key to load that slot with a random unlocked gun. Press `#`, a slot key and a two-digit code from 01 to 45 to load a chosen gun, whose code is its number in the weapon list. Codes for guns your hull has not unlocked yet are refused with an error tone, as are codes above 45. Pressing `*` or `#` during a sequence aborts it, so `**` and `##` both abort, while pressing `*` and `#` together restores your ten best guns.

A strip along the bottom of the screen shows each key with its gun's code and colour, framing the gun on primary fire in white and marking reprogrammed slots with a gold underline. A panel above the strip shows the mode, slot and digits during a sequence, followed by the outcome, and each step has its own sound.

### Settings

Home opens Settings from title, play or pause, and play stays paused until Home closes it again. Settings holds music and effects volume, paddle aim, TRACKBALL on or off, strafe speed and screen shake, and it is saved as `apolune1k_gsg_settings.txt` in the cart's data folder. Its controls guide draws a GameStation Go schematic and lights the controls each page explains. On device, gsgrun keeps a one-second hold on Home for exit, but a tap reaches the cart.

TRACKBALL OFF ignores trackball entirely: no strafe, no menu steps from rolling, and its left click no longer fires. Hosts report that click as A and flag it as a trackball click, so A is dropped only while the flag is down; a real A held during a ball click is dropped too for that moment. STRAFE SPEED greys out while TRACKBALL is off, and trackball's SmartGlow light goes dark.

![Settings with TRACKBALL off and STRAFE SPEED greyed](docs/settings-trackball.png)

On title screen, typing an echelon on keypad starts a practice run there. Practice runs are not ranked. Select opens leaderboard, and Start or Coin begins a run.

SmartGlow lights only controls a run uses. D-pad, face buttons, shoulders and keypad light up in play, Start and Select brighten while you carry a special, while paddle and trackball stay dark when Settings turns them off. Keypad pulses during reprogramming, Coin pulses while paused, face buttons pulse when hull drops under 30%, and every light flares on each echelon.

When you take a hit, a wave of light crosses the device from the side the hit came from. Direction is measured on screen, from your ship to whatever hit it, because the lights are fixed on the case whatever your heading. A hit from the left lights paddle, D-pad and trackball first; the wave reaches the face buttons and keypad a quarter second later. A source on top of your ship bursts from the centre outward. Each light stays dark until the wave arrives, then blinks slowly, lit first: on and off 10 to 12 ticks each (2.5 to 3 blinks a second), with its rate and arrival nudged per light by a hash of the hit so the lights never move in lockstep; the game's random numbers are untouched. Whole effect lasts one second, so the last light the wave reaches still blinks almost twice. It counts any damage, including what your shield soaks, from any source. A new hit restarts it from the new direction. Settings has HIT FLASH ON/OFF (default ON) for players sensitive to flashing. Blinking includes trackball's ring; on the device, AGSGE's gsgrun dims that ring to its lowest level rather than switching it off, because cutting its power would also cut the trackball. Below, gsgsim's lit device 1 to 45 ticks (1/60 s) after a hit from the left and one from the right.

![Hit flash wave in gsgsim: a hit from the left and a hit from the right, 1 to 45 ticks after](docs/hit-flash.png)

## What changed from Apolune 1K

Removed, because this cart is single-player and offline:

- Friend drop-in: second-pad tethered astronaut and its Friends Leaderboard
- Astronaut Mode: canister crew with one astronaut per pad, and its O2 Crew Leaderboard
- VCS pad server client (`PadClient.gd`) and controller remapping screens
- Online Firebase leaderboard. Local top ten stays, saved as `apolune1k_gsg_board.txt` in cart's data folder.

Adapted:

- Playfield keeps original 480×270 design resolution, doubled to 960×540 and centred on 1024×600 screen.
- Controls map onto D-pad, paddle, trackball, keypad and shoulders as above. Rumble has no GameStation Go equivalent and is gone.
- Keypad gun slots, absolute paddle aim, trackball strafe, Settings and its controls guide are new to this cart and have no Apolune 1K counterpart.
- Ported from GDScript to C under AGSGE's cart rules: all state in one host-owned block, so rewind, save states, hot reload and deterministic replay work.

## What this stage includes

- Full 100-rung ladder: milestones, stat curve, titles and score multiplier from `Echelons.gd`
- All 45 guns from `Weapons.gd`, with homing, pierce, charge, fuse, blast, beams, wedge, point defence, freeze, slow, push, pull, ricochet and damage-over-time
- Electric Railgun (code 07): 92 damage a round, double Apolune 1K's 46. Its round crosses every hull, mine and raider on its line at full strength and may discharge after each hull, at 10% on the first, 20% on the second and so on (Apolune 1K: 5% per hull). A discharge no longer ends the round: it throws a short bolt at that hull, dealing 75% of round damage (69) to the nearest alien within 15 px, then arcing up to four more hops of 82 px to the nearest untouched alien, losing 28% per hop. Your ship is never in its path. In a test of 98 rounds fired up a column of ten pinned hulls, 95 crossed all ten, with 5.2 discharges and 1,943 damage per round on average.
- Sidewinder (code 11): each volley fires two fans, one off each flank, of half your echelon (rounded up) rounds each, 11 damage apiece. Each fan centres on its flank and widens 8° per round, up to 92°. At echelon 20 a volley is 20 rounds; at echelon 90 it is 90, and a 30 s test of nonstop volleys there peaked at 267 live player shots, within a pool raised from 360 to 512. Apolune 1K fired one round off each side.

![Sidewinder at echelon 20: ten rounds fanning off each flank](docs/sidewinder.png)

![Electric Railgun discharge chaining through a cluster of aliens](docs/railgun-area.png)
- 20 swarm genomes from `Enemy.gd` with their flight patterns, 14 fire patterns including telegraphed beams, splitters and brood carriers
- Seven player hull generations, nesting rebirth into a smaller hull, overshield and directional hit marks
- Drops: every beneficial pickup in Apolune 1K (see Pickups)
- 31 locales with their palettes and parallax layers, hyperspace jump between echelons
- Synthesised effects and a nine-stem music loop that adds stems as echelons climb, with a lead phrase per locale
- Attract mode behind title screen, results panel, initials entry and local top-ten board

## Pickups

Every beneficial drop in Apolune 1K (`Pickup.gd`, `World.gd`) is in, drawn as the original draws it. A drop is pulled in from 56 px and flickers out over the last 3 of its 14 s.

| Pickup | Source | When it drops | What it gives | Score |
|---|---|---|---|---|
| Energy | `World.gd` `_maybe_drop` 4275, `_apply_drop` 4488 | 28% of kills (45% below half hull), share left after nanite and shield | 25% of energy | 5 |
| Nanite | `_maybe_drop` 4275; relief 2777 | 28% of the kill-drop share (45% below half hull); 60% from a hull that hit you, plus one per further hit | 16 hull | 8 |
| Shield charge | `_maybe_drop` 4275 | 17% of the kill-drop share | 22 overshield | 12 |
| Super nanite | `_maybe_super_nanite` 4349 | 25% per kill below 15% hull with more than 5 kills in 5 s | Full hull | 25 |
| Ward | `_maybe_ward` 4224 | 10% from heavy hulls | Full overshield | 30 |
| Gold coin | `_maybe_gold` 4210, `_pirate_kill` 4195 | 45% from heavy hulls; 1, 3 or 5 from a pirate | One coin to spend at the merchant | 100 × echelon multiplier |
| Energy relief | `_maybe_energy_wave` 4316 | From echelon 4, a kill below 25% energy: 50% to 100% as the bar empties, 1 to 5 cells | Energy, as above | 5 each |
| Chain lightning | `_maybe_lightning` 4243 | 10% from heavy hulls | A special charge | 20 |
| Giant Homer | `_maybe_homer` 4233 | 8% from heavy hulls | A special charge | 20 |
| Fatman | `_rupture_crate` 5074 | Crates from echelon 7, 40% | A special charge | 20 |
| Boarding spike | `_rupture_crate` 5078 | Crates from echelon 11, 25% | A special charge | 20 |
| Crate cargo | `_rupture_crate` 5065, midpoint 2797 | Crates from echelon 5 | 6 to 16 drops in crate paint | 25 per crate |
| Echelon vacuum | `_vacuum_pickups` 4406 | Each new echelon | Every drop on the field flies to the ship | — |

Two sources in `World.gd` are not here: easy and normal difficulty add extra nanites and coins on kills (2780-2784), but Apolune 1K defaults to hard and this cart has no difficulty setting; and the astronaut companion's shield drop (4563) belongs to Buddy, a second-player mode.

![One of each pickup: energy, nanite, shield, super nanite, ward, coin, lightning, homer, fatman, spike](docs/pickups.png)

## Locale hazards

Each locale carries one hazard kind, or none, as in `Biomes.gd`, and a hyperspace jump clears the field of them. A new run polls for the first one after 2 seconds and a jump after 2.4.

| Hazard | Locales | What it does |
|---|---|---|
| Asteroids | Asteroid Field, Debris Field, Ring System, Warp Channel, Atomic Orbit, Hyperfield, Wormhole, Derelict Graveyard | Drifting rocks in three sizes that shove ships and aliens but never wound them. They bounce off each other and stop shots from either side, and shots chip big rocks into two smaller ones and small ones into dust. A field holds 5 rocks, rising with echelon and aggression to 12. Derelict Graveyard throws salvage instead: plate, pipe, ladder, girder, hull shred and dead panels. |
| Meteors | Gas Giant Sky, Deep Caves, Hell Mouth, Magma Field, Lava Tube | Burning rocks crossing on a fixed line every 2.7 to 4.2 s, over half of them laid across your ship. Contact deals (14 + 0.8 × echelon) × 0.75 and knocks you along the line, and aliens in the lane take 1.7 times that. Their tail is the warning. |
| Comets | Planetary Nebula, Comet Swarm, Kuiper Belt, Event Horizon | A ball of ice 50 to 100 px across, crossing from the side every 8 to 12 s. It freezes aliens it passes over for 1.3 to 3.4 s and never touches your ship, so it is a chance to break a formation. Snowflakes trail it. |
| Eggs | Dust Clouds, Abyssal Ocean, Emerald Drift, Toxic Zone, Honeycomb Hive, Spaghetti Kelp | A pale clutch that ripens for 13 s, with a sound 2.5 s before it cracks, or opens after 3 shots. Out come 4 to 8 nibblers (more past echelon 25): beads that can be shot while they grow, then mouths that bite whatever is nearest, alien or ship, and bleed once hit. Each mouth killed is worth 6 points. |
| Lightning | Lightning Sea, Kaleidoscope, Purple Pulsar | A storm strike every 2.6 to 4.6 s, marked near an alien (70%) or your ship. A column and a closing ring warn for 0.55 s, then 11 + 0.7 × echelon lands, chaining through up to four more aliens like a railgun discharge. A ship inside the splash takes 75%. |

Shots stop on rocks and are spent on eggs and mouths, except railgun rounds, which cross them, and piercing rounds, which spend a point of penetration and 18% of their damage.

![Asteroid field](docs/hazard-asteroids.png)
![Meteor and its tail](docs/hazard-meteors.png)
![Comet freezing aliens](docs/hazard-comets.png)
![Egg before it hatches](docs/hazard-eggs.png)
![Nibbler biting an alien](docs/hazard-nibblers.png)
![Storm warning ring and column](docs/hazard-lightning-warning.png)
![Storm strike chaining](docs/hazard-lightning.png)
![Derelict Graveyard salvage](docs/hazard-junk.png)

## Specials

Specials are area weapons held in reserve. Select steps to the next kind you carry, with a short tick and its name framed on the HUD, or a low buzz when you carry none. Start fires the one shown. Coin now pauses play on its own, since Start fires specials; before this change Select did nothing in play. When a kind runs out, selection moves to the next kind you still carry.

A HUD line under coins shows the chosen special's icon and name, with pips for its charges (a count for fatman) and small icons for other kinds you carry.

| Special | Source | Carry | How it is earned | What it does |
|---|---|---|---|---|
| Chain lightning | `World.gd` `_fire_player_lightning`, 5228 | 3 | 10% drop from heavy hulls | Strikes every alien on the field once, nearest first, for 24 + 2 × echelon, and bites each nibbler. Arcs hang for 0.43 s with a thunder crack. With no target in the field it keeps its charge. |
| Boarding spike | `World.gd` `_fire_ai_spike` 3494, `_hijack` 3522, `_step_hijacks` 3550 | 2 | Crates from echelon 11 (25%) | Leaves at 190 px/s for the nearest alien within 320 px and steers onto it. It does no damage: it boards the hull, which leaves the swarm with 60% of its hp (at least 12) and a teal ring. For 14 s that hull hunts aliens within 240 px and fires a bolt every 0.85 s for 8 + 0.8 × echelon. Alien fire can bring it down; when its clock runs out it bursts in a 34 px ring for 18 + echelon. With no alien in reach it keeps its charge. |
| Giant Homer | `World.gd` `_fire_giant_homer`, 5294 | 2 | 8% drop from heavy hulls | Turns every alien round in flight back toward the hull that fired it, then throws a swarm of one missile per echelon, never fewer than the missile gun fires, each locked to an alien, nearest first. |
| Fatman | `World.gd` `_fire_fatman`, 5194, `_nuke_take` 5390, `_step_nuke` 5436 | 10 | Crates from echelon 7 (40%) | A ring sweeps out to 560 px over 0.95 s, killing every alien and clearing rounds, beams, storm bolts, eggs and nibblers it crosses. Your ship ignores damage for 1.15 s, and screen bends in a ripple along the ring. |

Crates (`World.gd` `_spawn_crate` 5018, `_rupture_crate` 5065) drift in from echelon 5, one every 8 to 14 s, at most five at a time. A shot breaks one open for 25 points and fans out 6 to 16 drops in a spray with a running tally. From echelon 7 it may hold a fatman and from echelon 11 a spike; cargo leads the fan, spike first, so it flies straight at your ship. From echelon 8, halfway through each rung, 1 to 5 extra crates arrive once (`World.gd` 2797). Shots from UFOs and captured hulls do not open crates.

Screen shake for each special follows Settings. Every special state lives in host-owned cart state, so replays stay deterministic. A scripted run at echelon 10 with all charges granted shows each one land: chain lightning took 4 aliens from 285 to 132 hp and killed 2, Giant Homer turned 9 alien rounds and sent 10 missiles that killed 3, and fatman killed 23 aliens as its ring grew to 560 px.

![Chain lightning striking every alien in the field](docs/special-lightning.png)
![Giant Homer selected, its missile swarm leaving](docs/special-homer.png)
![Fatman ring sweeping out, with a crate below](docs/special-fatman.png)
![Fatman ring at full reach](docs/special-fatman-sweep.png)

A scripted practice run at echelon 2 (trace build, charges granted) fired a spike at frame 200: it boarded an alien at frame 233, the captured hull fought for 14 s, and at frame 1073 it burst in its ring. At echelon 10 alien fire shot captured hulls down within 1 to 3.5 s. A run from echelon 8 set one kill short of halfway brought 3 midpoint crates once, on the next kill.

![Captured hull in its teal ring, firing at an alien](docs/special-spike.png)
![Captured hull bursting as its clock runs out](docs/special-spike-blast.png)

## Star merchant

A merchant visits after you complete rungs 5, 10, 15, 20, 30, 40, 50, 60, 70, 80 and 90, once the jump ends (`World.gd` `MERCHANT_RUNGS` 281, `_begin_merchant` 1212). Drops still in flight are banked and the field is swept, so a visit is never a firefight. Its ship flies in to the top of the screen with its own 78 BPM cue, while the locale music steps back to a fifth.

![Star merchant arriving](docs/merchant-arrive.png)

Stock comes from `_merchant_refresh_items` (1167), in 6 x 3 pages:

| Ware | Price | When stocked | Effect |
|---|---|---|---|
| Battering ram | base + 3 | none fitted | A yellow V on your nose takes 30 contacts, each killing that alien with no hull damage. It dims and cracks as charges go. |
| Hull drill | base + 4 | echelon 14 on, none fitted | An auger takes the nose while it has bite. It holds an alien on the bit for 0.45 s and destroys it, 40 hulls in all, then snaps off. |
| Overshield | base | one per visit, none carried | Full overshield, 44 points. |
| Fatman | base + 1 | one per visit, none carried | One fatman charge. |
| Purple UFO, two UFOs, three UFOs | (base + 2) x count | one per visit, no saucer flying, up to the escort cap | That many friendly saucers fly in at once. |
| Any gun you lack | 2 + half its unlock echelon | always | The gun is yours now, on primary if odd-numbered and secondary if even, and joins R2 / L2 cycling, keypad slots and codes. |

Base price is 3 plus one per ten rungs completed. The co-op hose is not stocked: it belongs to the two-player buddy.

D-pad moves a cell (up and down a row), paddle sweeps the stock, and keypad digits 1 to 0 pick cells on the page shown, whose number sits in each cell's corner beside a gun's code. Holding A for 3 seconds buys, with a ring filling round the ware (`_merchant_trade` 1292). A hold on a ware you can pay for adds its time back to the 30-second clock, while a hold on one out of reach keeps costing. The merchant leaves when the clock runs out, when you can afford nothing, or when you press B. Your heading stays put after the paddle has picked wares.

A scripted visit after rung 5 with 60 coins bought a fatman for 4, a gun for 5 (code 08, onto B) and a ram for 6, and the ram then killed 4 aliens on contact. After rung 15 a drill for 8 bit through a hull every 0.45 s.

![Shop open with a gun selected and A held](docs/merchant-shop.png)
![Stock after rung 15, with hull drill](docs/merchant-drill-stock.png)
![Battering ram on the nose](docs/merchant-ram.png)
![Hull drill holding an alien](docs/merchant-drill.png)

## Companion UFO

A friendly saucer (`Visitor.gd`, and `World.gd` 3617-3801) fights beside you for the rest of a run until alien fire brings it down: a green pilot under a glass dome on a purple hull with pink gems. On each completed rung, once its wait is over and there is room, it arrives with a 28% roll and a rising fifth. Escort cap is one saucer, two from echelon 8 and three from echelon 10, and the merchant sells one, two or three at once.

Each saucer holds its own station off your ship on a squat ellipse 44 px out, swaying a little, and flies in from the edge on that station's side. Saucers keep 26 px apart. Each one picks the nearest alien itself and fires a slow pink bolt every 0.7 s for 8 damage at 280 px/s, so its help is real but never needs steering. Fifteen alien rounds take it down (a red seam shows once hit), and then no saucer comes for 3 to 6 rungs. Survivors leave each jump whole.

A scripted visit after rung 15 bought three UFOs for 18. They took station, fired 37 bolts and lasted about 10 s under echelon 16 fire with the ship parked mid-field.

![Three saucers flying in as the merchant leaves](docs/visitor-arrive.png)
![Saucer escort on station](docs/visitor-escort.png)
![Saucers marked by hits under heavy fire](docs/visitor-hurt.png)
![UFO bundles in merchant stock](docs/visitor-shop.png)

Buddy (`Buddy.gd`) is not ported: it is a second player's astronaut tethered to your ship, steered with a second gamepad, and GameStation Go has one set of controls.

## Mines and pirates

Miner aliens (from echelon 4) lay mines (`Mine.gd`, `World.gd` 4758-4852) every 1.5 to 3.4 s, faster at higher echelons; twenty at most, oldest replaced. A mine hits for 9 + 1.6 per echelon (capped at echelon 20) and takes one extra shot per 7 points of that, shown as pips round its rim. From echelon 5 it hunts: inside a radius of 9 px per echelon above 4 (120 px at most) it turns red-hot and creeps toward your ship. It lasts 22 s and blinks out over its last 3.5. Shot down, it bursts in a ring three times its size for 75% of its damage, hurting aliens, raiders and rocks, and pays 4 points plus 40% of its damage. Rammed, it breaks on your hull for its full damage with no blast. A destroyed miner goes up the same way.

Pirates (`Pirate.gd`, `World.gd` 3995-4203) raid from echelon 13 once you have held a rung for 60 s: one at a time, 3 to 8 s apart, never more than two, nor more than 15% of the swarm. A raider crosses the field three times, each pass at the mirrored altitude, running down drops ahead of it and stealing what it touches. It fires at whichever is nearest within 190 px, alien or ship, every 1.2 to 1.7 s; its rounds kill aliens without giving you credit. Ramming you costs 12 + 1.4 per echelon, once per pass, unless a battering ram takes it. It has 20 + 1.6 hp per echelon. Shot down, it pays (40 + 6 per echelon) times the echelon multiplier, drops everything it stole and 1, 3 or 5 coins. Jumps clear mines and raiders; a Fatman front takes them as well.

A scripted practice run at echelon 13 (trace build, dwell waived) laid twenty mines and brought both raiders inside 12 s; one stole a drop.

![Mines and two raiders at echelon 13](docs/mines-pirates.png)

## Not yet ported

Planned for later stages: linker networks, K-mode, summit escalation and celebration, hull guns on larger generations, and per-locale instruments in music.

## Credits and license

Apolune 1K and Apolune 1K GSG are made by Lost Astronaut Studios: https://lostastronaut.com

Like it? Tip me on Ko-fi: https://ko-fi.com/lagames

Apolune 1K GSG is free software under GNU Affero General Public License v3; see `LICENSE`. AGSGE is a separate project under its own license.
