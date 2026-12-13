"""Check archived numerical claims against their own measurement records.

These tests cannot replace re-encoding and decoding the source. They catch
transcription errors, unintended profile mixing and stale derived summaries.
"""
import json
import math
from pathlib import Path
import tempfile
import unittest

from combine import check_hash, read_report
from compare import compare
from target import compare_reports
from rd import sha


EVIDENCE = Path(__file__).parent / "evidence"


class TestEvidence(unittest.TestCase):
    def assert_equivalent(self, observed, expected):
        if isinstance(expected, dict):
            self.assertEqual(observed.keys(), expected.keys())
            for key, value in expected.items():
                self.assert_equivalent(observed[key], value)
        elif isinstance(expected, list):
            self.assertEqual(len(observed), len(expected))
            for a, b in zip(observed, expected):
                self.assert_equivalent(a, b)
        elif isinstance(expected, float):
            self.assertTrue(math.isclose(observed, expected, rel_tol=1e-11, abs_tol=1e-10),
                            (observed, expected))
        else:
            self.assertEqual(observed, expected)

    def test_archived_rd_reports(self):
        for path in EVIDENCE.glob("*.json"):
            with self.subTest(report=path.name):
                data = json.loads(path.read_text())
                if path.name == "control-hevc29-plan.json":
                    self.assertEqual((data["encoder"], data["q"]), ("hevc", 29))
                    self.assertEqual([p["q"] for p in data["fixed_hevc"]], [28, 30])
                    self.assertEqual([p["q"] for p in data["fixed_av1"]], [34, 44])
                    for p in data["fixed_hevc"] + data["fixed_av1"]:
                        check_hash(p["encoded_sha256"])
                    for digest in data["fixed_candidates"].values():
                        check_hash(digest)
                    continue
                if "plan_sha256" in data and (path.name == "control-hevc29-4k-all.json" or path.match("targets-gal*-4k-all.json")):
                    self.assertEqual(data["plan_sha256"], sha(EVIDENCE / "control-hevc29-plan.json"))
                if "profile" not in data.get("config", {}):  # external or independent report format
                    continue
                report = read_report(path)
                if "comparison" in data:
                    self.assert_equivalent(data["comparison"], compare(report["points"]))
                if report["config"].get("x_mode") != "refine":
                    continue
                base = read_report(path.with_name(path.name.replace("gal12", "gal11")))
                self.assertEqual(report["config"]["source"], base["config"]["source"])
                self.assertEqual(report["base_codec_sha256"], base["codec_sha256"])
                for p in report["points"]:
                    if p["encoder"] != "x":
                        continue
                    x, = [q for q in base["points"] if (q["encoder"], q["q"]) == ("x", p["q"])]
                    for key in ("encoded_sha256", "bytes", "encode_s"):
                        self.assertEqual(p["base_" + key], x[key])

    def test_exact_tables(self):
        for path in EVIDENCE.glob("exact-table-*.json"):
            with self.subTest(report=path.name):
                doc = json.loads(path.read_text())
                check_hash(doc["source"]["raw_sha256"])
                self.assertTrue({"hevc", "aom", "x264", "vp9", "ffv1"} <= set(doc["controls"]))
                for p in [*doc["controls"].values(), *doc["candidates"].values()]:
                    self.assertTrue(p["lossless"])
                    self.assertEqual(p["decoded_sha256"], doc["source"]["raw_sha256"])
                    check_hash(p.get("encoded_sha256", p.get("file_sha256")))
                    self.assertGreater(p["bytes"], 0)
                    if "packet_bytes" in p:
                        self.assertEqual(p["bytes"], p["packet_bytes"] + p["external_header_bytes"])
                        self.assertGreaterEqual(p["file_bytes"], p["bytes"])
                for x in doc["candidates"].values():
                    check_hash(x["codec_sha256"])
                    deltas = {c: 100 * (x["bytes"] / p["bytes"] - 1) for c, p in doc["controls"].items()}
                    self.assert_equivalent(x["x_rate_delta_pct"], deltas)

    def test_target_points(self):
        for path in EVIDENCE.glob("targets-gal*.json"):
            with self.subTest(report=path.name), tempfile.TemporaryDirectory() as tmp:
                doc = json.loads(path.read_text())
                common = {k: doc[k] for k in ("source", "vmaf_model", "vmaf_sha256")}
                if "plan_sha256" in doc:
                    plan = json.loads((EVIDENCE / "control-hevc29-plan.json").read_text())
                    self.assertEqual(doc["source"], plan["config"]["source"])
                    x = doc["runs"]["x"]
                    label = "GAL" + str(x["config"]["x_version"])
                    self.assertEqual(x["points"][0]["encoded_sha256"], plan["fixed_candidates"][label])
                    for name, key in [("aom", "fixed_av1"), ("hevc", "fixed_hevc")]:
                        rows = doc["runs"][name]["points"]
                        observed = [{"q": r["q"], "encoded_sha256": r["encoded_sha256"]}
                                    for r in rows if not (name == "hevc" and r["q"] == plan["q"])]
                        self.assertEqual(observed, plan[key])
                    endpoint, = json.loads((EVIDENCE / "control-hevc29-4k-all.json").read_text())["points"]
                    self.assertEqual([p for p in doc["runs"]["hevc"]["points"] if p["q"] == 29], [endpoint])
                reports = []
                for i, (encoder, record) in enumerate(doc["runs"].items()):
                    cfg = {**record["config"], **common}
                    self.assertTrue(all(p["encoder"] == encoder for p in record["points"]))
                    row = {"config": cfg, "points": record["points"]}
                    for key in ("codec_sha256", "base_codec_sha256"):
                        if key in cfg:
                            row[key] = cfg.pop(key)
                    report = Path(tmp) / f"run-{i}.json"
                    report.write_text(json.dumps(row, allow_nan=False))
                    reports.append(report)
                regenerated = compare_reports(reports)
                self.assert_equivalent(doc["comparisons"], regenerated["comparisons"])
