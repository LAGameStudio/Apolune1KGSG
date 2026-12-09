#!/bin/sh
# install-linux.sh - install Apolune 1K GSG on a GameStation Go running community
# custom firmware, from Linux (or WSL).
#
#   ./install-linux.sh                         menu
#   ./install-linux.sh --sd [CARD_ROOT]        copy to CARD_ROOT/bin/apolune1k_gsg/
#   ./install-linux.sh --ssh HOST [--user U] [--key FILE] [--port N] [--check]
#
#   --dry-run   show every step, change nothing
#   --yes       overwrite an existing install without asking
#   --force     SD: install on a card without bin/ or Games/ at its root
#
# Nothing outside apolune1k_gsg is changed or deleted, and an existing install's
# data folder (settings, scores) is kept. Passwords are never read or stored:
# without --key, ssh asks for one itself.
set -u
GAME=apolune1k_gsg
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$HERE/$GAME
METHOD= CARD= HOST= USER_NAME=root KEY= PORT=22 CHECK=0 YES=0 FORCE=0 DRY=0

say() { printf '%s\n' "$*"; }
step() { if [ "$DRY" = 1 ]; then printf '[dry run] %s\n' "$*"; else printf '> %s\n' "$*"; fi; }
fail() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }
confirm() {
    [ "$YES" = 1 ] && return 0
    printf '%s [y/N] ' "$1"
    read -r a || return 1
    case "$a" in y|Y|yes|YES) return 0 ;; *) return 1 ;; esac
}

while [ $# -gt 0 ]; do
    case "$1" in
        --sd) METHOD=sd; if [ $# -gt 1 ] && [ "${2#-}" = "$2" ]; then CARD=$2; shift; fi; shift ;;
        --ssh) METHOD=ssh; [ $# -gt 1 ] || fail "--ssh needs a host"; HOST=$2; shift 2 ;;
        --user) USER_NAME=$2; shift 2 ;;
        --key) KEY=$2; shift 2 ;;
        --port) PORT=$2; shift 2 ;;
        --check) CHECK=1; shift ;;
        --yes) YES=1; shift ;;
        --force) FORCE=1; shift ;;
        --dry-run) DRY=1; shift ;;
        -h|--help) sed -n '2,17p' "$0"; exit 0 ;;
        *) fail "unknown option: $1 (see --help)" ;;
    esac
done

[ -f "$SRC/$GAME.so" ] || fail "game folder not found beside this script: $SRC"

if [ -z "$METHOD" ]; then
    say ''
    say 'Apolune 1K GSG installer for GameStation Go (community custom firmware)'
    say '  1  SD card mounted on this computer'
    say '  2  SSH over Wi-Fi'
    printf 'Choose 1 or 2: '
    read -r c || fail 'no method chosen'
    case "$c" in 1) METHOD=sd ;; 2) METHOD=ssh ;; *) fail 'no method chosen' ;; esac
fi

install_sd() {
    if [ -z "$CARD" ]; then
        command -v lsblk >/dev/null 2>&1 || fail 'lsblk not found; pass the card folder: --sd /media/you/CARD'
        # Removable (RM=1) partitions that are mounted.
        list=$(lsblk -rpno RM,SIZE,MOUNTPOINT 2>/dev/null | awk '$1=="1" && $3!="" {print $2" "$3}')
        [ -n "$list" ] || fail 'no mounted removable drive found. Mount the card, or pass --sd /path/to/card'
        say 'Mounted removable drives:'
        i=0
        printf '%s\n' "$list" | while read -r size mnt; do
            i=$((i + 1))
            if [ -d "$mnt/bin" ] || [ -d "$mnt/Games" ]; then m='firmware folders found'; else m='no bin or Games folder'; fi
            printf '  %d  %-30s %8s  %s\n' "$i" "$mnt" "$size" "$m"
        done
        n=$(printf '%s\n' "$list" | wc -l)
        printf 'Card number (1-%d): ' "$n"
        read -r pick || fail 'no card chosen'
        case "$pick" in ''|*[!0-9]*) fail 'no card chosen' ;; esac
        [ "$pick" -ge 1 ] && [ "$pick" -le "$n" ] || fail 'no card chosen'
        CARD=$(printf '%s\n' "$list" | sed -n "${pick}p" | cut -d' ' -f2-)
    fi
    [ -d "$CARD" ] || fail "card not found: $CARD"
    # A community firmware card carries its SD package: native apps in bin/,
    # launcher entries in Games/. Either one marks the right card.
    if [ ! -d "$CARD/bin" ] && [ ! -d "$CARD/Games" ]; then
        say "Warning: $CARD has no bin or Games folder, so it may not be a GameStation Go firmware card."
        [ "$FORCE" = 1 ] || confirm 'Install there anyway?' || fail 'cancelled'
    fi
    dest=$CARD/bin/$GAME
    if [ -d "$dest" ]; then
        say "Found an existing install at $dest. Game files will be replaced; its data folder is kept."
        confirm 'Overwrite?' || fail 'cancelled, nothing changed'
    fi
    step "create $dest"
    [ "$DRY" = 1 ] || mkdir -p "$dest" || fail "cannot create $dest"
    (cd "$SRC" && find . -type f) | while read -r f; do
        f=${f#./}
        step "copy $f"
        if [ "$DRY" != 1 ]; then
            mkdir -p "$dest/$(dirname "$f")" && cp -f "$SRC/$f" "$dest/$f" || exit 1
        fi
    done || fail 'copy failed'
    if [ "$DRY" != 1 ]; then
        (cd "$SRC" && find . -type f) | while read -r f; do
            cmp -s "$SRC/$f" "$dest/$f" || { say "differs: $f"; exit 1; }
        done || fail 'copy incomplete'
        chmod +x "$dest/gsgrun" "$dest/run-$GAME.sh" 2>/dev/null || :
        sync
    fi
    say ''
    if [ "$DRY" = 1 ]; then say "Would install to $dest"; else say "Installed to $dest"; fi
    say 'Next: unmount the card, put it in the Go, then start'
    say "  /sdcard/bin/$GAME/run-$GAME.sh"
    say 'over SSH or from your firmware launcher. FAT cards can drop the executable flag;'
    say 'if it will not start, run once over SSH:'
    say "  chmod +x /sdcard/bin/$GAME/gsgrun /sdcard/bin/$GAME/run-$GAME.sh"
}

install_ssh() {
    command -v ssh >/dev/null 2>&1 && command -v scp >/dev/null 2>&1 || fail 'ssh and scp are needed (package openssh-client)'
    if [ -z "$HOST" ]; then printf 'GameStation Go address (IP): '; read -r HOST || fail 'no address given'; fi
    case "$HOST" in ''|*[!A-Za-z0-9.:-]*) fail "bad address: $HOST" ;; esac
    case "$USER_NAME" in ''|*[!A-Za-z0-9._-]*) fail "bad user name: $USER_NAME" ;; esac
    case "$PORT" in ''|*[!0-9]*) fail "bad port: $PORT" ;; esac
    set -- -p "$PORT" -o ConnectTimeout=10
    sp="-P $PORT -o ConnectTimeout=10"
    if [ -n "$KEY" ]; then
        [ -f "$KEY" ] || fail "key file not found: $KEY"
        set -- "$@" -i "$KEY"
    else
        say 'No key file given: ssh will ask for the password up to three times (it is never stored).'
    fi
    target=$USER_NAME@$HOST

    # 1. Find the card's mount (/sdcard on firmware 1.2, /mnt/sdcard on some builds) and make bin/.
    prep='b=/sdcard; [ -d /sdcard/bin ] || { [ -d /mnt/sdcard ] && b=/mnt/sdcard; }; '"if [ -d \$b/bin/$GAME ]; then echo EXISTS; fi; mkdir -p \$b/bin && echo BASE=\$b"
    step "ssh $target : find card mount, create bin/"
    base=/sdcard
    if [ "$DRY" != 1 ]; then
        out=$(ssh "$@" "$target" "$prep") || fail 'ssh failed. Check address, user and key.'
        base=$(printf '%s\n' "$out" | sed -n 's/^BASE=//p' | head -n 1)
        [ -n "$base" ] || fail 'could not find the card mount on the device'
        if printf '%s\n' "$out" | grep -qx EXISTS; then
            say "Found an existing install at $base/bin/$GAME. Game files will be replaced; its data folder is kept."
            confirm 'Overwrite?' || fail 'cancelled, nothing changed'
        fi
    fi
    dest=$base/bin/$GAME

    # 2. Copy: scp -r puts the folder inside bin/, replacing files of the same name only.
    step "scp -r $GAME $target:$base/bin/"
    if [ "$DRY" != 1 ]; then
        if [ -n "$KEY" ]; then scp $sp -i "$KEY" -r "$SRC" "$target:$base/bin/"; else scp $sp -r "$SRC" "$target:$base/bin/"; fi \
            || fail 'scp failed'
    fi

    # 3. Executable flags, then the optional checks.
    post="chmod +x $dest/gsgrun $dest/run-$GAME.sh && echo CHMOD_OK"
    if [ "$CHECK" = 1 ]; then
        post="$post"'; echo "--- glibc (needs 2.7 or newer):"; (ldd --version 2>&1 || /lib/libc.so.6 2>&1) | head -n 1'
        post="$post"'; echo "--- SDL2 library:"; ls /usr/lib/libSDL2-2.0.so.0 /usr/lib/*/libSDL2-2.0.so.0 /lib/libSDL2-2.0.so.0 2>/dev/null || echo "libSDL2-2.0.so.0 NOT FOUND in /usr/lib or /lib"'
        post="$post"'; echo "--- key mode node:"; if [ -e /sys/devices/platform/usb_control/key_mode ]; then echo "present, mode $(cat /sys/devices/platform/usb_control/key_mode)"; else echo "absent: launch with GSG_KEY_MODE=keep"; fi'
    fi
    step "ssh $target : chmod +x gsgrun run-$GAME.sh$([ "$CHECK" = 1 ] && echo ' and run checks')"
    if [ "$DRY" != 1 ]; then
        out=$(ssh "$@" "$target" "$post") || fail 'could not mark programs executable'
        printf '%s\n' "$out" | grep -qx CHMOD_OK || fail 'could not mark programs executable'
        printf '%s\n' "$out" | grep -vx CHMOD_OK
    fi
    say ''
    if [ "$DRY" = 1 ]; then say "Would install to $dest on $HOST"; else say "Installed to $dest on $HOST"; fi
    say "Start it with:  ssh $target $dest/run-$GAME.sh"
    say 'or from your firmware launcher. Hold Home for one second to exit.'
}

if [ "$METHOD" = sd ]; then install_sd; else install_ssh; fi
exit 0
