import json
from pathlib import Path
import tempfile
import unittest

from target import compare_reports, dominates, match


class TestTarget(unittest.TestCase):
    def test_interpolation_and_bounds(self):
        p = {"bytes": 100, "psnr": 40}
        low = {"bytes": 50, "psnr": 39}
        high = {"bytes": 200, "psnr": 41}
        self.assertEqual(match(p, [low], "psnr")["status"], "unbracketed")
        self.assertEqual(match(p, [p], "psnr")["status"], "measured")
        result = match(p, [high, low], "psnr")
        self.assertEqual(result["status"], "interpolated")
        self.assertAlmostEqual(result["control_bytes"], 100)
        # A larger dominated point cannot extend the frontier in quality.
        self.assertEqual(match(low, [high, {**low, "bytes": 250}], "psnr")["status"], "unbracketed")

    def test_dominance_is_joint(self):
        a = {"bytes": 100, "psnr": 40, "ssim": .99}
        metrics = ["psnr", "ssim"]
        self.assertFalse(dominates(a, a, metrics))
        self.assertTrue(dominates(a, {**a, "bytes": 101}, metrics))
        self.assertFalse(dominates(a, {**a, "bytes": 102, "ssim": .991}, metrics))

    def test_profiles_may_differ_only_across_encoders(self):
        src = {"raw_sha256": "0" * 64, "source_sha256": "1" * 64, "frames": 1, "width": 16, "height": 16}
        cfg = {"source": src, "vmaf_model": None, "profile": "slow", "presets": ["slow", 3]}
        point = {"encoder": "x", "q": 24, "bytes": 120, "encoded_sha256": "2" * 64, "decoded_sha256": "3" * 64,
                 "psnr": 40.0, "psnr_y": 39.0, "ssim": .98, "ssim_y": .975}
        with tempfile.TemporaryDirectory() as tmp:
            def report(name, config, p):
                path = Path(tmp) / name
                path.write_text(json.dumps({"config": config, "codec_sha256": "4" * 64, "points": [p]}))
                return path
            x = report("x", {**cfg, "x_mode": "encode-rd", "x_version": 9}, point)
            ref = {**point, "encoder": "aom", "bytes": 110, "q": 34}
            a = report("a", {**cfg, "single_thread": True, "aom_lag_frames": 16}, ref)
            data = compare_reports([x, a])
            self.assertEqual(data["comparisons"][0]["controls"]["aom"]["control_q_dominating_x"], [34])
            with self.assertRaisesRegex(ValueError, "mixed settings"):
                compare_reports([x, a, report("more", cfg, {**ref, "q": 40})])
            with self.assertRaisesRegex(ValueError, "duplicate"):
                compare_reports([x, a, a])
            with self.assertRaisesRegex(ValueError, "different source"):
                compare_reports([x, report("alt", {**cfg, "source": {**src, "width": 20}}, ref)])
