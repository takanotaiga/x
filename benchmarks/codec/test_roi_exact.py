"""Offline checks only: no media, binaries or encoder runs are needed."""
import copy
import json
from pathlib import Path
import tempfile
import unittest

from roi_exact import sha, verify


ROOT = Path(__file__).parent / "evidence"
PLAN = ROOT / "roi-exact-plan.json"
RESULT = ROOT / "roi-exact-results.json"


class TestExactROI(unittest.TestCase):
    def test_locked_study(self):
        self.assertEqual(sha(PLAN), "5fab355f9119b50c2ca49a532fca1c3cefcd5dceb8d4cb2b4b2f6a6f19684874")
        verify(PLAN, RESULT)

    def test_mutations_rejected(self):
        original = json.loads(RESULT.read_text())
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "report.json"
            for field, value in [("decoded_sha256", "0" * 64), ("decoded_bytes", 1), ("encode_s", 1201)]:
                changed = copy.deepcopy(original)
                changed["points"]["GAL7"][field] = value
                path.write_text(json.dumps(changed))
                with self.assertRaises(ValueError):
                    verify(PLAN, path)
            changed = copy.deepcopy(original)
            changed["plan_sha256"] = "0" * 64
            path.write_text(json.dumps(changed))
            with self.assertRaises(ValueError):
                verify(PLAN, path)
