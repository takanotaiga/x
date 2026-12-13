#!/usr/bin/env python3
"""Golden decoder checks. Each fixture was written by its own Gale version.

The complete input is synthetic: three I420 frames, neutral U and V,
Y(x,y,t) = 40 + 5 * min(k,64-k), k = (4*x + 2*y + t) % 64. The Q0
fixtures use 16x16 and Q19 uses 32x32. Lossy hashes are from the original
decoders; do not regenerate these fixtures with the decoder under test.
"""
from base64 import b64decode
from hashlib import sha256
from pathlib import Path
import subprocess
import sys
import tempfile


# Version, Q, SHA-256 for lossy reconstructions, complete encoded stream.
CASES = (
    (1, 0, None,
     "R0FMARAAEAADAAAADDHN1rgAAADHjLHcAAAAAATlrry2YcPiFsFE59D5EieXKCWdV1wkNJLDatZQ"
     "JNRoEysq7l/lNrDSJqV0AH2gg8R5x/v/SxRUwULoIZ4zEUJf43yXl/P2vlioQoa+7LB59StjB4Er"
     "UbePfvIyrwT7EyOP26RimfY9cRX3bwQkr+/iCCQbBpYjfmF+DI4lKj4QfnD7bSPOjp0JrUNCbLnI"
     "QZA/9bjCeEGNhesZUp4a/KvIfIc5mwvmSeqgwAAAAAAAAAAAAKYAAABiMEGLAFHFX2i79mmvqcOr"
     "mjOLA2ibuhcRoTmOdLhn5igtopp+8kYfQehpAbIoMKLMuqmcKOYlcX25mJkXRVaa1kQu3vmUK7Cr"
     "65uSExWBfq9JzVQl1uTtpx4AA7r1AJV2a1BiNg6DOiX0uGTgQX2HmW7/5uG65aB9IX3vcLVAVtKK"
     "2DTG0chSMlhZggAAAAAGkxT6R+fEQgAAAAABjyTIsA+cAAAAAAAAAJoAAAC4cb02AE9K/lMfPXkc"
     "kjkAOrlF/DLr2jw8Wucb/6Xc4wnIeULZg6M0zS+AZxXOjyAVTrCaWvj75CXciA5OlVXh/nXuOwOx"
     "8gG2z6WLSZjAGP8AAAAEt1WEHuG2qgAhaVp/S2sNzlis5Fcoo6DqpuSsj2f2jBFm1bJ3ph6kn/Cu"
     "fiitBHW04nUeyIqxeR6G07+S1QAAAAAwC6Qwqw4AAA=="
    ),
    (2, 0, None,
     "R0FMAhAAEAADAAAAyQ1A77gAAADHjLHcAAAAAATlrry2YcPiFsFE59D5EieXKCWdV1wkNJLDatZQ"
     "JNRoEysq7l/lNrDSJqV0AH2gg8R5x/v/SxRUwULoIZ4zEUJf43yXl/P2vlioQoa+7LB59StjB4Er"
     "UbePfvIyrwT7EyOP26RimfY9cRX3bwQkr+/iCCQbBpYjfmF+DI4lKj4QfnD7bSPOjp0JrUNCbLnI"
     "QZA/9bjCeEGNhesZUp4a/KvIfIc5mwvmSeqgwAAAAAAAAAAAAKcAAAA0uwzkAFhxgdgSqe8CWjOF"
     "vNovflXcj8bgI+PP7Pi9U32pfUcqThtaHwJBaoekUvHnLxnNnX4XsiAvw6xPHuhxZIsEoJ5k3p2D"
     "QTkWKDklAeehN5k6svNmcAANez7nx5fxjecmhthYmxJ3NO51CSIfRfWet/rZNn2cnjsVPBziUsVc"
     "enw+kmdi0MYd3wAAAAABoiXZkHmct97AAAAAYzKGo9+kAAAAAAAAAACaAAAAuHG9NgBPSv5THz15"
     "HJI5ADq5Rfwy69o8PFrnG/+l3OMJyHlC2YOjNM0vgGcVzo8gFU6wmlr4++Ql3IgOTpVV4f517jsD"
     "sfIBts+li0mYwBj/AAAABLdVhB7htqoAIWlaf0trDc5YrORXKKOg6qbkrI9n9owRZtWyd6YepJ/w"
     "rn4orQR1tOJ1HsiKsXkehtO/ktUAAAAAMAukMKsOAAA="
    ),
    (4, 0, None,
     "R0FMBBAAEAADAAAAQ3RanLgAAADHjLHcAAAAAATlrry2YcPiFsFE59D5EieXKCWdV1wkNJLDatZQ"
     "JNRoEysq7l/lNrDSJqV0AH2gg8R5x/v/SxRUwULoIZ4zEUJf43yXl/P2vlioQoa+7LB59StjB4Er"
     "UbePfvIyrwT7EyOP26RimfY9cRX3bwQkr+/iCCQbBpYjfmF+DI4lKj4QfnD7bSPOjp0JrUNCbLnI"
     "QZA/9bjCeEGNhesZUp4a/KvIfIc5mwvmSeqgwAAAAAAAAAAAAKcAAADQPuChAFYcWbE8PcY1eLkD"
     "2EhXeW7EhLs5j1LUvIiY2pc7Gpc2rn3Lrrr7A/NFksrktZ9j33u5SyUreN3GJr9I9QQCtMcfE5IE"
     "SKjG4zEB8SSCqwcdTa28yQ5GrTufn/jYlw3/xcBvS9Wv0+/5QwsahXXGvOOi/ed10gmYkLgK9yap"
     "ok9BGN2I8WiQhG4AAAAAaQaBWfN4Wd6AAAAAGOJdBWVMAAAAAAAAAACaAAAAuHG9NgBPSv5THz15"
     "HJI5ADq5Rfwy69o8PFrnG/+l3OMJyHlC2YOjNM0vgGcVzo8gFU6wmlr4++Ql3IgOTpVV4f517jsD"
     "sfIBts+li0mYwBj/AAAABLdVhB7htqoAIWlaf0trDc5YrORXKKOg6qbkrI9n9owRZtWyd6YepJ/w"
     "rn4orQR1tOJ1HsiKsXkehtO/ktUAAAAAMAukMKsOAAA="
    ),
    (1, 19, "871d8a5710da406d790a1908326e3091bfa24524e3972fbfcac18e2567aedb1a",
     "R0FMASAAIAADAAATAiTE08IAAACqcUqzAHt+Z8fLkqYjZ9TIamXotaGJCKy70xzrYJ55RyvVQwVi"
     "8cQwaSMYgJS/tZ3jHSHXf1yKhW+lddadE5geyf91cEc1LJSzH0rgaiGHHv4P/IhELYizHBTehlpI"
     "nagCuhtGHZkzfeeiYqLQFwLBTKRIyvyEyLgIoscXJ/78YJ/WG4QIZ3T+Gll+zZq6Z0ip8zpSQ2O9"
     "LkZfMVaOWmYungvXaVRhsgnsmKCv402S1AxsviEEzrfEEHJSSuZT9qEgIDM9JAAnAAAArGVDsABQ"
     "2Aff/Rj2ZBkM0DJC2eWqLlrMuBarQAdisNOG3t0Kodb/bzpYewkAAAClFLD8AEIXcUtykAAA"
    ),
    (3, 19, "d1b7437374f4fb0a5b92ad2061515c8a303834c63c90c2728ec4e32fd930ca16",
     "R0FMAyAAIAADAAAThAwy/bsAAABUJQBKAHt+Z8vMlODmGLvuAVN57gerKommKSNvjVaTtxlc2//j"
     "zZBiy6o69SU19Wdj0WddE6REUDs5WXGPvw8LQk4V287SxVv9ogmz66x3n4plUEQdVLFv86wd5gVY"
     "2reThImbGugX/Ld7JmqUN5XAo0mYgbXXqB70iFWTYPMS3h1x2UZGeNALtHz7ZP0CuLYPsuLAvvI6"
     "hSto255tZYJ2KJQLIReQonNWtu6V4xamtxZQPRAakjLs5PIXmrtD7jwAAADRW8VqAHh16d8e7jVv"
     "a/IKwKLaIF/FJezDoEIWD2Xl10UVI76GwwLTlFG42LBpzFB10W8AHRgarrwyLrUcAPYACQAAAH7C"
     "s70AQhM2lLt4AAA="
    ),
    (5, 19, "03bc2f275dbe20f54af81dd82ff2cbdf8357e5ace84a7d18b3772fc0296d3285",
     "R0FMBSAAIAADAAATDnUojo4AAABRptMwAHt+Z8vMlODmGLvuAVN57gerKommKSNvjVaTtxlc2//j"
     "zZBiy6o69SU19Wdj0WddE6REUDs5WXGPvw8LQk4V287SxVv9ogmz66x3n4plUEQdVLFv86wd5gVZ"
     "L/QsOmpzc5jcwl2bZfYhBuz/Vz+2f3QGo/KFnxxvrs4P1urJH9vK5+kY19Orv1S7sE3fABIAAACj"
     "yX1JAFAEv/ymGpd2UDn7uiILOOYACAAAAAduZBcAQDZnimcAAA=="
    ),
)


def source():
    raw = bytearray()
    for t in range(3):
        for y in range(16):
            for x in range(16):
                k = (4*x + 2*y + t) % 64
                raw.append(40 + 5*min(k, 64-k))
        raw.extend(bytes([128])*128)
    return raw


def check(executable):
    with tempfile.TemporaryDirectory() as name:
        for version, q, digest, data in CASES:
            stream = Path(name) / f"v{version}-q{q}.x"
            decoded = stream.with_suffix(".yuv")
            payload = b64decode(data, validate=True)
            if payload[:4] != b"GAL" + bytes([version]) or payload[11] != q:
                raise AssertionError("bad fixture header")
            stream.write_bytes(payload)
            subprocess.run([executable, "decode", stream, decoded], check=True)
            raw = decoded.read_bytes()
            if not q and raw != source():
                raise AssertionError(f"{stream.name}: not bit exact")
            if q and (len(raw) != 4608 or sha256(raw).hexdigest() != digest):
                raise AssertionError(f"{stream.name}: reconstruction changed")
    print(f"Gale legacy decode: {len(CASES)} synthetic fixtures passed.")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 test_legacy.py ./xcodec")
    check(Path(sys.argv[1]).resolve())
