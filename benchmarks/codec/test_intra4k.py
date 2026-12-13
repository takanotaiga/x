"""Offline I-picture audit only: no source, codecs or derived files needed."""
import copy
import json
from pathlib import Path
import tempfile
import unittest

import intra4k as probe


ROOT = Path(__file__).parent / "evidence"
PLAN = ROOT / probe.PLAN
RESULT = ROOT / probe.RESULT


class TestIntra4K(unittest.TestCase):
    def test_plan_and_result(self):
        self.assertEqual(probe.sha(PLAN), "e56da534dd30d29c47b4a4119ce3cee3c3f01a9c13361868654711ecc8e81d33")
        frozen = json.loads(PLAN.read_text())
        self.assertEqual(frozen["raw_sha256"], "0714b790ba15e1a55564f12de8cb97c60a7bbfb7f4306120ce89d206c8fd49e2")
        self.assertEqual(frozen["frame_index"], 0)
        self.assertEqual(frozen["raw_bytes"], 12_441_600)
        self.assertEqual(frozen["commands"]["GAL7_encode"][-4:], ["3840", "2160", "1", "0"])
        self.assertEqual(frozen["commands"]["VTM_encode"][9:18],
                         ["--TemporalFilter=0", "-wdt", "3840", "-hgt", "2160", "-fr", "30", "-f", "1"])
        probe.verify(ROOT)

    def test_exactly_one_intra_picture(self):
        line = "POC    0 LId:  0 TId: 0 ( IDR_N_LP, I-SLICE, QP 0 )"
        self.assertEqual(probe.check_picture(line), {"picture_count": 1, "poc": 0, "slice_type": "I"})
        for bad in ("", line.replace("I-SLICE", "P-SLICE"), line.replace("0 LId:", "1 LId:"),
                    line + "\n" + line, line + "\nPOC 1 LId: 0 TId: 0"):
            with self.assertRaises(ValueError):
                probe.check_picture(bad)

    def test_failure_has_no_comparison(self):
        doc = json.loads(RESULT.read_text())
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            (work / probe.PLAN).write_bytes(PLAN.read_bytes())
            doc.update(status="incomplete", gal7_vs_vtm_pct=None)
            doc["stages"]["VTM_encode"] = {"status": "timeout"}
            doc["stages"]["VTM_decode"] = {"status": "not_run"}
            probe.write(work / probe.RESULT, doc)
            probe.verify(work)
            doc["gal7_vs_vtm_pct"] = 0
            probe.write(work / probe.RESULT, doc)
            with self.assertRaisesRegex(ValueError, "delta"):
                probe.verify(work)
            doc["stages"]["VTM_decode"] = {"status": "failed"}
            probe.write(work / probe.RESULT, doc)
            with self.assertRaisesRegex(ValueError, "continued"):
                probe.verify(work)

    def test_corruption_rejected(self):
        doc = json.loads(RESULT.read_text())
        with tempfile.TemporaryDirectory() as folder:
            work = Path(folder)
            (work / probe.PLAN).write_bytes(PLAN.read_bytes())
            bad = [("extract", "start_s", 2), ("GAL7_encode", "peak_rss_kib", 0),
                   ("GAL7_decode", "output_sha256", "0" * 64),
                   ("GAL7_decode", "input_stream_sha256", "0" * 64)]
            if doc["status"] == "exact":
                bad += [("VTM_encode", "picture", {"poc": 1}), ("VTM_encode", "output_bytes", 1),
                        ("VTM_decode", "output_sha256", "0" * 64), ("VTM_decode", "wall_s", 3600)]
            for stage, field, value in bad:
                mutated = copy.deepcopy(doc)
                mutated["stages"][stage][field] = value
                probe.write(work / probe.RESULT, mutated)
                with self.assertRaises(ValueError, msg=(stage, field)):
                    probe.verify(work)
            doc["total_wall_s"] = 3601
            probe.write(work / probe.RESULT, doc)
            with self.assertRaisesRegex(ValueError, "watchdog"):
                probe.verify(work)
