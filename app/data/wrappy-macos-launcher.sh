#!/bin/bash
# Main executable of Wrappy.app (see release/build_macos_app.sh).
#
# Apps opened from Finder have no terminal and a minimal PATH, so locate adb,
# choose the device and report errors in dialogs.

CONTENTS="$(cd "$(dirname "$0")/.." && pwd)"
LOG="$HOME/Library/Logs/Wrappy.log"

export PATH="$PATH:/usr/local/bin:/opt/homebrew/bin:$HOME/Library/Android/sdk/platform-tools"
export WRAPPY_ICON_DIR="$CONTENTS/Resources"
export WRAPPY_SERVER_PATH="$CONTENTS/Resources/wrappy-server"

# Syntax: show_error <message> <button> [<default button>]
# Print the clicked button
show_error() {
    osascript - "$@" <<'END'
on run argv
    activate
    set theButtons to rest of argv
    display dialog (item 1 of argv) with title "Wrappy" buttons theButtons ¬
        default button (count of theButtons) with icon caution
    return button returned of result
end run
END
}

# Print the serial of the selected device
choose_device() {
    osascript - "$@" <<'END'
on run argv
    activate
    set theChoice to choose from list argv with title "Wrappy" ¬
        with prompt "Several devices are connected. Which one?" ¬
        default items {item 1 of argv}
    if theChoice is false then return ""
    return item 1 of theChoice
end run
END
}

if [[ -z "$ADB" ]] && ! command -v adb > /dev/null
then
    show_error "adb was not found. Install the Android platform tools, then open Wrappy again." "Quit"
    exit 1
fi
ADB="${ADB:-adb}"

while true
do
    # Devices connected over Wi-Fi take a moment to appear when the adb server
    # has just been started
    for _ in 1 2 3 4 5
    do
        devices="$("$ADB" devices 2> /dev/null | tr -d '\r')"
        serials=()
        while IFS= read -r serial
        do
            serials+=("$serial")
        done < <(awk -F '\t' '$2 == "device" { print $1 }' <<< "$devices")
        [[ ${#serials[@]} != 0 ]] && break
        sleep 1
    done

    [[ ${#serials[@]} != 0 ]] && break

    if [[ "$devices" == *unauthorized* ]]
    then
        message="Your phone has not allowed this computer yet. Unlock it, accept the USB debugging popup, then try again."
    else
        message="No phone found. Connect it by USB or Wi-Fi with USB debugging enabled, then try again."
    fi
    [[ "$(show_error "$message" "Quit" "Try Again")" == "Try Again" ]] || exit 1
done

serial="${serials[0]}"
if [[ ${#serials[@]} -gt 1 ]]
then
    serial="$(choose_device "${serials[@]}")"
    [[ -n "$serial" ]] || exit 0
fi

mkdir -p "$(dirname "$LOG")"
: > "$LOG"

# wrappy replaces this process (so that macOS sees a single app). If it fails
# to start, report the error from the background.
(
    for _ in {1..20}
    do
        sleep 1
        kill -0 $$ 2> /dev/null && continue
        error="$(grep -m 3 -E '^(ERROR:|dyld)' "$LOG")"
        [[ -n "$error" ]] && show_error "Wrappy could not start.

$error

Full log: $LOG" "OK"
        break
    done
) > /dev/null 2>&1 &

exec "$CONTENTS/MacOS/wrappy" --phone-3d --serial="$serial" "$@" >> "$LOG" 2>&1
