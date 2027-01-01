# Playing

Where the game's files go, the controls and the settings. The [README](../README.md) has the short
version, the [project's page](https://gearhead.dx9.eu/) a guide for each device.

## The game's files

The game needs the original's files: the CD, or the folder of the installed game (with `ghg.exe`
and `Data`). It finds them by itself as a CD in a drive or a mounted image of it (the drive letters on
Windows, `/Volumes` on macOS, `/media`, `/run/media` and `/mnt` on Linux), in a `data` folder next to
the program (or next to Gearhead Garage.app), or where the original installs itself. If they are
nowhere, the game asks for the folder with the system's folder dialog and remembers it (the setting
`data_dir`). `--data` names the folder at the command line:

```
gearhead-garage --data "C:\Program Files\Snap-on\Gearhead Garage"
gearhead-garage --data /Volumes/GEARHEAD
```

On handhelds the files go into the `data` folder of the port (see the README.txt in each package).

Mechanics and snapshots go to the user directory (`--saves` changes it); mechanics of an installed
original (`Data\Mechanics`) are imported on the first start. Esc or F10 opens the pause menu: saving and
loading the mechanics of the ten slots, fullscreen, scaling, sound volume and "Fix original bugs"
(off by default: the game behaves exactly like the original; [docs/FIXES.md](FIXES.md) lists what
it fixes). Alt+Enter toggles fullscreen too, and is remembered like the
menu's item. `--help` lists the options, among them the original's `-CarID`, `-JobID`, `-Skill` and
`-PrintableSnaps`.

The game saves the mechanic when he signs out, goes to another place, and starts or finishes a job, and
when the game ends (a job under way is not kept: the pause menu's "Quit game" asks first, as the
workshop's Exit does). "Load mechanic" with his own slot goes back to its last save; with another slot
it saves him first. When a save fails, because the disk is full or write-protected, the game says so and
goes on with what is in memory; Exit, "Load mechanic" and leaving the game then ask before anything is lost.

"Cannot sign in" with "A car file of the game cannot be read": a `.car` file is there but damaged (or,
in a browser, cannot be fetched now), and the mechanic has a car or parts of that model, which the next
save would lose. The save is left as it is: copy the file again from the CD or the installed game (the
log names it) and start the game again. Until then jobs and auctions go on without that car.

### More cars

Players have made cars for the game: `.car` files. As in the original, one in `Data\Cars` is a car like
the game's own. `--cars DIR` takes those of another folder instead, so the game's folder stays as it is:

```
gearhead-garage --cars "C:\My cars"
```

They come up at the auction and in the random jobs of Service Pack 1, as far as the mechanic's skill
allows. However many there are, at least half of what comes up are the game's own cars. Cars in a folder
inside DIR are a group of their own: a few of them come up about as often as the game's, also beside a
hundred others. A car whose number the game has already is left out. In the browser they are in the game
where the server has a pack of them; the switch "Extra cars" on the start screen, and by Play on the home
page, leaves them out. The web page shows [every car](https://gearhead.dx9.eu/cars.html) of its pack.

The original paints every car in a random colour. This port's own classics, which the web page's
pack has too, name their factory colour in the file (the field `CD_FACTORYCOLOR`, 250: three
floats), and come up in it at the auction and in the random jobs.

"Cars missing" at the sign-in: the mechanic has a car, or parts of one, that is not in the game this
time. Cancel, and start the game with the extra cars again; OK signs in without them, and the next
save loses them (the original does that without asking).

## Controls

The game follows the device used last (the pause menu's "Controls" item fixes one):

| | Mouse and keyboard | Game controller | Touch screen |
| --- | --- | --- | --- |
| Pointer | the mouse | left stick (L1/R1 held: slowly) | the finger |
| Left button (click, hold, drag) | left button | A | tap, or hold / drag the finger |
| Right button (turn the car) | right button drag | B held + left stick | two fingers dragged |
| Arrows (turn the car, walk) | arrow keys or W A S D | d-pad or right stick | two fingers / the on-screen arrows |
| Pause menu | Esc or F10 | Start | tap the black bar beside the picture (where the pause sign is), three fingers, or Android's back |
| In the pause menu | arrows or W / S, Enter, Esc | d-pad, A, B | tap the items |
| Typing the name | the keyboard | on-screen keyboard: d-pad, A types, B deletes, X space, Y shift, Start done, Back cancel | on-screen keyboard (or the system's, pause menu "Text entry") |

The pause menu and a second finger give up what the left button or the finger holds: a part dragged
from the bin stays there, nothing is bought or scrapped.

A controller without sticks (the Miyoo Mini, some handhelds) moves the pointer with the d-pad: a
press moves it one pixel, held it runs; X + d-pad are then the arrows (`pad_pointer`: auto, stick,
dpad; also in the pause menu).

The settings behind them (`gearhead.cfg`, or `--set KEY=VALUE`): `controls` (auto, mouse, pad,
touch), `keyboard` (auto: the on-screen keyboard, system: the system's keyboard for touch, off),
`pad_pointer` and `pad_speed` (pointer pixels per second at full stick, default 700), `wasd`
(default on: W A S D are also the arrows, wherever they are on the layout, and letters while a name
is typed). A value given with `--set` is for that run and not saved; changed in the pause menu, the
menu's counts at once and is saved.

## Graphics options

The pause menu's "Graphics..." page (or `gearhead.cfg`, `--set`) sets the renderer (`renderer`: the
GPU or the software rasteriser), `antialiasing` (supersampling, multisampling), `texture_filter`
(trilinear, anisotropic), `lighting=enhanced` and `photo=raytraced` (the camera's pictures by a ray
tracer, `photo_samples`). Each is "Automatic" by default: everything on where the 3D views can be
drawn on a GPU worth it (the desktop builds have the GPU renderer), the original's look exactly
otherwise, as on the handhelds. See [docs/GRAPHICS.md](GRAPHICS.md) and
[docs/GLES2.md](GLES2.md).

## The tip jar

After half an hour of play the port asks whether you would buy its author a coffee. It asks in the
workshop between two jobs, never over a job or right after a start, and the game's clock stands still
meanwhile. "Maybe later" puts it off for three more hours of play; "Don't ask again", or opening one of the
two tip jars, ends it for good. Where there is no web browser, as on most handhelds, the note shows the
address instead.

In `gearhead.cfg`: `support_note=false` turns it off, `play_minutes` is the time played so far (it stays on
your machine) and `support_note_next` the minute of the next note.

## Game versions

Mekada released updates for the game (`.upd` files, installed by the original's updater). The
game follows the build whose `ghg.exe` is in the data (setting `game_version`, pause menu "Game
version": `auto`, `1.0`, `sp1`, `cf1`, `2002`):

- **1.0** (the CD): the original as released.
- **Service Pack 1**: random jobs once every job of the files is done ("Get A Job" never runs dry), part
  prices and repair costs, the junkyard fixes destroyed parts, bigger auction bonuses for complete regions
  and custom parts, the "Impact Wrench", the top skill "Mekada", and a hidden key: Delete + Page Down in
  the workshop repairs everything of the current mode that can be repaired (and pays for it).
- **Crash Fix 1**: outbidding everyone on one's own car at the auction costs a 5 % fee ("Sale Cancelled").
- **2002** (Video Driver Fix): "an" also before part names that start with a capital vowel (the rest of
  that build concerns the Windows program: a frame limit, saving through a temporary file).

The data of Service Pack 1 (the job fees, `Data\Jobs\random.dat` with the customers) come from an installed
game that was updated; with the CD the rules of a later build can be chosen, but there are no random jobs.
The console (`--console`) has `version [name]` and `genjob [n]` (random jobs without offering them).
