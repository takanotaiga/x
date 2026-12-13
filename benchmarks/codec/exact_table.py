#!/usr/bin/env python3
"""Compare exact candidate reconstructions with five named reference encoders and optionally AV2 / VTM."""
import argparse
import json
from pathlib import Path

from combine import check_hash, read_report
from extra import options


def assemble(reference, extras, candidates, hevc_version, aom_version, av2=None, vtm=None, vtm_ra=None):
    pair = read_report(reference)
    more = json.loads(extras.read_text())
    cfg = pair["config"]
    source = cfg["source"]
    if not cfg.get("lossless") or not more["config"].get("lossless"):
        raise ValueError("only lossless records are comparable here")
    if source != more["config"]["source"]:
        raise ValueError("different input, interval or sampling")
    controls = {}
    preset, speed = cfg["presets"]
    for p in pair["points"]:
        c = p["encoder"]
        if c == "x":
            continue
        if c in controls:
            raise ValueError("duplicate reference")
        controls[c] = {**p, "version": hevc_version if c == "hevc" else aom_version,
                       "settings": ({"preset": preset, "lossless": 1, "frame_threads": 1,
                                     "pools": "none" if cfg.get("single_thread") else 2}
                                    if c == "hevc" else
                                    {"cpu_used": speed, "crf": 0, "row_mt": 1, "lag_in_frames": cfg.get("aom_lag_frames", 35),
                                     "threads": 1 if cfg.get("single_thread") else 3})}
    for p in more["points"]:
        c = p["encoder"]
        if c not in ("x264", "vp9", "ffv1") or c in controls or p["q"] is not None:
            raise ValueError("unexpected extra reference")
        check_hash(p["file_sha256"])
        if (p["options"] != options(c, None) or not p.get("lossless")
                or p["decoded_sha256"] != source["raw_sha256"]
                or p["packet_bytes"] + p["external_header_bytes"] != p["bytes"]
                or not 0 < p["bytes"] <= p["file_bytes"]):
            raise ValueError("invalid exact extra result or byte accounting")
        controls[c] = {**p, "version": more["versions"][c]}
    if set(controls) != {"hevc", "aom", "x264", "vp9", "ffv1"}:
        raise ValueError("five complete control records are required")
    if av2:
        external = json.loads(Path(av2).read_text())
        cfg2 = external["config"]
        point, = external["points"]
        if (cfg2["source"] != source or not cfg2.get("lossless") or cfg2["encoder"] != "av2"
                or point["encoder"] != "av2" or point["q"] is not None or not point.get("lossless")
                or point["decoded_sha256"] != source["raw_sha256"] or point["bytes"] <= 0
                or "--lossless=1" not in point["encode"]):
            raise ValueError("expected an exact AV2 reference on the same input")
        check_hash(point["encoded_sha256"])
        for name in ("avmenc", "avmdec"):
            check_hash(cfg2["binary_sha256"][name])
        controls["av2"] = {**point, "version": cfg2["encoder_version"],
                           "decoder_version": cfg2["decoder_version"], "tool_sha256": cfg2["binary_sha256"]}
    for key, preset, path in [("vtm", "lowdelay", vtm), ("vtm_ra", "randomaccess", vtm_ra)]:
        if not path:
            continue
        external = json.loads(Path(path).read_text())
        cfg2 = external["config"]
        point, = external["points"]
        encoder_cfg = f"encoder_{preset}_vtm.cfg"
        required = {encoder_cfg, "lossless/lossless.cfg"}
        if (cfg2["source"] != source or not cfg2.get("lossless") or cfg2["encoder"] != "vtm"
                or point["encoder"] != "vtm" or point["q"] is not None or not point.get("lossless")
                or cfg2["preset"] != preset + "_vtm + lossless" or set(cfg2["cfg_sha256"]) != required
                or not required.issubset(point["encode"]) or "--TemporalFilter=0" not in point["encode"]
                or point["decoded_sha256"] != source["raw_sha256"] or point["bytes"] <= 0):
            raise ValueError(f"expected an exact VTM {preset} reference on the same input")
        check_hash(point["encoded_sha256"])
        for name in ("EncoderApp", "DecoderApp"):
            check_hash(cfg2["binary_sha256"][name])
        for digest in cfg2["cfg_sha256"].values():
            check_hash(digest)
        controls[key] = {**point, "version": cfg2["encoder_version"], "preset": cfg2["preset"],
                         "decoder_version": cfg2["decoder_version"], "tool_sha256": cfg2["binary_sha256"],
                         "cfg_sha256": cfg2["cfg_sha256"]}
    rows = {}
    for name, path in candidates:
        doc = read_report(Path(path))
        if name in rows or not doc["config"].get("lossless") or doc["config"]["source"] != source:
            raise ValueError("duplicate candidate, non-exact profile or source mismatch")
        x, = [p for p in doc["points"] if p["encoder"] == "x"]
        rows[name] = {**x, "codec_sha256": doc["codec_sha256"],
                      "x_mode": doc["config"].get("x_mode", "encode"),
                      "x_rate_delta_pct": {c: 100 * (x["bytes"] / p["bytes"] - 1) for c, p in controls.items()}}
        for key in ("cpp_sha256", "global_motion_sha256", "candidate_source_commit"):
            if key in doc:
                rows[name][key] = doc[key]
        if "x_version" in doc["config"]:
            rows[name]["x_version"] = doc["config"]["x_version"]
    return {"source": source, "controls": controls, "candidates": rows,
            "note": "Identical decoded I420 SHA-256 for every point. Negative means fewer compressed bytes. "
                    "X uses the named version independently of reference presets. All size calculations include "
                    "the required codec headers but not IVF or Matroska mux overhead. Timings are informational."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", required=True, type=Path, help="rd.py exact HEVC/AV1 report")
    parser.add_argument("--extra", required=True, type=Path, help="extra.py exact report")
    parser.add_argument("--av2", type=Path, help="optional external.py verified AV2 exact report")
    parser.add_argument("--vtm", type=Path, help="optional verified low-delay VTM lossless report")
    parser.add_argument("--vtm-ra", type=Path, help="optional verified random-access VTM lossless report")
    parser.add_argument("--candidate", action="append", nargs=2, required=True, metavar=("LABEL", "REPORT"))
    parser.add_argument("--hevc-version", required=True, help="version used to measure the reference")
    parser.add_argument("--aom-version", required=True, help="version used to measure the reference")
    a = parser.parse_args()
    result = assemble(a.reference, a.extra, a.candidate, a.hevc_version, a.aom_version, a.av2, a.vtm, a.vtm_ra)
    print(json.dumps(result, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
