# 11: `.splat` Sources

**What to build:** `convert` also reads antimatter15 `.splat` files (32 bytes per Splat, little-endian, no SH) into the same Scene file, with the same options and report.

**Blocked by:** 10

**Status:** open

- [ ] A `.splat` converted and read back matches its Source within the quantisation steps
- [ ] A small `.splat` round trip keeps the PSNR floor
