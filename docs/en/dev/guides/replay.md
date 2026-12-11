# Recording and replaying a session

Record a session that shows a bug. Then play it back with the same version (commit) of the game to
see the bug again.

## Record

```sh
cataclysm-bn-tiles --world MyWorld --record ~/bn-replays/bug1
```

The curses binary is `cataclysm-bn`. The directory must not exist. The game copies the world, the
config directory, the options file and the auto-pickup file into it, then loads the world. Play
until the bug shows, then quit. The game writes each input at once, so a crash keeps the recording.
Leaving the world ends the recording. Do not resize the window or the terminal, because that stops
the recording.

## Play

```sh
cataclysm-bn-tiles --replay ~/bn-replays/bug1
```

Use the same version of the game and the same mods. Curses needs a terminal of the recorded size:
`width` and `height` in line 1 of `replay.jsonl`. Tiles sets the window to that size, so the screen
must fit it. Playback waits as long as the player did. Press a key or use the mouse to end the
current wait. At the end of the recording, the message log shows "The replay has ended." and you
play on live. Each playback starts from a new `play/` directory in the replay directory, with the
saves, memorials, graveyard and `config/debug.log`.

## When playback stops

At each input, playback compares the turn and the next random number with the recording. When they
are different, playback stops with `Replay stopped at line N of replay.jsonl` and the game goes on
live: the session went another way before line N. Playback also stops, with the cause in the
message, at another terminal size, a line that is not valid, an input where the recording has a
clock value or the reverse, and mouse input from the other client. When the version or the
language of the game differs from the recording, the message names both.

## Attach a replay to a bug report

Attach the replay directory without `play/`. `config/` is a copy of your config directory with your
options, key bindings and `debug.log`. Examine it before you share it.

## Limits

- The recording does not include the game or the mods in the user mod directory. Replays work only
  with the same version, mods, system language and standard library.
- While a session records or plays, the game makes overmaps and the map at the edge of the loaded
  area, searches the overmap and plans monster moves on the main thread, and lights the map on the
  CPU. A bug in that background work or in GPU lighting does not show.
- Paste and input from file do nothing while a session records or plays.
- Curses and tiles play each other's recordings only when they have no mouse input. In tiles, a
  pointer that moves over the window is mouse input. For a tiles recording that plays in curses, set
  the option "Hide mouse cursor" to "Hide" and use only the keyboard.
- Some game code uses the order of memory addresses, which change in each run, or of ids that each
  client assigns. A session that depends on such an order stops in playback.
- A Lua script that reads the system date and time (`date_time`) can make playback stop.
