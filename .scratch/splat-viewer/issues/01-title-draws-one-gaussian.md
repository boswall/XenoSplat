# 01: Title draws one Gaussian and checks its pixels

**What to build:** The viewer title exists and proves it can draw the thing every later ticket draws: one Gaussian quad. Starting from xsdk's `triangle` sample, it clears a 1280×720, one-sample 8888 target to a background colour, draws one hard-coded screen-space Gaussian quad with the Gaussian pixel shader (alpha below 1/255 discarded) blended ONE, ONE_MINUS_SRC_ALPHA, with depth test and write off, resolves the frame and reads back pixels. Its log checks them against hand-worked values, then the title waits for Back. Stages 1–2 of `AGENTS.md`.

**Blocked by:** None (can start immediately)

**Status:** resolved

- [x] The title builds with `-Wall -Wextra -Werror` and its log ends `checks: <n> passed, 0 failed` and `exit: status 0` on the console
- [x] Checks cover the centre colour, a pixel at 1σ, a pixel outside 3σ (background) and the background colour
- [x] Each check was built broken once (e.g. wrong blend factor) and seen to fail
- [x] The title ends only on Back

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.

## Comments

- The title is `viewer/` (target `splat`, so `splat.xex` and `splat.log`). It builds clean. `-DVIEWER_BREAK=ON`
  builds a broken variant that applies alpha twice and clears to the wrong background, so all five pixel checks
  should fail.
- A run that ends before frame 1 is checked logs a failed check, and any failure makes the exit status 1.
- 2026-12-04, console runs:
  - The first run failed the three drawn pixels: the vertex inputs sat at the wrong locations (xsc fixes 1 as COLOR,
    2 as TEXCOORD), so the offset and colour swapped. Fixed in `faeea65`. That run's broken build failed all five
    checks with exit status 1, so every check has been seen to fail.
  - After the fix: `checks: 5 passed, 0 failed`, `exit: status 0`.
