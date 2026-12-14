# Second independent decoder: same stream, no output

**VVdeC 3.3.0 also rejected this stream.** Its single decode returned
process status 245 and left the Y4M output empty. The diagnostic
[at the slice parser](https://github.com/fraunhoferhhi/vvdec/blob/fa9cc9ddea5fa714641cc24b5904b69512f7e218/source/Lib/DecoderLib/DecSlice.cpp#L168)
was “Expecting a terminating bit”. The [record](vvdec_result.json)
contains the exact arguments and hashes. Zero decoded frames means no
sample comparison was possible, not a zero difference.

The input was the exact same uvg266 v0.8.1 stream previously rejected by
FFmpeg, SHA-256 `a0bfe15875879c057816ea73ba43425307ede6bd3e8e9a359c9084167edb4e97`.
No new encode or change to the first gate occurred. This failure is not
specific to the first decoder, but two implementation failures do not
identify the cause or constitute a conformance verdict. This particular
combination is ineligible for an exact compression comparison. No demo
video was involved.

### What this checks

[VVdeC v3.3.0](https://github.com/fraunhoferhhi/vvdec/tree/fa9cc9ddea5fa714641cc24b5904b69512f7e218)
is an independent implementation of VVC decoding. The
[runner](vvdec_probe.py) refuses any source or bitstream other than
the original synthetic pair. It calls VVdeC once with one worker,
parse delay 1, continue-on-error disabled, film grain disabled and
warning-level logging. It requests Y4M with no rescaling. Acceptance
requires a zero exit, no diagnostics, a 192×128 progressive 8-bit 4:2:0
header, exactly three complete frames with no trailing data, and ordered
sample bytes identical to the input. Timing and rate are not scored.

### Reproduce without re-encoding

Use the existing **private** directory containing the exact `input.yuv`
and `encoded.vvc` from the [uvg266 check](README.md), and a new working
directory outside the checkout. Different binaries may not reproduce the
same stream; the pinned hashes protect this comparison. If the original
pair is unavailable, do not substitute a different stream.

Linux x86-64, GCC 14.2.0. The [direct C++14 build](build_vvdec.sh)
uses the scalar source set from the official repository without external
SIMD objects or a CMake download. The hash check precedes extraction.

```sh
set -eu
umask 077
ulimit -v 4194304
cpu=4
work=$(mktemp -d)
sha256sum -c vvdec.freeze
rev=fa9cc9ddea5fa714641cc24b5904b69512f7e218
curl -fsSL --max-filesize 5242880 "https://codeload.github.com/fraunhoferhhi/vvdec/tar.gz/$rev" -o "$work/source.tar.gz"
taskset -c "$cpu" sh build_vvdec.sh "$work/source.tar.gz" "$work/build"
status=0
taskset -c "$cpu" python3 -B vvdec_probe.py "$work/build/vvdecapp" "$original" "$work/probe" || status=$?
printf 'verification exit: %s\n' "$status"
cat "$work/probe/vvdec_result.json"
```
