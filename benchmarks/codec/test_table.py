import json
from pathlib import Path
import tempfile
import unittest

from exact_table import assemble


class TestTable(unittest.TestCase):
    def test_prefix_and_mismatch(self):
        evidence = Path(__file__).parent / "evidence"
        base = evidence / "lossless-gal2-4k-first8-thorough.json"
        others = evidence / "extra-exact-4k-first8.json"
        if not base.exists() or not others.exists():
            self.skipTest("prefix measurements not installed")
        labels = [("GAL2", base)]
        result = assemble(base, others, labels, "4.1+1-1d117be", "v3.12.1")
        self.assertEqual(len(result["controls"]), 5)
        self.assertAlmostEqual(result["candidates"]["GAL2"]["x_rate_delta_pct"]["vp9"], -49.3678563088)
        with tempfile.TemporaryDirectory() as tmp:
            report = Path(tmp) / "other.json"
            altered = json.loads(others.read_text())
            altered["points"][0]["decoded_sha256"] = "0" * 64
            report.write_text(json.dumps(altered))
            with self.assertRaisesRegex(ValueError, "invalid exact extra"):
                assemble(base, report, labels, "x", "a")
            altered["config"]["source"]["frames"] += 1
            report.write_text(json.dumps(altered))
            with self.assertRaisesRegex(ValueError, "different input"):
                assemble(base, report, labels, "x", "a")

    def test_vtm_random_access_profile_is_not_low_delay(self):
        evidence = Path(__file__).parent / "evidence"
        base = evidence / "lossless-gal2-4k-first8-thorough.json"
        others = evidence / "extra-exact-4k-first8.json"
        if not base.exists() or not others.exists():
            self.skipTest("prefix measurements not installed")
        labels = [("GAL2", base)]
        source = json.loads(base.read_text())["config"]["source"]
        cfg_files = ["encoder_randomaccess_vtm.cfg", "lossless/lossless.cfg"]
        cfg = {"source": source, "encoder": "vtm", "lossless": True, "preset": "randomaccess_vtm + lossless",
               "encoder_version": "24.0", "decoder_version": "24.0",
               "binary_sha256": {k: "1" * 64 for k in ("EncoderApp", "DecoderApp")},
               "cfg_sha256": {k: "2" * 64 for k in cfg_files}}
        point = {"encoder": "vtm", "q": None, "lossless": True, "bytes": 2000,
                 "encoded_sha256": "3" * 64, "decoded_sha256": source["raw_sha256"],
                 "encode": ["EncoderApp", *cfg_files, "--TemporalFilter=0"]}
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "report.json"
            p.write_text(json.dumps({"config": cfg, "points": [point]}))
            d = assemble(base, others, labels, "x", "a", vtm_ra=p)
            self.assertEqual(d["controls"]["vtm_ra"]["preset"], cfg["preset"])
            with self.assertRaisesRegex(ValueError, "VTM lowdelay"):
                assemble(base, others, labels, "x", "a", vtm=p)
            point["decoded_sha256"] = "4" * 64
            p.write_text(json.dumps({"config": cfg, "points": [point]}))
            with self.assertRaisesRegex(ValueError, "VTM randomaccess"):
                assemble(base, others, labels, "x", "a", vtm_ra=p)
