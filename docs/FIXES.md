# Fix original bugs

The game behaves exactly like the original, its bugs included. The setting `fix_original_bugs` (the
pause menu's "Fix original bugs", off by default) fixes these:

| The original | With the fix | Code |
| --- | --- | --- |
| A button disabled while it is held down keeps the mouse captured (`Button_onLUp`) | the capture is released | `src/game/ui.cpp` |
| Signing in loads `Mechanics\<MECH_ID>.mek`, the id written in the file, instead of the slot's file, and saves there | the slot's file, for the saves too | `src/game/signin.cpp` |
| Closing the window (Alt+F4) saves the developer mechanics too (`-CarID`, `-JobID`) | they are not saved | `src/game/gearhead.cpp` |
| After the workshop's Exit, Alt+F4 and coming back from the credits save the mechanic who signed out once more (`WinMain`, `SignIn_activate`): after a job given up with the job's budget as his cash, after Delete again, or over a new one in his row | only a mechanic who is signed in is saved | `src/game/gearhead.cpp`, `src/game/signin.cpp` |
| Scrapping a part adds the money it brings to the car's repair cost (`Mechanic_sellPart`) | it is not added | `src/game/mechanic.cpp` |
| The completed jobs are counted from bits 0..15 of each 32-bit word (`Mechanic_countCompletedJobs`) | all 32 bits | `src/game/mechanic.cpp` |
| The auction's average condition divides by the number of parts − 1 (`Auctioneer_startCar`) | by the number of parts | `src/game/auction.cpp` |
| The auction's half length of the car takes `min.z` instead of `min.x` | `min.x` | `src/game/auction.cpp` |
| The Spray Can's grid of paint triangles is built again only when the camera's angles or distance change (`TriGrid_build`), not when only its target moves | the target counts too | `src/game/paint.cpp` |
| The Car Lot's sounds (a car leaving, the crows) wait for absolute times, so they come ever more rarely | the waits count from the previous sound | `src/game/carlot.cpp` |
| Service Pack 1's random jobs: a request that lists parts takes its words for the damage from the previous job; one can start with "Plus," or "And"; the words for a region's condition are always the strongest (or reversed for a single region) | the words follow the damage of this job | `src/game/jobgen.cpp` |

The setting leaves the original's other bugs and quirks alone.
