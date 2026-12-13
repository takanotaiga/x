import json
from pathlib import Path
import tempfile
import unittest

from combine import combine
from rd import sha


class TestCombine(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        raw = self.folder / "ref.yuv"
        raw.write_bytes(bytes(16 * 16 * 3))
        source = {"frames": 2, "fps": "30/1", "stream": {"time_base": "1/600"},
                  "pts_step": 20, "width": 16, "height": 16,
                  "raw_sha256": sha(raw), "source_sha256": "b" * 64}
        self.cfg = {"source": source, "profile": "slow", "presets": ["slow", 3],
                    "vmaf_model": None, "vmaf_sha256": None, "lossless": True}
        stream = self.folder / "x-0.x"
        stream.write_bytes(bytes(20))
        self.x = {"encoder": "x", "q": 0, "lossless": True, "bytes": 20,
                  "encoded_sha256": sha(stream), "decoded_sha256": sha(raw)}
        self.doc = {"config": self.cfg, "codec_sha256": "a" * 64, "points": [self.x]}
        self.result = self.folder / "results.json"
        self.result.write_text(json.dumps(self.doc))
        self.refs = self.folder / "baselines.json"
        self.refs.write_text(json.dumps({"config": self.cfg, "points": [
            dict(self.x, encoder="aom", bytes=25), dict(self.x, encoder="hevc", bytes=40)]}))

    def test_union_and_raw_integrity(self):
        merged = combine([self.folder, self.refs])
        self.assertEqual(merged["comparison"]["status"], "lossless")
        self.assertEqual(merged["comparison"]["x_rate_delta_pct"]["hevc"], -50.0)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            combine([self.folder, self.result])
        (self.folder / "x-0.x").write_bytes(bytes([1]) * 20)
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
            combine([self.folder])

    def test_reject_different_input_or_failed_decode(self):
        self.cfg["source"]["source_sha256"] = "c" * 64
        self.result.write_text(json.dumps(self.doc))
        with self.assertRaisesRegex(ValueError, "different sources"):
            combine([self.folder, self.refs])
        self.x["decoded_sha256"] = "d" * 64
        self.result.write_text(json.dumps(self.doc))
        with self.assertRaisesRegex(ValueError, "differs from reference"):
            combine([self.folder])

    def test_reject_wrong_fps(self):
        self.cfg["source"]["fps"] = "24/1"
        self.result.write_text(json.dumps(self.doc))
        with self.assertRaisesRegex(ValueError, "cadence"):
            combine([self.folder])
