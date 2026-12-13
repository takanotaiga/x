"""Offline checks of the two-picture decision, guard, and evidence."""
import copy
import json
from pathlib import Path
import tempfile
import unittest

import inter4k as probe


ROOT = Path(__file__).parent / "evidence"
PLAN = ROOT / probe.PLAN
RESULT = ROOT / probe.RESULT


class TestInter4K(unittest.TestCase):
    def test_plan_only(self):
        self.assertEqual(probe.sha(PLAN), "208e68ed6a957c16d5bfc15964ac814bb3b9e65837ebc22f0d77433608ee6146")
        frozen = json.loads(PLAN.read_text())
        self.assertEqual(frozen, probe.plan(frozen["raw_sha256"], frozen["frame_sha256"]))
        self.assertEqual(frozen["raw_bytes"], 24_883_200)
        self.assertEqual(frozen["frame_indices"], [0, 1])
        self.assertEqual(frozen["raw_sha256"], "58d46a0a437cb99376a482aea291ddf889e12e9ce1fcdb1ffa0ef92ecfbbeb40")
        self.assertEqual(frozen["frame_sha256"][0], probe.FRAME0_SHA)
        self.assertEqual(frozen["frame_sha256"][1], "4781b06be82a8fe4505c92efb318ec2cd11ea392435e9d22f1a5c986a42b70ac")
        self.assertEqual(frozen["commands"]["GAL7_encode"][-4:], ["3840", "2160", "2", "0"])
        self.assertEqual(frozen["commands"]["VTM_encode"][9:18],
                         ["--TemporalFilter=0", "-wdt", "3840", "-hgt", "2160", "-fr", "30", "-f", "2"])

    def test_reference_gate(self):
        i = "POC    0 LId:  0 TId: 0 ( IDR_N_LP, I-SLICE, QP 0 ) [ET 60 ] [L0] [L1]"
        b = "POC    1 LId:  0 TId: 0 ( TRAIL, b-SLICE, QP  0 ) [DT 0.1] [L0 0c] [L1 0]"
        self.assertEqual(probe.pictures(i + "\n" + b)[1], {"poc": 1, "slice_type": "B", "L0": [0], "L1": [0]})
        p = b.replace("b-SLICE", "P-SLICE").replace("[L1 0]", "[L1]")
        self.assertEqual(probe.pictures(i + "\n" + p)[1], {"poc": 1, "slice_type": "P", "L0": [0], "L1": []})
        for bad in (i, i + "\n" + b + "\n" + b, b + "\n" + i,
                    i + "\n" + b.replace("b-SLICE", "I-SLICE"),
                    i + "\n" + b.replace(" 0c]", "]").replace("L1 0", "L1"),
                    i + "\n" + b.replace("0c", "-1"), i + "\n" + b.replace("0c", "1c"),
                    i + "\n" + b.replace("[L1 0]", ""), i + "\n" + b.replace("1 LId", "2 LId")):
            with self.assertRaises(ValueError):
                probe.pictures(bad)

    def test_evidence(self):
        probe.verify(ROOT)
        doc = json.loads(RESULT.read_text())
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            (work / probe.PLAN).write_bytes(PLAN.read_bytes())
            bad = [("extract", "start_s", 2), ("GAL7_encode", "peak_rss_kib", 0),
                   ("GAL7_decode", "output_sha256", "0" * 64),
                   ("GAL7_decode", "output_frame_sha256", [probe.FRAME0_SHA] * 2),
                   ("GAL7_decode", "input_stream_sha256", "0" * 64)]
            if doc["status"] == "exact":
                bad += [("VTM_encode", "pictures", []), ("VTM_encode", "output_bytes", 1),
                        ("VTM_decode", "output_frame_sha256", [probe.FRAME0_SHA] * 2),
                        ("VTM_decode", "wall_s", 7200)]
            for stage, field, value in bad:
                mutated = copy.deepcopy(doc)
                mutated["stages"][stage][field] = value
                probe.write(work / probe.RESULT, mutated)
                with self.assertRaises(ValueError, msg=(stage, field)):
                    probe.verify(work)
            doc["total_wall_s"] = 7201
            probe.write(work / probe.RESULT, doc)
            with self.assertRaisesRegex(ValueError, "watchdog"):
                probe.verify(work)

    def test_incomplete_has_no_rate_or_sizes(self):
        doc = json.loads(RESULT.read_text())
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            (work / probe.PLAN).write_bytes(PLAN.read_bytes())
            doc.update(status="incomplete", gal7_vs_vtm_pct=None)
            doc["stages"]["VTM_encode"] = {"status": "timeout"}
            doc["stages"]["VTM_decode"] = {"status": "not_run"}
            doc["stages"]["GAL7_encode"].pop("stream_bytes", None)
            probe.write(work / probe.RESULT, doc)
            probe.verify(work)
            doc["stages"]["GAL7_encode"]["stream_bytes"] = 100
            probe.write(work / probe.RESULT, doc)
            with self.assertRaisesRegex(ValueError, "size on incomplete"):
                probe.verify(work)
            del doc["stages"]["GAL7_encode"]["stream_bytes"]
            doc["gal7_vs_vtm_pct"] = 0.0
            probe.write(work / probe.RESULT, doc)
            with self.assertRaisesRegex(ValueError, "delta"):
                probe.verify(work)
            doc["stages"]["VTM_decode"] = {"status": "failed"}
            probe.write(work / probe.RESULT, doc)
            with self.assertRaisesRegex(ValueError, "continued"):
                probe.verify(work)
