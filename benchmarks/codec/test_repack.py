import json
from pathlib import Path
import tempfile
import unittest

from combine import read_report
from repack import packed_point


class TestRepack(unittest.TestCase):
    def test_preserve_recovered_bytes_and_decoded_digest(self):
        src = {"width": 16, "height": 16, "frames": 1, "raw_sha256": "f" * 64, "source_sha256": "e" * 64}
        base = {"q": 24, "bytes": 270, "encoded_sha256": "1" * 64, "decoded_sha256": "2" * 64,
                "encode_s": 3.4, "psnr": 38.4, "psnr_y": 37.0, "ssim": .96, "ssim_y": .95}
        with self.assertRaisesRegex(ValueError, "changed"):
            packed_point(base, 240, "3" * 64, "4" * 64, "1" * 64, .1, .2, .3)
        with self.assertRaisesRegex(ValueError, "changed"):
            packed_point(base, 240, "3" * 64, "2" * 64, "4" * 64, .1, .2, .3)
        p = packed_point(base, 240, "3" * 64, "2" * 64, "1" * 64, .1, .2, .3)
        self.assertEqual(p["encode_s"], 3.5)
        self.assertEqual(p["bytes"], 240)
        self.assertEqual(p["psnr"], base["psnr"])
        cfg = {"source": src, "profile": "slow", "presets": ["slow", 3], "base_version": 12,
               "vmaf_model": None, "x_mode": "repack", "x_version": 14}
        report = {"config": cfg, "points": [p], "codec_sha256": "4" * 64, "base_codec_sha256": "5" * 64}
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "record.json"
            path.write_text(json.dumps(report))
            self.assertEqual(read_report(path), report)
            cfg["base_version"] = 11
            path.write_text(json.dumps(report))
            with self.assertRaisesRegex(ValueError, "mode/version"):
                read_report(path)
            cfg["base_version"] = 12
            p["recovered_sha256"] = "6" * 64
            path.write_text(json.dumps(report))
            with self.assertRaisesRegex(ValueError, "preserve"):
                read_report(path)
