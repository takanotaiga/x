"""Run: python3 -m unittest discover -s benchmarks/codec -v"""
import json
import math
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from compare import compare, estimate, frontier
from rd import quality


class TestRateComparison(unittest.TestCase):
    def setUp(self):
        self.points = [{"encoder": c, "bytes": n * factor, "q": q, "psnr": float(s), "ssim": s / 50}
                       for c, factor in (("x", 2), ("aom", 4), ("hevc", 1))
                       for q, n, s in [(4, 400, 40), (20, 100, 20)]]

    def test_frontier_discards_dominated(self):
        pts = self.points + [dict(self.points[0], bytes=1000, psnr=15.0)]
        cv = frontier(pts, "psnr")
        self.assertEqual(cv, [(20.0, 100), (40.0, 400)])
        self.assertAlmostEqual(estimate(cv, 30.0), 200)
        with self.assertRaises(ValueError):
            estimate(cv, 19.9)

    def test_shared_support(self):
        result = compare(self.points)
        for metric in ("psnr", "ssim"):
            delta = result["metrics"][metric]["x_rate_delta_pct"]
            self.assertAlmostEqual(delta["aom"], -50.0)
            self.assertAlmostEqual(delta["hevc"], 100.0)
        self.points[0]["psnr"] = 10.0
        self.assertEqual(compare(self.points)["metrics"]["psnr"]["status"], "no common interval")
        self.assertEqual(compare(self.points[2:])["status"], "incomplete")
        self.points[2]["vmaf"] = 60
        with self.assertRaises(ValueError):
            compare(self.points)

    def test_reject_invalid_decoded_size(self):
        with tempfile.TemporaryDirectory() as tmp:
            a = Path(tmp) / "source"
            a.write_bytes(b"abc")
            b = Path(tmp) / "test"
            b.write_bytes(b"ab")
            with self.assertRaisesRegex(ValueError, "frame count"):
                quality({}, a, b, None, None)

    def test_lossless(self):
        pts = [dict(p, lossless=True, decoded_sha256="common") for p in self.points[::2]]
        result = compare(pts)
        self.assertEqual(result["status"], "lossless")
        self.assertEqual(result["x_rate_delta_pct"]["aom"], -50.0)
        pts[0]["decoded_sha256"] = "other"
        with self.assertRaises(ValueError):
            compare(pts)

    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"), "FFmpeg not installed")
    def test_ffmpeg_roundtrips(self):
        """Smoke tests require both FFmpeg reference encoders."""
        with tempfile.TemporaryDirectory() as tmp:
            mov = Path(tmp) / "test.mkv"
            subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=s=96x64:r=25",
                            "-frames:v", "6", "-c:v", "ffv1", str(mov)], check=True)
            for lossless in (False, True):
                out = Path(tmp) / str(lossless)
                command = [sys.executable, str(Path(__file__).with_name("rd.py")), str(mov),
                           str(out), "--profile", "probe", "--only", "hevc", "aom",
                           "--hevc", "28", "--aom", "34"]
                if lossless:
                    command.append("--lossless")
                for _ in range(2):
                    subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
                data = json.loads((out / "results.json").read_text())
                self.assertEqual(len(data["points"]), 2)
                for p in data["points"]:
                    self.assertGreater(p["bytes"], 0)
                    if lossless:
                        self.assertEqual(p["decoded_sha256"], data["config"]["source"]["raw_sha256"])
                    else:
                        self.assertTrue(math.isfinite(p["psnr"]))
                        self.assertTrue(0 < p["ssim"] < 1)

