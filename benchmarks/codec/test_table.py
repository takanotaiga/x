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
