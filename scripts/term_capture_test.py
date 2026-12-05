# Run in scripts/: PYTHONDONTWRITEBYTECODE=1 uv run --with pillow python -m unittest term_capture_test.py
import json
import tempfile
import unittest
from argparse import Namespace
from pathlib import Path
from unittest import mock

from PIL import Image

from term_capture import encode, load_frames, render


def encode_six_frames(scenes, last, out="out.webp"):
    """Encode 6 frames of 100 ms with frame i colored (40 * i, 0, 0). Return the output format and frames."""
    with tempfile.TemporaryDirectory() as d:
        gif, out, scenes_json = (Path(d) / n for n in ("in.gif", out, "scenes.json"))
        imgs = [Image.new("RGB", (64, 32), (i * 40, 0, 0)) for i in range(6)]
        imgs[0].save(gif, save_all=True, append_images=imgs[1:], duration=100, loop=0)
        scenes_json.write_text(json.dumps(scenes))
        encode(Namespace(input=gif, out=out, scenes=scenes_json, last=last, hold=2000, final_hold=6000,
                         bar_height=34, font_size=17))
        return Image.open(out).format, load_frames(out)


class EncodeTest(unittest.TestCase):
    def test_cuts_frames_outside_the_scenes_and_pauses_at_scene_ends(self):
        """Scenes start at 1 and 3, --last 4: frames 1-4 remain.
        Frame 2 ends scene 1 and gets 2000 ms. Frame 4 is the last one and gets 6000 ms."""
        fmt, out = encode_six_frames([{"start": 1, "caption": "a"}, {"start": 3, "caption": "b", "color": "red"}], 4)
        self.assertEqual(fmt, "WEBP")
        self.assertEqual([d for _, d in out], [100, 2000, 100, 6000])
        self.assertEqual(out[0][0].size, (64, 66))
        self.assertEqual(out[0][0].getpixel((0, 0)), (40, 0, 0))

    def test_sorts_scenes(self):
        """Scenes given as 3, 1 with --last 4: frames 1-4 remain in 2 scenes."""
        _, out = encode_six_frames([{"start": s, "caption": str(s)} for s in (3, 1)], 4)
        self.assertEqual([d for _, d in out], [100, 2000, 100, 6000])

    def test_writes_a_gif_for_a_gif_output(self):
        """Output out.gif with scenes at 1 and 3, --last 4: a GIF with the same frame durations as the WebP."""
        fmt, out = encode_six_frames([{"start": 1, "caption": "a"}, {"start": 3, "caption": "b"}], 4, "out.gif")
        self.assertEqual(fmt, "GIF")
        self.assertEqual([d for _, d in out], [100, 2000, 100, 6000])

    def test_stops_on_a_scene_outside_the_frames_or_two_scenes_on_one_frame(self):
        """Frames are 0-5. Each of these stops the script: start 5 with --last 4, start 6 without --last,
        start -1, and two scenes that start at frame 1."""
        for starts, last in (([5], 4), ([6], None), ([-1], None), ([1, 1], None)):
            with self.subTest(starts=starts, last=last), self.assertRaises(SystemExit):
                encode_six_frames([{"start": s, "caption": "x"} for s in starts], last)


class RenderTest(unittest.TestCase):
    def test_converts_only_a_cast_that_is_not_v2(self):
        """A v2 cast goes to agg directly. A v3 cast goes through `asciinema convert` first."""
        for version, tools in ((2, ["agg"]), (3, ["asciinema", "agg"])):
            with self.subTest(version=version), tempfile.TemporaryDirectory() as d, \
                    mock.patch("term_capture.subprocess.run") as run:
                cast = Path(d) / "in.cast"
                cast.write_text(json.dumps({"version": version}) + "\n")
                render(Namespace(cast=str(cast), out=str(Path(d) / "out.gif")))
                self.assertEqual([c.args[0][0] for c in run.call_args_list], tools)


if __name__ == "__main__":
    unittest.main()
