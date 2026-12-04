# 04: Title loads a Scene file and passes the check run

**What to build:** The first end-to-end slice: a Test scene converted on the PC is drawn right on the console. The title finds its Scene through `scene.txt` (a relative path) or else the only `.xsplat` beside it, reads the whole file, validates magic, version and sizes, and expands each Splat into a 32-byte Draw record (position FLOAT3, scale HALF4, rotation SHORT4N, colour and opacity UBYTE4N). The vertex shader builds the covariance from scale and rotation, projects it to a 2D ellipse, adds the 0.3 px² dilation and places the quad's corners at ±3σ (ADR 0002). With an expected-pixels file beside the Scene file, the title draws one frame from that file's camera and logs `PASS:`/`FAIL:` per pixel, with expected and actual colour on failure.

**Blocked by:** 01, 02, 03

**Status:** open

- [ ] The one-Splat Test scene passes its check run on the console
- [ ] The check run was seen to fail with the dilation removed and with the projection deliberately wrong
- [ ] Both ways of naming the Scene (`scene.txt`, the only `.xsplat`) are exercised on the console
- [ ] Every call that can fail logs its name and NTSTATUS as `0x%08X`

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.
