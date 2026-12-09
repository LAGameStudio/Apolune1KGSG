/*
 * apolune1k_gsg.c - unity build of the Apolune 1K GSG cart, so it compiles as
 * one translation unit for gsgsim (CMake) and for the device
 * (tools/build-device.sh out path/to/Apolune1K-GSG/src/apolune1k_gsg.c).
 *
 * Firmware key mode for the device launcher. Mode 12 sends spinner and
 * keypad together (verified on hardware in AGSGE's key-mode sweep); mode 25
 * sends the spinner but leaves the keypad silent. A run can override
 * it: GSG_KEY_MODE=25 or GSG_KEY_MODE=keep in front of run-apolune1k_gsg.sh.
 * Without a spinner the game stays playable: D-pad turns the ship.
 *
 * gsg:key-mode 12
 */
#include "main.c"
#include "sim.c"
#include "draw.c"
#include "audio.c"
#include "data.c"
