import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from extra import options


class TestOtherControls(unittest.TestCase):
    def test_distinct_rate_modes(self):
        self.assertIn("-qp", options("x264", None))
        self.assertIn("-lossless", options("vp9", None))
        for codec in ("x264", "vp9"):
            self.assertIn("-crf", options(codec, 1))
            self.assertNotIn("-lossless", options(codec, 1))
        with self.assertRaises(ValueError):
            options("ffv1", 10)

    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "FFmpeg not installed")
    def test_decode_and_packet_accounting(self):
        encoders = subprocess.check_output(["ffmpeg", "-hide_banner", "-encoders"], text=True)
        if any(c not in encoders for c in ("libx264", "libvpx-vp9", "ffv1")):
            self.skipTest("missing optional FFmpeg encoders")
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "source.mkv"
            subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=s=96x64:r=25",
                            "-frames:v", "6", "-c:v", "ffv1", src], check=True)
            runner = [sys.executable, str(Path(__file__).with_name("extra.py")), src]
            exact, lossy = Path(tmp) / "exact", Path(tmp) / "lossy"
            for _ in range(2):
                subprocess.run([*runner, exact, "--lossless"], check=True, stdout=subprocess.DEVNULL)
            doc = json.loads((exact / "extra.json").read_text())
            self.assertEqual(len(doc["points"]), 3)
            for p in doc["points"]:
                self.assertEqual(p["decoded_sha256"], doc["config"]["source"]["raw_sha256"])
                self.assertEqual(p["bytes"], p["packet_bytes"] + p["external_header_bytes"])
                self.assertLessEqual(p["bytes"], p["file_bytes"])
                if p["encoder"] == "vp9":
                    self.assertEqual(p["file_bytes"] - p["bytes"], 32 + 12 * p["packets"])
                if p["encoder"] == "ffv1":
                    self.assertGreater(p["external_header_bytes"], 0)
            subprocess.run([*runner, lossy, "--codecs", "x264", "vp9", "--x264", "25", "--vp9", "32"],
                           check=True, stdout=subprocess.DEVNULL)
            doc = json.loads((lossy / "extra.json").read_text())
            self.assertEqual(len(doc["points"]), 2)
            for p in doc["points"]:
                self.assertGreater(p["psnr"], 0)
                self.assertLess(p["ssim"], 1)
