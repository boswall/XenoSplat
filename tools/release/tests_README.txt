The Check title
===============

splat_check.xex checks that XenoSplat draws correctly on this console. It writes its results to splat_check.log
beside it: a PASS or FAIL line for each check, then "checks: <n> passed, <m> failed".

As it comes, screens.txt beside it makes each launch a screens run: it drives XenoSplat's screens with scripted
presses, through the Scene files in its own scenes folder, and checks what they draw. It takes about half a minute
and ends by itself. It makes a folder named screens_empty, and writes settings.txt.

To check one Test scene's pixels against its expected-pixels file instead, delete screens.txt and write scene.txt
naming the Scene file, such as grid.xsplat. To time a Scene, add bench.txt holding a number of seconds, and name a
Scene file with no .pixels file beside it, such as scenes/grid.xsplat. Press Back to end either.
