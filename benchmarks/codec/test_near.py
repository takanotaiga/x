import json
import math
from pathlib import Path
import tempfile
import unittest

from combine import combine
from near_audit import audit, dimensions
from rd import encode_command, valid_quantizer


class TestNear(unittest.TestCase):
    def test_every_plane_and_frame(self):
        with tempfile.TemporaryDirectory() as tmp:
            ref = Path(tmp) / "in.yuv"
            dec = Path(tmp) / "out.yuv"
            ref.write_bytes(bytes(12))
            dec.write_bytes(bytes(6) + bytes([0, 0, 1, 0, 2, 1]))
            rec = audit(ref, dec, 2, 2, 2, 2)
            self.assertEqual(rec["frames"][0]["PSNR"], "lossless")
            self.assertEqual(rec["frames"][1]["planes"]["U"]["sse"], 4)
            self.assertEqual(rec["peak"], 2)
            self.assertAlmostEqual(rec["PSNR"], 10 * math.log10(255**2 * 12 / 6))
            with self.assertRaisesRegex(ValueError, "frame 1 U"):
                audit(ref, dec, 2, 2, 2, 1)
            with self.assertRaisesRegex(ValueError, "size"):
                audit(ref, dec, 2, 2, 1, 2)

    def test_header(self):
        with tempfile.TemporaryDirectory() as tmp:
            stream = Path(tmp) / "test.x"
            stream.write_bytes(b"GAL\x06" + bytes([32, 0, 64, 0, 0, 1, 0, 2]) + bytes(4))
            self.assertEqual(dimensions(stream), (32, 64, 256, 2))
            stream.write_bytes(b"GAL\x08" + bytes([32, 0, 64, 0, 0, 1, 0, 2]) + bytes(4))
            self.assertEqual(dimensions(stream), (32, 64, 256, 2))
            stream.write_bytes(b"GAL\x04" + bytes(12))
            with self.assertRaisesRegex(ValueError, "GAL6"):
                dimensions(stream)

    def test_reject_false_audit(self):
        with tempfile.TemporaryDirectory() as tmp:
            report = Path(tmp) / "report.json"
            src = {"raw_sha256": "0" * 64, "source_sha256": "1" * 64, "width": 16, "height": 16, "frames": 1}
            cfg = {"source": src, "profile": "slow", "presets": ["slow", 3],
                   "x_mode": "encode-near", "vmaf_model": None}
            psnr = 10 * math.log10(255**2 * 384)
            frame = {"frame": 0, "sse": 1, "peak": 1, "PSNR": psnr}
            point = {"encoder": "x", "bytes": 100, "q": 1, "encoded_sha256": "2" * 64,
                     "decoded_sha256": "3" * 64, "frame_audit": [frame], "peak_absolute_sample_error": 1,
                     "ssim": .99, "ssim_y": .99, "psnr_y": 70.0, "psnr": psnr}
            doc = {"config": cfg, "codec_sha256": "4" * 64, "points": [point]}
            report.write_text(json.dumps(doc))
            self.assertEqual(combine([report])["comparison"]["status"], "incomplete")
            frame["peak"] = 2
            report.write_text(json.dumps(doc))
            with self.assertRaisesRegex(ValueError, "frame audit"):
                combine([report])
            frame.update(peak=1, sse=2)
            report.write_text(json.dumps(doc))
            with self.assertRaisesRegex(ValueError, "SSE"):
                combine([report])

    def test_mix_commands(self):
        meta = {"width": 64, "height": 64, "fps": "30/1", "frames": 8}
        args = (meta, "in", "out", "slow", "codec")
        self.assertEqual(encode_command("x", 0, *args, lossless=True, mix=True)[1], "encode-mix")
        self.assertEqual(encode_command("x", 1, *args, near=True, mix=True)[1], "encode-near-mix")
        with self.assertRaisesRegex(ValueError, "mix requires"):
            encode_command("x", 1, *args, mix=True)

    def test_partition_is_explicit_and_separate(self):
        meta = {"width": 64, "height": 64, "fps": "30/1", "frames": 8}
        args = (meta, "in", "out", "slow", "codec")
        self.assertEqual(encode_command("x", 24, *args, partition=True)[1], "encode-rd")
        self.assertEqual(encode_command("x", 24, *args)[1], "encode")
        for flag in ("lossless", "near", "mix"):
            with self.assertRaisesRegex(ValueError, "partition search"):
                encode_command("x", 24, *args, partition=True, **{flag: True})

    def test_compact_is_explicit_and_exact(self):
        meta = {"width": 64, "height": 64, "fps": "30/1", "frames": 8}
        args = (meta, "in", "out", "slow", "codec")
        self.assertEqual(encode_command("x", 0, *args, lossless=True, compact=True)[1], "encode-compact")
        with self.assertRaisesRegex(ValueError, "compact requires"):
            encode_command("x", 1, *args, compact=True)
        with self.assertRaisesRegex(ValueError, "compact requires"):
            encode_command("x", 0, *args, lossless=True, mix=True, compact=True)

    def test_best_selects_only_lossless_bitstreams(self):
        meta = {"width": 64, "height": 64, "fps": "30/1", "frames": 8}
        args = (meta, "in", "out", "slow", "codec")
        self.assertEqual(encode_command("x", 0, *args, lossless=True, best=True)[1], "encode-best")
        with self.assertRaisesRegex(ValueError, "best requires"):
            encode_command("x", 1, *args, best=True)
        for flag in ("mix", "near", "compact", "partition"):
            with self.assertRaisesRegex(ValueError, "best requires"):
                encode_command("x", 0, *args, best=True, lossless=True, **{flag: True})
        with tempfile.TemporaryDirectory() as tmp:
            report = Path(tmp) / "report.json"
            src = {"raw_sha256": "0" * 64, "source_sha256": "1" * 64, "width": 16, "height": 16, "frames": 1}
            cfg = {"source": src, "profile": "slow", "presets": ["slow", 3], "lossless": True,
                   "x_mode": "encode-best", "vmaf_model": None}
            point = {"encoder": "x", "bytes": 100, "q": 0, "encoded_sha256": "2" * 64,
                     "decoded_sha256": "0" * 64, "lossless": True, "selected_version": 10}
            data = {"config": cfg, "codec_sha256": "4" * 64, "points": [point]}
            report.write_text(json.dumps(data))
            self.assertEqual(combine([report])["points"][0]["selected_version"], 10)
            point["selected_version"] = 9
            report.write_text(json.dumps(data))
            with self.assertRaisesRegex(ValueError, "selection"):
                combine([report])

    def test_superblock_mode_is_explicit_and_separate(self):
        meta = {"width": 64, "height": 64, "fps": "30/1", "frames": 8}
        args = (meta, "in", "out", "slow", "codec")
        self.assertEqual(encode_command("x", 24, *args, superblock=True)[1], "encode-super")
        for flag in ("lossless", "near", "mix", "partition", "compact", "best"):
            with self.assertRaisesRegex(ValueError, "superblock search"):
                encode_command("x", 24, *args, superblock=True, **{flag: True})

    def test_bound_and_flags(self):
        self.assertTrue(valid_quantizer("x", 16, near=True))
        self.assertFalse(valid_quantizer("x", 17, near=True))
        self.assertTrue(valid_quantizer("x", 17))
        self.assertTrue(valid_quantizer("hevc", 0))
        self.assertFalse(valid_quantizer("aom", 0))
        self.assertTrue(valid_quantizer("aom", 0, lossless=True))
        meta = {"width": 64, "height": 64, "fps": "30/1", "frames": 8}
        args = (meta, "in", "out", "slow", "codec")
        self.assertEqual(encode_command("x", 2, *args, near=True)[1], "encode-near")
        self.assertEqual(encode_command("x", 2, *args)[1], "encode")
        hevc = encode_command("hevc", 0, *args, single_thread=True)
        self.assertIn("-crf", hevc)
        self.assertIn("pools=none:frame-threads=1:log-level=error:info=0", hevc)
        self.assertNotIn("-crf", encode_command("hevc", 0, *args, lossless=True))
        av1 = encode_command("aom", 1, *args, single_thread=True)
        self.assertIn("-threads 1 -cpu-used 3", " ".join(map(str, av1)))
        self.assertEqual(av1[av1.index("-lag-in-frames") + 1], "35")
        constrained = encode_command("aom", 34, *args, single_thread=True, aom_lag=16)
        self.assertEqual(constrained[constrained.index("-lag-in-frames") + 1], "16")
