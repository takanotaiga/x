"""Offline checks of frozen settings, exactness, guards, and reported rate deltas."""
import copy
import json
from pathlib import Path
import tempfile
import unittest

import roi_exact as first
from roi_spacetime import deltas, sha, verify


ROOT = Path(__file__).parent / "evidence"
PLAN = ROOT / "roi-spacetime-plan.json"
RESULT = ROOT / "roi-spacetime-results.json"


class TestSpaceTimeROI(unittest.TestCase):
    def setUp(self):
        self.plan = json.loads(PLAN.read_text())
        self.result = json.loads(RESULT.read_text())

    def test_predeclared_study(self):
        self.assertEqual(sha(PLAN), "e8ceb900465e28f047022784d6f0457bdfd4331859a36eeb236e8b7883e07851")
        self.assertEqual(self.plan["raw_sha256"], "61a5a6a2129e2925a5ccb43d9f6029734145191557f8e8cf10d1ce4aad39cd67")
        self.assertEqual(self.plan["frame_indices"], list(range(48, 56)))
        self.assertEqual(self.plan["crop_xywh"], [832, 576, 512, 288])
        self.assertEqual(self.plan["raw_bytes"], 1_769_472)
        self.assertIn("trim=start_frame=48:end_frame=56,setpts=PTS-STARTPTS,"
                      "crop=512:288:832:576,format=yuv420p", self.plan["extract"])
        verify(PLAN, RESULT)

    def test_profiles_not_retuned(self):
        rollback = {"512": "256", "288": "144", "--width=512": "--width=256", "--height=288": "--height=144"}
        profiles = self.plan["modes"]
        for mode in profiles.values():
            mode["encode"] = [rollback.get(arg, arg) for arg in mode["encode"]]
        self.assertEqual(profiles, first.MODES)
        self.assertEqual(self.plan["binary_and_configuration_sha256"], first.PINNED)

    def test_forged_crop_and_profile(self):
        with tempfile.TemporaryDirectory() as directory:
            manifest = Path(directory) / "plan.json"
            report = Path(directory) / "report.json"
            for field, value in [("crop_xywh", [832, 578, 512, 288]), ("frame_indices", list(range(47, 55))),
                                 ("modes", first.MODES)]:
                forged = {**self.plan, field: value}
                manifest.write_text(json.dumps(forged))
                report.write_text(json.dumps({**self.result, "plan_sha256": sha(manifest)}))
                with self.assertRaisesRegex(ValueError, "plan changed"):
                    verify(manifest, report)

    def test_partial_and_invalid_reports(self):
        with tempfile.TemporaryDirectory() as directory:
            report = Path(directory) / "report.json"
            for field, value in [("decoded_sha256", "0" * 64), ("decoded_bytes", 1), ("encode_s", 1201),
                                 ("guard", {"idle_fraction": 1.0, "available_bytes": 6 * 1024**3})]:
                changed = copy.deepcopy(self.result)
                changed["points"]["GAL7"][field] = value
                report.write_text(json.dumps(changed))
                with self.assertRaises(ValueError):
                    verify(PLAN, report)
            if self.result["points"]["VTM"]["status"] == "exact":
                changed = copy.deepcopy(self.result)
                changed["points"]["VTM"]["recon_sha256"] = "0" * 64
                report.write_text(json.dumps(changed))
                with self.assertRaisesRegex(ValueError, "reconstruction"):
                    verify(PLAN, report)
            partial = copy.deepcopy(self.result)
            partial["points"].update(VTM={"status": "timeout"}, AV2={"status": "not_run"}, GAL10={"status": "not_run"})
            partial["rate_delta_pct"] = deltas(partial["points"])
            self.assertEqual(partial["rate_delta_pct"], {"GAL7": {}})
            report.write_text(json.dumps(partial))
            verify(PLAN, report)
            partial["points"]["GAL10"] = {"status": "exact"}
            report.write_text(json.dumps(partial))
            with self.assertRaisesRegex(ValueError, "attempt after failure"):
                verify(PLAN, report)
            changed = copy.deepcopy(self.result)
            changed["rate_delta_pct"]["GAL7"]["VTM"] = 100
            report.write_text(json.dumps(changed))
            with self.assertRaisesRegex(ValueError, "deltas"):
                verify(PLAN, report)
