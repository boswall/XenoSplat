# 05: Broken Scene files fail clearly

**What to build:** A missing or broken Scene file never crashes the title. `testscenes` also writes broken Scene files (wrong magic, wrong version, truncated, sizes that disagree with the file's length). For each, the title logs a `FAIL:` with the reason and status, shows a plain error screen, and waits for Back. With no Scene at all (no `scene.txt` and no `.xsplat`, or more than one `.xsplat` and no `scene.txt`) it does the same.

**Blocked by:** 04

**Status:** open

- [ ] Each broken file logs its own reason on the console and the log reaches `exit:`
- [ ] The missing-Scene and ambiguous-Scene cases are run on the console
- [ ] A pytest checks that each broken file really is broken in the way it names

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.
