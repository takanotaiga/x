# x: exact search and video-coding experiments

Two independent, from-scratch experiments. Neither target is claimed until it has been measured against the stated baselines.

## Video codec

- Implementation: `codec/` (C++ and the standard library; optional SIMD/assembly).
- Evaluation: `benchmarks/codec/`. Encode the same decoded source frames with all codecs, decode each result, and count video bitstream bytes only. No audio, clip-specific dictionaries, or original-file metadata count toward an advantage.
- Compare against AV1 and HEVC on overlapping rate–distortion ranges. Report quality metrics, actual bytes, build versions and commands. Do not extrapolate from a smoke test or claim a broad win from one video.
- Supply benchmark footage locally. Do not commit source footage, decoded frames, credentials, or private download links.

## Exact CPU nearest-neighbor search

- Implementation and evaluation: `nearest_neighbor/`.
- Check results against brute force, including ties and duplicates. Compare with an optimized SIMD k-d tree on uniform and skewed data. Report build time, memory, query time and search work separately.
- Separate measured scaling from complexity guarantees and state distribution, dimension, preprocessing and space assumptions.
