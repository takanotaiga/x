# Real-shape preparation audit

Single-object inspection for the [preregistered protocol](MEASURED32.md).
Source: William T. Salter, Arjina Shrestha & Margaret M. Barbour (2020),
[3D photogrammetric reconstructions of individual chickpea plants](https://doi.org/10.5281/zenodo.4018242),
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
The source is a plant reconstructed from real photographs, not a LiDAR scan.
The [inspection manifest](measured32-inspection.json) pins source, retained
column and query SHA-256 hashes. No point or query coordinates are included.

## Preparation

* Retrieved only `GenesisKalkee_G1s_Wk5_pointcloud.ply` over HTTPS from
  Zenodo record 4018242. The file is 9,238,486 bytes; the published MD5
  matched. The C++ reader independently verified the SHA-256 of the
  streamed bytes against the digest computed by the Python driver.
* PLY 1.0 binary little-endian, XYZ all binary32. All 342,153 source
  positions passed finite checks; no higher-precision narrowing, axis
  shifts, filtering or deduplication. After holding out 21 uniquely
  occurring positions, 342,132 ordered sites remained. All three axes
  have positive extent. The three native binary32 columns occupy
  4,105,584 bytes.
* Generated exactly 63 distinct queries: 21 withheld measurements,
  21 in the bounding volume and 21 exterior. None equals a retained
  position. The protocol fixes the order and seeds.
* Intel Xeon Platinum 8573C, logical CPU 0, AVX-512, GCC 14.2.0
  (`-std=c++20 -march=native -ffp-contract=off -O3 -Wall -Wextra -Werror`).
  The synthetic self-test passed before inspecting the local file.

| Stage | One observation |
|:--|--:|
| HTTPS acquisition | 25.112426 s |
| Local file read | 7.508 ms |
| Python MD5 + SHA-256 | 19.455 ms |
| PLY decode with finite checks | 8.223 ms |
| Split, query construction and ID mapping | 31.513 ms |
| Allocate and deinterleave columns | 0.848 ms |

These are single preparation observations, not latency guarantees.
They exclude process startup, IPC, the separate C++ SHA-256 check
and canonical output hashing. This inspection **did not run any
nearest-neighbor searches**. A subsequent search experiment must use
the three reviewed hashes and report its first-answer timings
separately from these costs.
