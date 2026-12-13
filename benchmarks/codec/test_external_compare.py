import json
from pathlib import Path
import unittest

from combine import read_report
from external_compare import compare_external


class TestExternalCompare(unittest.TestCase):
    def test_matched_crop(self):
        root = Path(__file__).parent / "evidence"
        x, r = root / "near-gal8-center-9.json", root / "external-vvc-center-9.json"
        if not x.exists() or not r.exists():
            self.skipTest("archived VVC crop not installed")
        candidate, reference = read_report(x), json.loads(r.read_text())
        result = compare_external(candidate, reference)
        self.assertEqual(result["metrics"]["vmaf"]["status"], "no shared interval")
        self.assertNotIn("x_rate_delta_pct", result["metrics"]["vmaf"])
        self.assertIn(8, [v["reference_q"] for v in result["measured_pairs"]])
        reference["config"]["source"]["width"] += 2
        with self.assertRaisesRegex(ValueError, "mismatch in source"):
            compare_external(candidate, reference)
