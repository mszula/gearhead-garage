Scripts for the rules of the official updates (setting game_version, docs/PLAYING.md). They need
a game folder with Service Pack 1 installed (Patch1.upd and Patch2.upd through the original updater),
which the port then detects by its ghg.exe. tests/run_all.sh runs them when it finds one: the folder
GHG_DATA_LATEST, by default work/game/Latest (tools/latest_game.sh makes it). Without the updates' data
they would pass and show nothing. One alone:

  tests/run_all.sh sp1/random_jobs
  GHG_DATA=/path/to/the/SP1/folder tools/run_script.sh tests/scripts/sp1/random_jobs.txt gearhead_seed=1
