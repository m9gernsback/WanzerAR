"""Abstract interface for 10-20 Hz continuous 12D VLA Action Expert backends."""

from __future__ import annotations

import os
from abc import ABC, abstractmethod
from dataclasses import dataclass, field

from wanzer_brain.protocol import (
    PROPRIOCEPTION_DIM,
    PolicyImageMask,
    VlaActionChunkPayload,
)


@dataclass
class VLAContext:
    """Single-step multimodal observation fed to a continuous VLA Action Expert."""

    session_id: str
    command_id: str
    instruction: str
    exo_ar_jpeg: bytes | None = None
    head_ego_jpeg: bytes | None = None
    image_mask: PolicyImageMask = field(default_factory=lambda: PolicyImageMask(exo_ar=True, head_ego=False))
    proprioception_10d: list[float] = field(default_factory=lambda: [0.0] * PROPRIOCEPTION_DIM)


class VLAActionExpertBackend(ABC):
    """Base class for real-time Flow-Matching / Diffusion continuous Action Experts."""

    name: str = "vla-base"
    rate_hz: float = 10.0
    horizon_steps: int = 10
    chunk_refresh_hz: float = 4.0

    @abstractmethod
    async def predict_chunk(self, ctx: VLAContext) -> VlaActionChunkPayload:
        """Predict an H-normalized 12D action chunk (wanzer_12d_h_norm)."""

    def reset_session(self, session_id: str) -> None:
        """Optional hook to clear temporal queues when a new instruction starts."""


def create_vla_backend_from_env() -> VLAActionExpertBackend | None:
    """Instantiate a VLA Action Expert when WANZER_CONTROL_MODE=vla or WANZER_VLA_CHECKPOINT is set."""
    mode = os.getenv("WANZER_CONTROL_MODE", "skill").strip().lower()
    ckpt = os.getenv("WANZER_VLA_CHECKPOINT", "").strip()
    if mode != "vla" and not ckpt:
        return None

    backend_kind = os.getenv("WANZER_VLA_BACKEND", "smolvla" if ckpt else "mock").strip().lower()
    if backend_kind == "mock" or not ckpt:
        from wanzer_brain.vla.mock_vla import MockVLAActionExpert

        return MockVLAActionExpert()

    from wanzer_brain.vla.smolvla_backend import SmolVLAActionExpert

    device = os.getenv("WANZER_VLA_DEVICE", "cuda").strip()
    return SmolVLAActionExpert(checkpoint_dir=ckpt, device=device)
