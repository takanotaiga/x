# Reversible entropy repacking

A repack transcodes an existing GAL11 or GAL12 stream to GAL13 or GAL14
without using original samples to make coding decisions. Use a previously
verified `--super` or `refine.py` directory and a fresh output directory on
the same filesystem. The runner hard-links the immutable reference for later
checks, but passes **only** the compressed input and output names to the
repacker, inverse and standalone decoder.

```sh
python3 benchmarks/codec/repack.py /tmp/gal12-probe /tmp/gal14-probe --xcodec ./xcodec
python3 benchmarks/codec/combine.py /tmp/gal14-probe
```

Accept the run only if the inverse recovers the original entire stream
byte for byte (size and SHA-256), and standalone decode reproduces the
base reconstruction (size and SHA-256). Only then carry over the same
PSNR, SSIM and VMAF. The stream size includes every byte of the packed
file; no separate base is required. Total encode time includes the base
pipeline and repacking. The inverse test time is reported separately
from the standalone decode. This is a reversible improvement over an
existing **lossy reconstruction**, not a lossless source comparison.
