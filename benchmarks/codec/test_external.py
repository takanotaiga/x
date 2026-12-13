import unittest

from external import commands


class TestExternalControls(unittest.TestCase):
    def setUp(self):
        self.meta = {"width": 256, "height": 144, "frames": 8, "fps": "30/1"}

    def test_exact_av2(self):
        enc, dec = commands("av2", self.meta, None, "medium", 9, 2, "reference")
        for option in ("--obu", "--i420", "--end-usage=q", "--qp=0", "--lossless=1",
                       "--width=256", "--height=144", "--limit=8", "--input-bit-depth=8", "--bit-depth=8"):
            self.assertIn(option, enc)
        self.assertIn("--output-bit-depth=8", dec)
        with self.assertRaisesRegex(ValueError, "reference decoder"):
            commands("av2", self.meta, 128, "medium", 9, 2, "ffmpeg")

    def test_vvc_is_lossy_and_8bit(self):
        with self.assertRaisesRegex(ValueError, "not an exact"):
            commands("vvc", self.meta, None, "medium", 9, 2, "reference")
        enc, dec = commands("vvc", self.meta, 0, "medium", 9, 2, "ffmpeg")
        self.assertEqual(enc[enc.index("--internal-bitdepth") + 1], "8")
        self.assertEqual(enc[enc.index("-q") + 1], "0")
        self.assertEqual(dec[0], "ffmpeg")
        self.assertIn("yuv420p", dec)
