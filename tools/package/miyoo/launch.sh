#!/bin/sh
# OnionOS app launcher of Gearhead Garage (Miyoo Mini, Mini Plus): the game uses the system's SDL 1.2
cd "$(dirname "$0")" || exit 1
./gearhead-garage --data ./data --saves ./saves --config ./gearhead.cfg --fullscreen > log.txt 2>&1
