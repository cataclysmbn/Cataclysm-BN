# Recording and replaying a session

Record a session that shows a bug. Then play it back to see the bug again.

## Record

```sh
cataclysm-bn-tiles --world MyWorld --record ~/bn-replays/bug1
```

The curses binary is `cataclysm-bn`. The directory must not exist. The game copies the world, the
config directory, the options file and the auto-pickup file into it, then loads the world. Choose
**Save and Quit** (default `S`) to end the recording and save your progress in the original world.
The game writes each input at once, so a crash keeps the recording. Do not resize the window or the
terminal during recording.

## Play

```sh
cataclysm-bn-tiles --replay ~/bn-replays/bug1
```

Curses needs a terminal of the recorded size: `width` and `height` in line 1 of `replay.jsonl`.
Tiles sets the window to that size, so the screen must fit it. Playback waits as long as the
player did. Press a key or use the mouse to end the current wait. A recorded **Save and Quit** saves
the replay copy and returns to the main menu. If the inputs end while the world is open, the message
log shows "The replay has ended." and you can play on. Each playback starts from a new `play/`
directory, or `play-1/`, `play-2/` and so on if earlier playback directories exist. These
directories contain the saves, memorials, graveyard and `config/debug.log`. Attach the replay
directory without the playback directories to a bug report. `config/` has your options, key bindings
and `debug.log`. Examine it before you share it.

## Limits

At each input, playback compares the turn and the next random number with the recording. When they
are different, playback stops with `Replay stopped at line N of replay.jsonl` and the game goes on
live: the session went another way before line N. Playback also stops, with the cause in the
message, at another terminal size, a line that is not valid, an input where the recording has a
clock value or the reverse, and mouse input from the other client. In tiles, a pointer that moves
over the window is mouse input. For a tiles recording that plays in curses, set the option "Hide
mouse cursor" to "Hide" and use only the keyboard.

Use the same version (commit) of the game, mods, system language and standard library. When the
version or the language of the game differs from the recording, the stop message names both. The
recording does not include the game or the mods in the user mod directory. Playback can stop when
game code uses the order of memory addresses, which change in each run, or of ids that each client
assigns. It can also stop when a Lua script reads the system date and time (`date_time`).

While a session records or plays, paste and input from file do nothing. The game makes the map at
the edge of the loaded area and searches the overmap on the main thread, and lights the map on the
CPU. A bug in that work or in GPU lighting does not show.
