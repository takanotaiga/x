"""Aggregate-only arithmetic. No source or coded video is opened."""
import hashlib
import json
import math
from pathlib import Path

root = Path(__file__).resolve().parents[1]


def check(ok):
    if not ok:
        raise ValueError("C2 aggregate mismatch")


def read(path, expected):
    b = (root/path).read_bytes()
    check(hashlib.sha256(b).hexdigest() == expected)
    return b.decode()


d1 = read("phrase-screen/stats.txt",
          "1420d930e1aacd84f964c1d2b10c7e359ea49c278399d50a18b283aff4d25247")
l1 = json.loads(read("lapped-screen/results.json",
                    "59971c3666659b21bc8ca6720df5d1e5948923ee927f1235277dd441633ecbb0"))
native = json.loads(read("chroma-stream/native-cqa.json",
                        "73599ed0b95bbba68567f58a920c461289af651c0f58efb78c192f147e103882"))
d = json.loads((root/"phrase-screen/protocol.json").read_text())
l = json.loads((root/"lapped-screen/protocol.json").read_text())
check(d["coded_sha256"] == l["coded_sha256"] ==
      "c42e8b377351dfad07fc758b1b6de831978871bd7301d08e96dc6fa1b8fdc100")
check(d["bytes"] == l["bytes"] == 311810)
total = 8*d["bytes"]
rows = [r.split() for r in d1.splitlines()]


def family(bases):
    r = [v for v in rows if int(v[0]) in bases]
    check(len(r) == 4*len(bases))
    return (sum(int(v[2]) for v in r), math.fsum(float(v[7]) for v in r),
            math.fsum(float(w) for v in r for w in v[7:10]))


small, presence, uv8 = family([1800, 2600])
mixed, _, cost16 = family(range(6200, 12600, 800))
large, _, _ = family(range(15000, 21400, 800))
y16 = l1["eligibility"]["by_mode"]["3"]
uv16 = cost16-y16["bits"]
groups16 = mixed-4*y16["tiles"]
check(small % 2 == 0 and groups16 % 8 == 0 and 2*groups16 == large)
units = small//2 + groups16//8
bits = uv8+uv16
check(0 < presence < uv8 and 0 < uv16 and bits < .05*total)
print(f"Strip: {small} small U/V groups, {groups16} large U/V groups, {units} units")
print(f"U/V bits: {uv8:.4f} + {uv16:.4f} = {bits:.4f} ({bits/8:.2f} equivalent B)")
for label, charge in (("Free", 0), ("Keep small presence", presence),
                      ("One flag per unit plus 16 bytes", units+128)):
    print(f"{label}: {100*(bits-charge)/total:.6f}%")

a, b = native["base"], native["candidate"]
check(native["source"]["frames"] == b["identical_y_frames"] == 104)
check(all(a[k] == b[k] for k in ("psnr_y", "ssim_y", "vmaf")))
check(a["decoded_sha256"] != b["decoded_sha256"])
print(f"Native: Y fixed, VMAF {a['vmaf']:.6f} in both")
for name, p in (("GAL14", a), ("CQA1", b)):
    fraction = 1 - (2/3)*10**((p["psnr"]-p["psnr_y"])/10)
    print(f"{name}: combined Cb/Cr share of I420 SSE = {100*fraction:.4f}%")
print(f"Perfect Cb/Cr with that Y: {a['psnr_y']+10*math.log10(1.5):.5f} dB, "
      f"SSIM {(2*a['ssim_y']+1)/3:.6f}")
