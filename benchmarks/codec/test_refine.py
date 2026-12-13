import tempfile
from pathlib import Path
import unittest

from combine import read_report
from rd import put, sha
from refine import verified_base


class TestRefine(unittest.TestCase):
    def test_wrong_interval_and_base(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            raw = root / "ref.yuv"
            stream = root / "x-24.x"
            raw.write_bytes(bytes(384))
            stream.write_bytes(b"GAL\x0b" + bytes([16, 0, 16, 0, 1, 0, 0, 24]) + bytes(4))
            source = {"width": 16, "height": 16, "frames": 1, "first_timestamp": 0,
                      "source_sha256": "1" * 64, "raw_sha256": sha(raw)}
            cfg = {"source": source, "profile": "slow", "presets": ["slow", 3], "vmaf_model": None,
                   "x_mode": "encode-super", "x_version": 11}
            point = {"encoder": "x", "q": 24, "bytes": 16, "encoded_sha256": sha(stream),
                     "decoded_sha256": "3" * 64, "psnr": 40, "psnr_y": 39, "ssim": .98, "ssim_y": .97}
            doc = {"config": cfg, "codec_sha256": "2" * 64, "points": [point]}
            put(root / "results.json", doc)
            put(root / "source.json", source)
            self.assertEqual(verified_base(root)[1], [point])
            put(root / "source.json", {**source, "first_timestamp": 3000})
            with self.assertRaisesRegex(ValueError, "wrong interval"):
                verified_base(root)
            put(root / "source.json", source)
            raw.write_bytes(bytes([1]) * 384)
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch: ref"):
                verified_base(root)
            raw.write_bytes(bytes(384))
            stream.write_bytes(stream.read_bytes()[:-1] + b"X")
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch: x-24"):
                verified_base(root)
            stream.write_bytes(b"GAL\x09" + stream.read_bytes()[4:])
            point["encoded_sha256"] = sha(stream)
            put(root / "results.json", doc)
            with self.assertRaisesRegex(ValueError, "header mismatch"):
                verified_base(root)
            cfg.update(x_mode="refine", x_version=12)
            doc["base_codec_sha256"] = "6" * 64
            point.update(base_encoded_sha256="7" * 64, base_bytes=16, base_encode_s=1, refine_s=1, encode_s=1)
            put(root / "results.json", doc)
            with self.assertRaisesRegex(ValueError, "two-stage"):
                read_report(root / "results.json")
