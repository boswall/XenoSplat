"""The in-memory Scene: plain float values, whatever file it came from."""

from dataclasses import dataclass, field, replace

import numpy as np


@dataclass
class Scene:
    """Splats as parallel arrays, plus what the viewer needs to open the Scene, and its Scene info.

    positions (N, 3) in metres, right-handed, Y up; scales (N, 3) linear standard deviations; rotations (N, 4) unit
    quaternions (w, x, y, z); colours (N, 3) base colour in display space, 0 to 1; opacities (N,) 0 to 1.
    """

    positions: np.ndarray
    scales: np.ndarray
    rotations: np.ndarray
    colours: np.ndarray
    opacities: np.ndarray
    start_position: np.ndarray = field(default_factory=lambda: np.zeros(3))
    start_target: np.ndarray = field(default_factory=lambda: np.array([0.0, 0.0, -1.0]))
    background: np.ndarray = field(default_factory=lambda: np.zeros(3))
    # The Scene info a Scene file carries: title, author, licence and the rest (scene_info.py), in the order written.
    info: dict[str, str] = field(default_factory=dict)

    def __len__(self) -> int:
        return len(self.positions)

    def take(self, rows: np.ndarray) -> "Scene":
        """The Scene with only the Splats rows picks, in that order."""
        return replace(self, positions=self.positions[rows], scales=self.scales[rows], rotations=self.rotations[rows],
                       colours=self.colours[rows], opacities=self.opacities[rows])

    def bounds(self) -> tuple[np.ndarray, np.ndarray]:
        """The smallest and the largest x, y, z of any Splat's position."""
        return self.positions.min(axis=0), self.positions.max(axis=0)
