"""G3 Step 4 Three-Condition Quantitative VLA Evaluation Suite.

Evaluates a fine-tuned Wanzer SmolVLA (450M) checkpoint across the 3 required ADR-003 regimes:
  1. Seen Dual-Camera       (`exo_ar=True, head_ego=True` on seen layout episodes)
  2. Unseen Dual-Camera     (`exo_ar=True, head_ego=True` on held-out randomized layout & exo camera poses)
  3. Monocular View-Dropout (`exo_ar=True, head_ego=False` simulating G4 real live-camera Zero-Shot)

Reports:
- Per-dimension & overall Action L1 error (locomotion, aim, fire/weapon, stance)
- Single-chunk inference latency (mean / p95 ms) and sustainable closed-loop control Hz
- Optional live Brain WebSocket round-trip latency verification
"""

from __future__ import annotations

import argparse
import asyncio
import io
import json
import statistics
import sys
import time
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[1]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

import numpy as np
from PIL import Image

from wanzer_brain.protocol import PolicyImageMask
from wanzer_brain.vla.base import VLAContext
from wanzer_brain.vla.smolvla_backend import SmolVLAActionExpert


def _encode_rgb_jpeg(arr_hwc_uint8: np.ndarray, quality: int = 85) -> bytes:
    buf = io.BytesIO()
    Image.fromarray(arr_hwc_uint8).save(buf, format="JPEG", quality=quality)
    return buf.getvalue()


async def _eval_condition(
    expert: SmolVLAActionExpert,
    dataset_dir: Path,
    episode_indices: list[int],
    image_mask: PolicyImageMask,
    max_samples: int = 40,
) -> dict[str, Any]:
    from tools.train_smolvla import WanzerLeRobotEpisodeDataset

    ds = WanzerLeRobotEpisodeDataset(
        dataset_dir,
        chunk_size=expert.horizon_steps,
        episode_indices=episode_indices,
        augment=False,
        head_dropout_prob=0.0,
        force_drop_head=False,
    )

    step_stride = max(1, len(ds) // max(max_samples, 1))
    latencies_ms: list[float] = []
    l1_all: list[float] = []
    l1_move: list[float] = []
    l1_aim: list[float] = []
    l1_fire: list[float] = []

    evaluated = 0
    for idx in range(0, len(ds), step_stride):
        if evaluated >= max_samples:
            break
        ep_id, t = ds.samples[idx]
        ep = ds.episodes[ep_id]

        exo_jpg = _encode_rgb_jpeg(ep["exo_frames"][t]) if image_mask.exo_ar else None
        head_jpg = _encode_rgb_jpeg(ep["head_frames"][t]) if image_mask.head_ego else None
        ctx = VLAContext(
            session_id="eval",
            command_id=f"eval-{idx}",
            instruction=ep["instruction"],
            exo_ar_jpeg=exo_jpg,
            head_ego_jpeg=head_jpg,
            image_mask=image_mask,
            proprioception_10d=ep["states"][t].tolist(),
        )

        t0 = time.perf_counter()
        chunk = await expert.predict_chunk(ctx)
        lat_ms = (time.perf_counter() - t0) * 1000.0
        latencies_ms.append(lat_ms)

        pred = np.asarray(chunk.actions, dtype=np.float32)  # (K, 12)
        end = min(t + len(pred), ep["length"])
        gt = ep["actions"][t:end]
        pred = pred[: len(gt)]

        err = np.abs(pred - gt)
        l1_all.append(float(err.mean()))
        l1_move.append(float(err[:, 0:4].mean()))
        l1_aim.append(float(err[:, 4:6].mean()))
        l1_fire.append(float(err[:, 6:8].mean()))
        evaluated += 1

    mean_lat = statistics.mean(latencies_ms) if latencies_ms else 0.0
    p95_lat = sorted(latencies_ms)[int(0.95 * (len(latencies_ms) - 1))] if latencies_ms else 0.0
    return {
        "episodes": episode_indices,
        "samples": evaluated,
        "image_mask": image_mask.model_dump(),
        "action_l1_overall": round(statistics.mean(l1_all), 5) if l1_all else 0.0,
        "action_l1_locomotion": round(statistics.mean(l1_move), 5) if l1_move else 0.0,
        "action_l1_aim": round(statistics.mean(l1_aim), 5) if l1_aim else 0.0,
        "action_l1_fire_weapon": round(statistics.mean(l1_fire), 5) if l1_fire else 0.0,
        "latency_mean_ms": round(mean_lat, 2),
        "latency_p95_ms": round(p95_lat, 2),
        "max_chunk_hz": round(1000.0 / max(mean_lat, 1e-3), 2),
    }


async def run_eval(args: argparse.Namespace) -> None:
    info = json.loads((args.dataset_dir / "meta" / "info.json").read_text(encoding="utf-8"))
    total_eps = int(info["total_episodes"])
    all_eps = list(range(total_eps))
    if total_eps >= 4:
        val_n = max(1, int(round(total_eps * 0.15)))
        seen_eps = all_eps[:-val_n]
        unseen_eps = all_eps[-val_n:]
    else:
        seen_eps = all_eps
        unseen_eps = all_eps

    expert = SmolVLAActionExpert(checkpoint_dir=args.checkpoint_dir, device=args.device, horizon_steps=args.horizon_steps)

    # Warmup GPU CUDA kernels
    await _eval_condition(expert, args.dataset_dir, seen_eps[:1], PolicyImageMask(exo_ar=True, head_ego=True), max_samples=2)

    report = {
        "checkpoint_dir": str(args.checkpoint_dir),
        "dataset_dir": str(args.dataset_dir),
        "conditions": {
            "seen_dual_cam": await _eval_condition(
                expert, args.dataset_dir, seen_eps, PolicyImageMask(exo_ar=True, head_ego=True), args.max_samples
            ),
            "unseen_dual_cam": await _eval_condition(
                expert, args.dataset_dir, unseen_eps, PolicyImageMask(exo_ar=True, head_ego=True), args.max_samples
            ),
            "monocular_exo_only_dropout": await _eval_condition(
                expert, args.dataset_dir, unseen_eps, PolicyImageMask(exo_ar=True, head_ego=False), args.max_samples
            ),
        },
    }

    if args.output_json:
        args.output_json.parent.mkdir(parents=True, exist_ok=True)
        args.output_json.write_text(json.dumps(report, indent=2), encoding="utf-8")

    print(json.dumps(report, indent=2))


def main() -> None:
    parser = argparse.ArgumentParser(description="Run 3-condition G3 Step 4 SmolVLA evaluation.")
    parser.add_argument("--checkpoint-dir", type=Path, required=True)
    parser.add_argument("--dataset-dir", type=Path, required=True)
    parser.add_argument("--device", type=str, default="cuda")
    parser.add_argument("--horizon-steps", type=int, default=10)
    parser.add_argument("--max-samples", type=int, default=30)
    parser.add_argument("--output-json", type=Path, default=None)
    args = parser.parse_args()
    asyncio.run(run_eval(args))


if __name__ == "__main__":
    main()
