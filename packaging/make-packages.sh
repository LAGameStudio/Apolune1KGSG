#!/bin/bash
# make-packages.sh - build both player ZIPs from the current commit.
#
#   packaging/make-packages.sh [OUT_DIR]        (Git Bash on Windows, after a Release build)
#
# Windows ZIP: gsgsim + cart DLL + runtime, Play.bat, Readme.md, licenses, screenshots.
# Device ZIP: cross-built through WSL (AGSGE tools/build-device.sh), installers,
#             DEVICE-README.md and TESTER-REPORT.txt.
#
# Environment: AGSGE_DIR (default ../AGSGE), WSL_DISTRO (default Ubuntu),
# WSL_PATH_PREFIX (PATH entries for the cross compiler inside WSL, e.g. ~/armtc/root/usr/bin),
# WSL_AGSGE (AGSGE copy inside WSL with LF scripts; default: build from AGSGE_DIR).
set -euo pipefail
REPO=$(cd "$(dirname "$0")/.." && pwd)
AGSGE=${AGSGE_DIR:-$REPO/../AGSGE}
OUT=${1:-$REPO/../dist}
SHA=$(git -C "$REPO" rev-parse --short HEAD)
[ -z "$(git -C "$REPO" status --porcelain)" ] || { echo "error: commit or stash changes first" >&2; exit 1; }
STAGE=$OUT/stage
WIN=$STAGE/Apolune1K-GSG-$SHA
DEV=$STAGE/Apolune1K-GSG-device-$SHA
for d in "$WIN" "$DEV"; do [ ! -e "$d" ] || { echo "error: $d exists" >&2; exit 1; }; done
mkdir -p "$WIN/licenses" "$WIN/screenshots" "$DEV/apolune1k_gsg/licenses"

# ---- Windows ----
BIN=$AGSGE/build/bin/Release
cp "$BIN/gsgsim.exe" "$BIN/SDL2.dll" "$REPO/build/Release/apolune1k_gsg.dll" "$WIN/"
for f in msvcp140.dll vcruntime140.dll vcruntime140_1.dll; do cp "/c/Windows/System32/$f" "$WIN/"; done
cp "$REPO/packaging/windows/Play.bat" "$REPO/packaging/windows/Readme.md" "$WIN/"
cp "$AGSGE/LICENSE" "$WIN/licenses/AGSGE-LICENSE.txt"
cp "$REPO/packaging/windows/SDL2-LICENSE.txt" "$WIN/licenses/"
cp "$REPO/docs/attract.png" "$WIN/screenshots/intro.png"
cp "$REPO/docs/apolune1k-gsg.png" "$WIN/screenshots/gameplay.png"
cp "$REPO/docs/device-guide.png" "$WIN/screenshots/controls-guide.png"

# ---- device ----
D=$DEV/apolune1k_gsg
cp "$REPO/packaging/device/install-windows.ps1" "$REPO/packaging/device/Install.bat" \
   "$REPO/packaging/device/install-linux.sh" "$REPO/packaging/device/DEVICE-README.md" \
   "$REPO/packaging/device/TESTER-REPORT.txt" "$DEV/"
cp "$AGSGE/LICENSE" "$D/licenses/AGSGE-LICENSE.txt"
wsl_path() { local p; p=$(cygpath -m "$1"); printf '/mnt/%s%s' "$(printf '%s' "${p:0:1}" | tr 'A-Z' 'a-z')" "${p:2}"; }
WD=$(wsl_path "$D"); WSRC=$(wsl_path "$REPO/src/apolune1k_gsg.c")
WAG=${WSL_AGSGE:-$(wsl_path "$AGSGE")}
cat > "$STAGE/.build-device-$SHA.sh" <<EOF
set -e
export PATH=${WSL_PATH_PREFIX:-}:\$PATH
lib=\$(find \$HOME/armtc -name 'libbfd-*-armhf.so' 2>/dev/null | head -n 1)
[ -z "\$lib" ] || export LD_LIBRARY_PATH=\$(dirname "\$lib")
sh "$WAG/tools/build-device.sh" "$WD" "$WSRC"
sed -i 's/\r\$//' "$WD/gsg-leds.txt"
EOF
MSYS_NO_PATHCONV=1 wsl.exe -d "${WSL_DISTRO:-Ubuntu}" -- bash "$(wsl_path "$STAGE/.build-device-$SHA.sh")"
rm -f "$STAGE/.build-device-$SHA.sh"

# ---- zip ----
python -I "$REPO/packaging/zip_package.py" "$WIN" "$OUT/Apolune1K-GSG-$SHA.zip"
python -I "$REPO/packaging/zip_package.py" "$DEV" "$OUT/Apolune1K-GSG-device-$SHA.zip"
ls -l "$OUT/Apolune1K-GSG-$SHA.zip" "$OUT/Apolune1K-GSG-device-$SHA.zip"
