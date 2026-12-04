"""The camera a Reference render and a check run draw from (FORMAT.md, "Drawing rules")."""

from dataclasses import dataclass

import numpy as np

from splatconv.scene import Scene

FRAME_WIDTH = 1280
FRAME_HEIGHT = 720
FOV_Y = 60.0  # degrees, vertical
NEAR = 0.01
FAR = 1000.0


@dataclass
class Camera:
    """A pinhole camera at eye looking at target, +Y up and no roll, square pixels centred on whole coordinates."""

    eye: np.ndarray
    target: np.ndarray
    fov_y: float = FOV_Y
    near: float = NEAR
    far: float = FAR
    width: int = FRAME_WIDTH
    height: int = FRAME_HEIGHT

    @classmethod
    def start(cls, scene: Scene, **overrides) -> "Camera":
        """The Scene's Start camera; any field given in overrides replaces its own."""
        fields = {"eye": scene.start_position, "target": scene.start_target}
        fields.update({k: v for k, v in overrides.items() if v is not None})
        return cls(**fields)

    def basis(self) -> np.ndarray:
        """Rows right, up and forward, right-handed: view x, y and depth."""
        forward = np.asarray(self.target, np.float64) - np.asarray(self.eye, np.float64)
        forward /= np.linalg.norm(forward)
        right = np.cross(forward, [0.0, 1.0, 0.0])
        if np.linalg.norm(right) < 1e-9:
            raise ValueError("the camera looks straight up or down, so +Y can't be its up")
        right /= np.linalg.norm(right)
        return np.stack([right, np.cross(right, forward), forward])

    def focal(self) -> float:
        """The focal length in pixels, the same across and down."""
        return self.height / 2.0 / np.tan(np.radians(self.fov_y) / 2.0)
