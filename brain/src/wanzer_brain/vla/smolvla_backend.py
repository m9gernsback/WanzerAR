"""Real-time RTX 5080 SmolVLA (450M) Flow-Matching Action Expert backend (G3 Step 4)."""

from __future__ import annotations

import asyncio
import io
import json
import time
import uuid
from pathlib import Path
from typing import Any

from wanzer_brain.protocol import (
    PROPRIOCEPTION_DIM,
    VLA_ACTION_DIM,
    VlaActionChunkPayload,
    VlaActionStep12D,
)
from wanzer_brain.vla.base import VLAActionExpertBackend, VLAContext


class SmolVLAActionExpert(VLAActionExpertBackend):
    """Loads a fine-tuned Wanzer SmolVLA (450M) checkpoint for 10-20 Hz closed-loop inference.

    Supports dynamic View Dropout via `image_mask`:
    - Dual-camera 3DGS mode: `{exo_ar=True, head_ego=True}` -> feeds both camera1 & camera2.
    - Monocular live AR Zero-Shot: `{exo_ar=True, head_ego=False}` -> zeros camera2 & masks padding.
    """

    name = "smolvla-450m"

    def __init__(
        self,
        checkpoint_dir: str | Path,
        device: str = "cuda",
        rate_hz: float = 10.0,
        horizon_steps: int = 10,
        chunk_refresh_hz: float = 4.0,
        image_size: int = 224,
        run_warmup: bool = True,
    ) -> None:
        import torch
        from lerobot.policies.smolvla.modeling_smolvla import SmolVLAPolicy

        self.checkpoint_dir = Path(checkpoint_dir)
        self.device = torch.device(device if (device != "cuda" or torch.cuda.is_available()) else "cpu")
        self.dtype = torch.bfloat16 if self.device.type == "cuda" else torch.float32
        self.rate_hz = rate_hz
        self.horizon_steps = horizon_steps
        self.chunk_refresh_hz = chunk_refresh_hz
        self.image_size = image_size
        self.last_latency_ms: float = 0.0

        self._torch = torch
        self.policy = SmolVLAPolicy.from_pretrained(str(self.checkpoint_dir))
        self.policy.eval()
        self.policy.to(self.device)

        # Load Wanzer dataset normalization statistics saved alongside the checkpoint
        stats_path = self.checkpoint_dir / "wanzer_norm_stats.json"
        self.state_mean: list[float] | None = None
        self.state_std: list[float] | None = None
        self.action_mean: list[float] | None = None
        self.action_std: list[float] | None = None
        if stats_path.exists():
            stats = json.loads(stats_path.read_text(encoding="utf-8"))
            self.state_mean = stats.get("state_mean")
            self.state_std = stats.get("state_std")
            self.action_mean = stats.get("action_mean")
            self.action_std = stats.get("action_std")

        # Resolve tokenizer from SmolVLA processor for text instruction encoding
        self.tokenizer = getattr(self.policy.model.vlm_with_expert, "processor", None)
        if self.tokenizer is not None and hasattr(self.tokenizer, "tokenizer"):
            self.tokenizer = self.tokenizer.tokenizer

        self._infer_lock = asyncio.Lock()
        if run_warmup:
            self.warmup()

    def warmup(self) -> float:
        """Run one dummy forward pass at startup so CUDA kernels compile before the first live UE command."""
        from wanzer_brain.protocol import PolicyImageMask

        dummy_ctx = VLAContext(
            session_id="warmup",
            command_id="warmup",
            instruction="attack jukebox",
            exo_ar_jpeg=None,
            head_ego_jpeg=None,
            image_mask=PolicyImageMask(exo_ar=False, head_ego=False),
            proprioception_10d=[0.0] * PROPRIOCEPTION_DIM,
        )
        self._predict_sync(dummy_ctx)
        return self.last_latency_ms

    def _decode_jpeg_to_tensor(self, jpeg_bytes: bytes | None, active: bool) -> Any:
        import numpy as np
        from PIL import Image

        torch = self._torch
        if not active or not jpeg_bytes:
            return torch.zeros((1, 3, self.image_size, self.image_size), dtype=torch.float32, device=self.device)

        with Image.open(io.BytesIO(jpeg_bytes)) as im:
            rgb = im.convert("RGB")
            if rgb.size != (self.image_size, self.image_size):
                rgb = rgb.resize((self.image_size, self.image_size), Image.Resampling.BILINEAR)
            arr = np.asarray(rgb, dtype=np.float32) / 255.0
        # HWC -> 1CHW
        return torch.from_numpy(arr).permute(2, 0, 1).unsqueeze(0).to(self.device)

    def _normalize_state(self, state_10d: list[float]) -> Any:
        torch = self._torch
        vals = list(state_10d[:PROPRIOCEPTION_DIM])
        if len(vals) < PROPRIOCEPTION_DIM:
            vals.extend([0.0] * (PROPRIOCEPTION_DIM - len(vals)))
        t = torch.tensor(vals, dtype=torch.float32, device=self.device).unsqueeze(0)
        if self.state_mean and self.state_std:
            mean = torch.tensor(self.state_mean, dtype=torch.float32, device=self.device).unsqueeze(0)
            std = torch.tensor(self.state_std, dtype=torch.float32, device=self.device).unsqueeze(0).clamp(min=1e-4)
            t = (t - mean) / std
        return t

    def _unnormalize_actions(self, actions_tensor: Any) -> list[list[float]]:
        torch = self._torch
        t = actions_tensor.detach().to(dtype=torch.float32)
        if t.ndim == 3:
            t = t[0]  # (K, D)
        t = t[: self.horizon_steps, :VLA_ACTION_DIM]
        if self.action_mean and self.action_std:
            mean = torch.tensor(self.action_mean, dtype=torch.float32, device=t.device).unsqueeze(0)
            std = torch.tensor(self.action_std, dtype=torch.float32, device=t.device).unsqueeze(0).clamp(min=1e-4)
            t = t * std + mean

        rows: list[list[float]] = []
        for row in t.cpu().tolist():
            # Clamp strictly into canonical wanzer_12d_h_norm bounds via VlaActionStep12D
            rows.append(VlaActionStep12D.from_vector(row).to_vector())
        return rows

    def _predict_sync(self, ctx: VLAContext) -> list[list[float]]:
        torch = self._torch
        t0 = time.perf_counter()

        exo_active = bool(ctx.image_mask.exo_ar and ctx.exo_ar_jpeg)
        head_active = bool(ctx.image_mask.head_ego and ctx.head_ego_jpeg)

        cam1 = self._decode_jpeg_to_tensor(ctx.exo_ar_jpeg, exo_active)
        cam2 = self._decode_jpeg_to_tensor(ctx.head_ego_jpeg, head_active)
        state = self._normalize_state(ctx.proprioception_10d)

        batch: dict[str, Any] = {
            "observation.images.camera1": cam1,
            "observation.images.camera2": cam2,
            "observation.images.camera1_padding_mask": torch.tensor([exo_active], dtype=torch.bool, device=self.device),
            "observation.images.camera2_padding_mask": torch.tensor([head_active], dtype=torch.bool, device=self.device),
            "observation.state": state,
            "task": [ctx.instruction],
        }

        if self.tokenizer is not None:
            enc = self.tokenizer(
                [ctx.instruction],
                padding="max_length",
                truncation=True,
                max_length=getattr(self.policy.config, "tokenizer_max_length", 48),
                return_tensors="pt",
            )
            batch["observation.language.tokens"] = enc["input_ids"].to(self.device)
            batch["observation.language.attention_mask"] = enc["attention_mask"].to(dtype=torch.bool, device=self.device)

        with torch.inference_mode(), torch.autocast(device_type=self.device.type, dtype=self.dtype, enabled=(self.device.type == "cuda")):
            # Predict full Flow-Matching action chunk in one pass
            if hasattr(self.policy, "predict_action_chunk"):
                chunk_t = self.policy.predict_action_chunk(batch)
            else:
                self.policy.reset()
                chunk_t = self.policy.select_action(batch).unsqueeze(1).repeat(1, self.horizon_steps, 1)

        self.last_latency_ms = (time.perf_counter() - t0) * 1000.0
        return self._unnormalize_actions(chunk_t)

    async def predict_chunk(self, ctx: VLAContext) -> VlaActionChunkPayload:
        async with self._infer_lock:
            actions = await asyncio.to_thread(self._predict_sync, ctx)
        return VlaActionChunkPayload(
            chunkId=f"smolvla-{uuid.uuid4().hex[:8]}",
            commandId=ctx.command_id,
            horizonSteps=len(actions),
            rateHz=self.rate_hz,
            controlSpace="wanzer_12d_h_norm",
            imageMask=ctx.image_mask,
            actions=actions,
        )
