#!/bin/sh
# Rogue Galaxy on Linux and the Steam Deck: what "Rogue Galaxy.exe"
# (src/launcher/launcher.c) does on Windows. Starts the game from this
# folder, with the log in build/last-run.log (the previous run's in
# build/last-run.prev.log). Extra arguments go to the game.

# Steam's LD_PRELOAD set aside for the game, and this shell started again
# without it, as install.sh does (the same test): the programs before the
# game would each print an "ERROR: ld.so" line, and this shell's subshells
# a line of the overlay's.
if [ -n "$LD_PRELOAD" ]; then
    RG_LD_PRELOAD=$LD_PRELOAD
    export RG_LD_PRELOAD
    unset LD_PRELOAD
    exec sh "$0" "$@"
fi
cd "$(dirname "$(readlink -f "$0")")" || exit 1

# A message in a window of its own, as the game is started without a
# terminal: a dialog, else a notification, else xmessage. $1 is error or
# info.
tell() {
    echo "Rogue Galaxy: $2" >&2
    if command -v kdialog >/dev/null 2>&1; then
        if [ "$1" = error ]; then
            kdialog --error "$2" --title "Rogue Galaxy" 2>/dev/null
        else
            kdialog --msgbox "$2" --title "Rogue Galaxy" 2>/dev/null
        fi
    elif command -v zenity >/dev/null 2>&1; then
        zenity --"$1" --text="$2" --title="Rogue Galaxy" 2>/dev/null
    elif command -v notify-send >/dev/null 2>&1; then
        if [ "$1" = error ]; then
            notify-send -u critical "Rogue Galaxy" "$2" 2>/dev/null
        else
            notify-send "Rogue Galaxy" "$2" 2>/dev/null
        fi
    elif command -v xmessage >/dev/null 2>&1; then
        xmessage -center "Rogue Galaxy: $2" 2>/dev/null
    fi
}
fail() {
    tell error "$1"
    exit 1
}
# A newer release archive unpacked beside this folder instead of over it
# (Ark's Extract here makes "RogueGalaxy (1)" and puts the archive's
# RogueGalaxy/ in it; newer by FILES, dated when the archive was made); the
# same test as install.sh's.
unpacked_beside() {
    [ -f REVISION ] && [ -f FILES ] || return 1
    newest=
    for dir in "../${PWD##*/} ("[0-9]*")" "../${PWD##*/} ("[0-9]*")/${PWD##*/}"; do
        [ -f "$dir/REVISION" ] && [ -f "$dir/FILES" ] && [ "$dir/FILES" -nt FILES ] || continue
        [ "$(cat "$dir/REVISION")" != "$(cat REVISION)" ] || continue
        [ -z "$newest" ] || [ "$dir/FILES" -nt "$newest/FILES" ] || continue
        newest=$dir
    done
    [ -n "$newest" ] && printf '%s\n' "${PWD%/*}/${newest#../}"
}

game=build/game/src/roguegalaxy
disc=disc/SCUS_974.90
# An install or update running in this folder holds build/install.lock, and
# its build in the container build/container.lock (install.sh's busy): the
# game would start half built.
if command -v flock >/dev/null 2>&1; then
    for lock in build/install.lock build/container.lock; do
        if [ -e "$lock" ] && ! flock -n "$lock" true; then
            fail "An install or update is running in this folder. Let it end, then start the game again."
        fi
    done
fi
# Not built yet, the disc not out whole (disc/manifest.json comes last), or
# a release archive unpacked over an older build (its REVISION is not the one
# built); the same test as install.sh's ready: the installer builds it, in a
# terminal it opens when there is none, then starts the game. Through sh: an
# archive unpacked without its modes leaves install.sh not runnable.
if ! [ -x "$game" ] || ! [ -e "$disc" ] || ! [ -e disc/manifest.json ] \
    || { [ -f REVISION ] && [ "$(cat REVISION)" != "$(cat build/installed-revision 2>/dev/null)" ]; }; then
    [ -f install.sh ] && exec sh ./install.sh --play
    [ -x "$game" ] || fail "The game is not built yet: see docs/BUILDING.md."
    [ -e "$disc" ] || fail "No extracted disc in disc/: run  python3 setup.py extract  first."
fi

# A second start while the game is up would start a second game.
if command -v flock >/dev/null 2>&1; then
    exec 9>build/.launcher.lock
    flock -n 9 || fail "Rogue Galaxy is already running."
fi

# An update unpacked beside this folder is not the game that starts. The
# dialog without the lock: a helper it starts that outlives it would keep
# the game from starting again.
if beside=$(unpacked_beside); then
    tell info "A newer version of the game, $(cat "$beside/REVISION"), is unpacked beside this one, in $beside: the archive tool made a new folder instead of replacing the files here. To update, copy everything in that folder over $(pwd), replacing the files, and start the game again: it builds the new version first. This time $(cat REVISION) starts." 9>&-
fi

# Steam's LD_PRELOAD back, for the game and what it runs, without the 32-bit
# files in it: the game is 64-bit, and ld.so would report each one at its
# start and at every program it runs (the update check's sh). Split as ld.so
# does, on spaces and colons. What cannot be read here stays: a name
# without a slash, which ld.so looks for in the library folders, and a path
# with ld.so's own $LIB or $PLATFORM in it.
if [ -n "$RG_LD_PRELOAD" ]; then
    LD_PRELOAD=$(
        set -f
        IFS=': '
        kept=
        for lib in $RG_LD_PRELOAD; do
            case "$lib" in
                "") continue ;;
                */*) [ "$(od -An -tx1 -N5 "$lib" 2>/dev/null | tr -d ' \n')" = 7f454c4601 ] && continue ;;
            esac
            kept=${kept:+$kept:}$lib
        done
        printf '%s' "$kept"
    )
    unset RG_LD_PRELOAD
    if [ -n "$LD_PRELOAD" ]; then
        export LD_PRELOAD
    else
        unset LD_PRELOAD
    fi
fi

# Steam's overlay opens only over an X11 window, and SDL puts the game's on
# Wayland when there is one (a Wayland desktop, the Deck's desktop mode).
# So, the overlay loaded and an X display there (Xwayland), X11 first, then
# Wayland if X11 does not start. Game mode (gamescope) stays as it was
# tested, and a driver chosen already stays.
case "$LD_PRELOAD" in
    *gameoverlayrenderer.so*)
        if [ -n "$DISPLAY" ] && [ "$XDG_CURRENT_DESKTOP" != gamescope ] \
            && [ -z "$SDL_VIDEO_DRIVER" ] && [ -z "$SDL_VIDEODRIVER" ]; then
            export SDL_VIDEO_DRIVER=x11,wayland
        fi
        ;;
esac

# The [gfx] line a second unless one is set already. The Vulkan layers are
# left alone: gamescope's and Steam's overlay are among them.
export DQ8_GFX_STATS_EVERY="${DQ8_GFX_STATS_EVERY:-60}"
# The window's app id, so the desktop matches it to rogue-galaxy.desktop (icon).
export SDL_APP_ID="${SDL_APP_ID:-rogue-galaxy}"

[ -f build/last-run.log ] && cp -f build/last-run.log build/last-run.prev.log
"$game" "$disc" "$@" >build/last-run.log 2>&1 </dev/null
code=$?
if [ "$code" -ne 0 ]; then
    fail "The game stopped (code $code). The end of build/last-run.log:
$(tail -n 8 build/last-run.log)"
fi
