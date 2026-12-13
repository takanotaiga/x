#!/usr/bin/env python3
import unittest

from pairwise_near import compare_metric, options, pairwise


class TestPairwise(unittest.TestCase):
    def setUp(self):
        cfg = {"source": {"raw_sha256": "a" * 64}, "vmaf_model": None,
               "vmaf_sha256": None, "single_thread": True}
        self.near = {
            "config": dict(cfg, x_mode="encode-near", profile="slow", presets=["slow", 3]),
            "points": [{"encoder": "x", "q": 1, "bytes": 50, "psnr": 55, "ssim": .99},
                       {"encoder": "x", "q": 2, "bytes": 25, "psnr": 50, "ssim": .95}]}
        self.extra = {
            "config": cfg,
            "points": [{"encoder": "vp9", "q": 1, "bytes": 100, "psnr": 55,
                        "ssim": .99, "options": options("vp9", 1)},
                       {"encoder": "vp9", "q": 3, "bytes": 50, "psnr": 50,
                        "ssim": .95, "options": options("vp9", 3)}]}

    def test_rate(self):
        cmp = pairwise(self.near, self.extra)["comparisons"]["vp9"]
        self.assertAlmostEqual(cmp["psnr"]["x_rate_delta_pct"], -50.0)
        self.assertAlmostEqual(cmp["ssim"]["x_rate_delta_pct"], -50.0)

    def test_no_extrapolation(self):
        x, r = self.near["points"], self.extra["points"]
        self.assertEqual(compare_metric(x, r[:1], "ssim"), {"status": "no shared interval"})
        self.assertEqual(compare_metric(x[:1], r, "psnr"), {"status": "no shared interval"})

    def test_no_mixing(self):
        self.extra["config"]["source"] = {"raw_sha256": "b" * 64}
        with self.assertRaises(ValueError):
            pairwise(self.near, self.extra)

    def test_changed_preset(self):
        self.extra["points"][0]["options"] = []
        with self.assertRaises(ValueError):
            pairwise(self.near, self.extra)


if __name__ == "__main__":
    unittest.main()
