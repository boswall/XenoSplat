# Splats carry a base colour only

Trained 3DGS scenes give each Splat view-dependent colour as spherical harmonics, up to 48 floats at degree 3. We
keep only degree 0 (one base colour) and the converter drops the rest: the higher bands would multiply each Splat's
memory several times over and add vertex-shader work for every Splat each frame, on a console whose CPU and memory
are already the limit at 100k Splats. Scenes lose view-dependent highlights and reflections.

Adding them back later means a new Scene file version and a new draw path, not a flag.
