#!/bin/bash
# PortMaster launcher of Gearhead Garage

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/gearheadgarage"
cd "$GAMEDIR" || exit 1
> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

# The game reads the pad through SDL's game controllers; gptokeyb only gives the exit hotkey
export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
BINARY="gearhead-garage.${DEVICE_ARCH}"
$GPTOKEYB "$BINARY" &
type pm_platform_helper > /dev/null 2>&1 && pm_platform_helper "$GAMEDIR/$BINARY"

# The CD's files (or the installed game) in data/; the saves and the settings next to it
./"$BINARY" --data "$GAMEDIR/data" --saves "$GAMEDIR/saves" --config "$GAMEDIR/gearhead.cfg" --fullscreen

type pm_finish > /dev/null 2>&1 && pm_finish
