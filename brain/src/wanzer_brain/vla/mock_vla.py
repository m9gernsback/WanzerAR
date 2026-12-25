"""Lightweight deterministic Mock VLA Action Expert for zero-GPU CI & WebSocket loop tests."""

from __future__ import annotations

import uuid

from wanzer_brain.protocol import (
    VlaActionChunkPayload,
    VlaActionStep12D,
    encode_weapon_slot,
)
from wanzer_brain.vla.base import VLAActionExpertBackend, VLAContext


class MockVLAActionExpert(VLAActionExpertBackend):
    """Deterministic 12D wanzer_12d_h_norm chunk generator (no PyTorch dependency)."""

    name = "mock-vla-12d"
    rate_hz = 10.0
    horizon_steps = 8
    chunk_refresh_hz = 4.0

    def __init__(self, horizon_steps: int = 8, rate_hz: float = 10.0) -> None:
        self.horizon_steps = horizon_steps
        self.rate_hz = rate_hz

    async def predict_chunk(self, ctx: VLAContext) -> VlaActionChunkPayload:
        text = ctx.instruction.lower()
        if any(k in text for k in ("stop", "停止", "待机", "停下")):
            step = VlaActionStep12D(stop_flag=1.0)
        elif any(k in text for k in ("defend", "shield", "举盾", "防御")):
            step = VlaActionStep12D(defend_shield=1.0)
        else:
            weapon = "shoulder"
            if any(k in text for k in ("railgun", "轨炮")):
                weapon = "railgun"
            elif any(k in text for k in ("melee", "近战", "打桩", "电击")):
                weapon = "melee"
            elif any(k in text for k in ("both", "双炮")):
                weapon = "both"
            elif any(k in text for k in ("gun", "手枪")):
                weapon = "gun"

            use_dash = 1.0 if any(k in text for k in ("dash", "冲刺", "高速")) else 0.0
            step = VlaActionStep12D(
                move_vx_h=0.65 if use_dash > 0.5 else 0.40,
                move_vy_h=-0.10 if use_dash > 0.5 else 0.0,
                yaw_rate=0.05,
                dash_weight=use_dash,
                aim_pitch_norm=0.08,
                aim_yaw_norm=-0.12,
                fire_trigger=1.0,
                weapon_id_norm=encode_weapon_slot(weapon),  # type: ignore[arg-type]
                climb_mantle_trigger=0.0,
                cover_toggle=0.0,
                defend_shield=0.0,
                stop_flag=0.0,
            )

        vec = step.to_vector()
        return VlaActionChunkPayload(
            chunkId=f"vla-{uuid.uuid4().hex[:8]}",
            commandId=ctx.command_id,
            horizonSteps=self.horizon_steps,
            rateHz=self.rate_hz,
            controlSpace="wanzer_12d_h_norm",
            imageMask=ctx.image_mask,
            actions=[list(vec) for _ in range(self.horizon_steps)],
        )
