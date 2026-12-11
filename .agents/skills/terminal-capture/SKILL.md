---
name: terminal-capture
description: Record a before or after capture of the curses build for a PR without a browser, caption it, and link it from the PR body.
---

# Terminal capture

Follow [Recording terminal captures](../../../docs/en/dev/workflow/terminal_capture.md) with these
changes.

## Record

- Put `timeout -k 10s 600` before the game in `asciinema rec -c`. Without it, the game can keep
  running after the terminal closes.

## Captions

- Read the PNG files from `frames` to find the first frame of each player action. Make one scene
  for each action.
- Use the words that the game shows in each caption.
- Make the last scene `red` for the bug or `green` for the fix.
- Encode to a lossless WebP. Encoding can take a few minutes. With lossy WebP, terminal text is
  blurry and the file is often larger.

  ```sh
  just term-capture encode ~/bn-capture/before.gif ~/bn-capture/before.webp --scenes ~/bn-capture/scenes.json --last 80
  ```

- Run `just term-capture frames ~/bn-capture/before.webp ~/bn-capture/check/` and read the frames to check each scene.

## Link the capture

You need a browser to attach a file in GitHub. Push the WebP files to a branch on your fork, for
example `assets/<issue number>`. Put the raw URL in the Testing section of the PR:

```md
![before](https://raw.githubusercontent.com/<you>/Cataclysm-BN/assets/9853/before.webp)
```

To replace a capture, push a new file to the same path. You do not need to edit the PR body. The new
file can take a few minutes to show.
