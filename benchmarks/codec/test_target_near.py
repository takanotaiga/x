#!/usr/bin/env python3
import unittest
from target_near import target


class TestTarget(unittest.TestCase):
    def test_log_midpoint(self):
        x = [{"bytes": 10, "psnr": 50}, {"bytes": 40, "psnr": 54}]
        m = target(x, {"bytes": 25, "psnr": 52}, "psnr")
        self.assertAlmostEqual(m["estimated_x_bytes"], 20)
        self.assertAlmostEqual(m["estimated_delta_pct"], -20)

    def test_flat(self):
        x = [{"bytes": 10, "vmaf": 100}, {"bytes": 40, "vmaf": 100}]
        self.assertEqual(target(x, {"bytes": 25, "vmaf": 100}, "vmaf"),
                         {"status": "no candidate interval"})

    def test_outside(self):
        x = [{"bytes": 10, "psnr": 50}, {"bytes": 40, "psnr": 54}]
        self.assertEqual(target(x, {"bytes": 25, "psnr": 49.9}, "psnr"),
                         {"status": "outside candidate interval"})


if __name__ == "__main__":
    unittest.main()
