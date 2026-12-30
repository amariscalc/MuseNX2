# Budgets and measures

**No figure here comes from a Switch 2.** The aim is 60 pictures a second; whether it is reached is not known until somebody runs Diagnostics on a console.

| Budget | Limit | Where it is seen |
| --- | --- | --- |
| Time for each picture (thinking and drawing, without the wait for the screen) | 14 ms of 16.7 | Diagnostics › *Time for each picture* |
| Rooms and characters in memory | 320 MB | Diagnostics › *Pictures in memory* |
| Decoded pictures waiting, for each video | 4 to 5 | `FrameQueue`: it cannot grow |
| Characters kept | 20 s after they are last seen | `App::updateCast` |
| Videos open for a character | 5 | `AvatarView::update` |
| Particles for a character | 96 | `AvatarView::updateBits` |
| Things in a room | 40 | `rooms::kMostProps` |

What gives way when it is short: fewer videos at once below 45 pictures a second (three, two, one); the videos of the states open only when needed with less than 400 MB free; while the character sleeps it draws 30 times a second (Settings › *Saving at rest*); what is out of sight neither decodes nor draws.

`build/host/link-probe scenes assets/certs/ca.pem 0 FOLDER 13 22` draws every scene and says how long each took **on a computer, with SDL's software renderer**, which is of use only to compare scenes with each other: *rain-shelter* costs the most. `link-probe soak assets/certs/ca.pem 0 600` goes at random through everything and prints the memory.
