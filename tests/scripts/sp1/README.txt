Scripts for the rules of the official updates (setting game_version, docs/re/logic/sp1_changes.md). They need
a game folder with Service Pack 1 installed (Patch1.upd and Patch2.upd through the original updater),
which the port then detects by its ghg.exe; tests/run_all.sh does not run them.

  GHG_DATA=/path/to/the/SP1/folder tools/run_script.sh tests/scripts/sp1/random_jobs.txt gearhead_seed=1
