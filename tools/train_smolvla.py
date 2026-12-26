"""RTX 5080 Single-GPU Fine-Tuning Pipeline for WanzerAR SmolVLA (450M) on LeRobot v2.1 Datasets.

Implements ADR-003 Decision 3 & docs/VLA_CAMERA_AND_TRAINING_SURVEY.md:
- Loads LeRobot v2.1 dual-camera dataset (observation.images.exo_ar -> camera1,
  observation.images.head_ego -> camera2, observation.state [10D], action [12D]).
- Differentiated camera augmentation (OpenPI standard):
    * exo_ar   (camera1): RandomResizedCrop(0.92..1.0) + RandomRotation(+-5 deg) + ColorJitter
    * head_ego (camera2): ColorJitter ONLY (preserves strict egocentric aim-to-action alignment)
- View Dropout (--head-dropout-prob 0.40):
    * Randomly zeros camera2 (head_ego) during training so ONE single SmolVLA checkpoint
      performs optimally in both 3DGS dual-camera mode AND monocular real-camera Zero-Shot (G4).
- RTX 5080 16GB memory-optimal setup:
    * Frozen SmolVLM-2 vision encoder + trainable Flow-Matching Action Expert (~100M params),
      bfloat16 AMP, cosine LR schedule, gradient clipping.
- Reports offline validation Action L1 error under BOTH dual-camera and monocular exo_ar-only modes.

Usage (from repo root using brain/.venv_vla):
    .\\brain\\.venv_vla\\python.exe .\\tools\\train_smolvla.py \\
        --dataset-dir .\\datasets\\wanzer_vla_v1 \\
        --output-dir .\\assets\\local\\vla_checkpoints\\smolvla_cafe_v1 \\
        --steps 3000 --batch-size 16 --head-dropout-prob 0.4
"""

from __future__ import annotations

import argparse
import json
import math
import random
import time
from pathlib import Path
from typing import Any

import av
import numpy as np
import pyarrow.parquet as pq
import torch
from torch.utils.data import DataLoader, Dataset
from torchvision.transforms import v2 as T


def _load_mp4_frames(mp4_path: Path, size: int = 224) -> np.ndarray:
    """Decode an entire short episode MP4 (typically 50-150 frames @ 224x224) to uint8 (T, H, W, 3)."""
    frames: list[np.ndarray] = []
    container = av.open(str(mp4_path))
    for frame in container.decode(video=0):
        arr = frame.to_ndarray(format="rgb24")
        if arr.shape[0] != size or arr.shape[1] != size:
            from PIL import Image

            arr = np.asarray(Image.fromarray(arr).resize((size, size), Image.Resampling.BILINEAR), dtype=np.uint8)
        frames.append(arr)
    container.close()
    return np.stack(frames, axis=0)


class WanzerLeRobotEpisodeDataset(Dataset):
    """Fast in-memory LeRobot v2.1 dataset with Action Chunking, OpenPI Augmentation, and View Dropout."""

    def __init__(
        self,
        dataset_dir: Path,
        chunk_size: int = 16,
        image_size: int = 224,
        episode_indices: list[int] | None = None,
        augment: bool = True,
        head_dropout_prob: float = 0.4,
        force_drop_head: bool = False,
        norm_stats: dict[str, list[float]] | None = None,
    ) -> None:
        self.dataset_dir = dataset_dir
        self.chunk_size = chunk_size
        self.image_size = image_size
        self.augment = augment
        self.head_dropout_prob = head_dropout_prob
        self.force_drop_head = force_drop_head

        info = json.loads((dataset_dir / "meta" / "info.json").read_text(encoding="utf-8"))
        chunks_size = int(info.get("chunks_size", 1000))
        tasks_map: dict[int, str] = {}
        for line in (dataset_dir / "meta" / "tasks.jsonl").read_text(encoding="utf-8").splitlines():
            if line.strip():
                row = json.loads(line)
                tasks_map[int(row["task_index"])] = str(row["task"])

        all_ep_rows = [
            json.loads(line)
            for line in (dataset_dir / "meta" / "episodes.jsonl").read_text(encoding="utf-8").splitlines()
            if line.strip()
        ]
        selected_set = set(episode_indices) if episode_indices is not None else None

        self.episodes: list[dict[str, Any]] = []
        self.samples: list[tuple[int, int]] = []  # (local_ep_idx, frame_idx)

        all_states: list[np.ndarray] = []
        all_actions: list[np.ndarray] = []

        for ep_row in all_ep_rows:
            ep_idx = int(ep_row["episode_index"])
            if selected_set is not None and ep_idx not in selected_set:
                continue
            chunk_idx = ep_idx // chunks_size
            pq_path = dataset_dir / "data" / f"chunk-{chunk_idx:03d}" / f"episode_{ep_idx:06d}.parquet"
            exo_mp4 = dataset_dir / "videos" / f"chunk-{chunk_idx:03d}" / "observation.images.exo_ar" / f"episode_{ep_idx:06d}.mp4"
            head_mp4 = dataset_dir / "videos" / f"chunk-{chunk_idx:03d}" / "observation.images.head_ego" / f"episode_{ep_idx:06d}.mp4"

            table = pq.read_table(pq_path)
            states = np.asarray(table["observation.state"].to_pylist(), dtype=np.float32)
            actions = np.asarray(table["action"].to_pylist(), dtype=np.float32)
            task_indices = table["task_index"].to_pylist()
            instruction = tasks_map.get(int(task_indices[0]), str(ep_row.get("tasks", ["attack target"])[0]))

            exo_frames = _load_mp4_frames(exo_mp4, size=image_size)
            head_frames = _load_mp4_frames(head_mp4, size=image_size)
            num_frames = min(len(states), len(actions), len(exo_frames), len(head_frames))
            if num_frames <= 0:
                continue

            local_ep_id = len(self.episodes)
            self.episodes.append(
                {
                    "episode_index": ep_idx,
                    "instruction": instruction,
                    "states": states[:num_frames],
                    "actions": actions[:num_frames],
                    "exo_frames": exo_frames[:num_frames],
                    "head_frames": head_frames[:num_frames],
                    "length": num_frames,
                }
            )
            all_states.append(states[:num_frames])
            all_actions.append(actions[:num_frames])
            for t in range(num_frames):
                self.samples.append((local_ep_id, t))

        if not self.episodes:
            raise RuntimeError(f"No episodes loaded from {dataset_dir}")

        if norm_stats is not None:
            self.norm_stats = norm_stats
        else:
            st_cat = np.concatenate(all_states, axis=0)
            act_cat = np.concatenate(all_actions, axis=0)
            self.norm_stats = {
                "state_mean": st_cat.mean(axis=0).tolist(),
                "state_std": np.maximum(st_cat.std(axis=0), 1e-3).tolist(),
                "action_mean": act_cat.mean(axis=0).tolist(),
                "action_std": np.maximum(act_cat.std(axis=0), 1e-3).tolist(),
            }

        self.state_mean = torch.tensor(self.norm_stats["state_mean"], dtype=torch.float32)
        self.state_std = torch.tensor(self.norm_stats["state_std"], dtype=torch.float32).clamp(min=1e-3)
        self.action_mean = torch.tensor(self.norm_stats["action_mean"], dtype=torch.float32)
        self.action_std = torch.tensor(self.norm_stats["action_std"], dtype=torch.float32).clamp(min=1e-3)

        # OpenPI / ADR-003 differentiated camera augmentations
        self.exo_aug = T.Compose(
            [
                T.RandomResizedCrop(size=(image_size, image_size), scale=(0.92, 1.0), ratio=(0.95, 1.05), antialias=True),
                T.RandomRotation(degrees=5.0),
                T.ColorJitter(brightness=0.25, contrast=0.30, saturation=0.35, hue=0.03),
            ]
        )
        # head_ego: ColorJitter ONLY (no crop/rotation so aim-to-action alignment stays exact)
        self.head_aug = T.ColorJitter(brightness=0.25, contrast=0.30, saturation=0.35, hue=0.03)

    def __len__(self) -> int:
        return len(self.samples)

    def __getitem__(self, idx: int) -> dict[str, Any]:
        ep_id, t = self.samples[idx]
        ep = self.episodes[ep_id]
        length = ep["length"]

        # Extract (chunk_size, 12) future action chunk with terminal-action padding + action_is_pad mask
        end = min(t + self.chunk_size, length)
        chunk_np = ep["actions"][t:end]
        pad_len = self.chunk_size - len(chunk_np)
        is_pad = np.zeros(self.chunk_size, dtype=bool)
        if pad_len > 0:
            last_act = np.repeat(chunk_np[-1:], pad_len, axis=0)
            chunk_np = np.concatenate([chunk_np, last_act], axis=0)
            is_pad[len(ep["actions"][t:end]) :] = True

        exo_t = torch.from_numpy(ep["exo_frames"][t]).permute(2, 0, 1).float() / 255.0
        head_t = torch.from_numpy(ep["head_frames"][t]).permute(2, 0, 1).float() / 255.0

        if self.augment:
            exo_t = self.exo_aug(exo_t).clamp(0.0, 1.0)
            head_t = self.head_aug(head_t).clamp(0.0, 1.0)

        drop_head = self.force_drop_head or (self.augment and random.random() < self.head_dropout_prob)
        if drop_head:
            head_t = torch.zeros_like(head_t)

        state_t = (torch.from_numpy(ep["states"][t]) - self.state_mean) / self.state_std
        action_t = (torch.from_numpy(chunk_np) - self.action_mean) / self.action_std

        return {
            "observation.images.camera1": exo_t,
            "observation.images.camera2": head_t,
            "observation.images.camera1_padding_mask": torch.tensor(True, dtype=torch.bool),
            "observation.images.camera2_padding_mask": torch.tensor(not drop_head, dtype=torch.bool),
            "observation.state": state_t,
            "action": action_t,
            "action_is_pad": torch.from_numpy(is_pad),
            "task": ep["instruction"],
        }


def build_smolvla_policy(
    base_model: str,
    chunk_size: int,
    n_action_steps: int,
    device: torch.device,
) -> Any:
    """Load pretrained lerobot/smolvla_base and adapt its I/O features to Wanzer 10D/12D + dual-camera."""
    from lerobot.configs.types import FeatureType, PolicyFeature
    from lerobot.policies.smolvla.configuration_smolvla import SmolVLAConfig
    from lerobot.policies.smolvla.modeling_smolvla import SmolVLAPolicy

    cfg = SmolVLAConfig.from_pretrained(base_model)
    cfg.chunk_size = chunk_size
    cfg.n_action_steps = n_action_steps
    cfg.empty_cameras = 1  # camera1=exo_ar, camera2=head_ego, +1 empty slot
    cfg.freeze_vision_encoder = True
    cfg.train_expert_only = True
    cfg.input_features = {
        "observation.images.camera1": PolicyFeature(type=FeatureType.VISUAL, shape=(3, 224, 224)),
        "observation.images.camera2": PolicyFeature(type=FeatureType.VISUAL, shape=(3, 224, 224)),
        "observation.state": PolicyFeature(type=FeatureType.STATE, shape=(10,)),
    }
    cfg.output_features = {
        "action": PolicyFeature(type=FeatureType.ACTION, shape=(12,)),
    }

    policy = SmolVLAPolicy.from_pretrained(base_model, config=cfg)
    policy.to(device)
    return policy


def _attach_language_tokens(batch: dict[str, Any], tokenizer: Any, max_len: int, device: torch.device) -> dict[str, Any]:
    out = {k: (v.to(device, non_blocking=True) if torch.is_tensor(v) else v) for k, v in batch.items()}
    if tokenizer is not None:
        enc = tokenizer(
            list(batch["task"]),
            padding="max_length",
            truncation=True,
            max_length=max_len,
            return_tensors="pt",
        )
        out["observation.language.tokens"] = enc["input_ids"].to(device, non_blocking=True)
        out["observation.language.attention_mask"] = enc["attention_mask"].to(dtype=torch.bool, device=device, non_blocking=True)
    return out


@torch.inference_mode()
def evaluate_action_l1(
    policy: Any,
    dataset: WanzerLeRobotEpisodeDataset,
    tokenizer: Any,
    max_len: int,
    device: torch.device,
    max_batches: int = 16,
) -> float:
    """Evaluate unnormalized 12D Action L1 uniformly strided across all validation episodes."""
    policy.eval()
    max_samples = max(1, max_batches * 8)
    stride = max(1, len(dataset) // max_samples)
    eval_indices = list(range(0, len(dataset), stride))[:max_samples]
    subset = torch.utils.data.Subset(dataset, eval_indices)
    loader = DataLoader(subset, batch_size=8, shuffle=False)
    total_l1 = 0.0
    total_elems = 0
    action_std = dataset.action_std.to(device)
    action_mean = dataset.action_mean.to(device)

    for raw_batch in loader:
        batch = _attach_language_tokens(raw_batch, tokenizer, max_len, device)
        with torch.autocast(device_type=device.type, dtype=torch.bfloat16, enabled=(device.type == "cuda")):
            pred_norm = policy.predict_action_chunk(batch)  # (B, K, 12)
        gt_norm = batch["action"]
        k = min(pred_norm.shape[1], gt_norm.shape[1])
        pred_raw = pred_norm[:, :k, :12].float() * action_std + action_mean
        gt_raw = gt_norm[:, :k, :12].float() * action_std + action_mean
        total_l1 += float((pred_raw - gt_raw).abs().sum().item())
        total_elems += int(pred_raw.numel())

    policy.train()
    return total_l1 / max(total_elems, 1)


def _save_checkpoint(policy: Any, norm_stats: dict[str, list[float]], target_dir: Path) -> None:
    target_dir.mkdir(parents=True, exist_ok=True)
    policy.save_pretrained(str(target_dir))
    (target_dir / "wanzer_norm_stats.json").write_text(json.dumps(norm_stats, indent=2), encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description="Fine-tune SmolVLA (450M) on WanzerAR 3DGS LeRobot v2.1 data.")
    parser.add_argument("--dataset-dir", type=Path, required=True, help="Path to LeRobot v2.1 dataset folder.")
    parser.add_argument("--output-dir", type=Path, required=True, help="Checkpoint output directory (gitignored).")
    parser.add_argument("--base-model", type=str, default="lerobot/smolvla_base")
    parser.add_argument("--steps", type=int, default=2000, help="Total optimizer update steps.")
    parser.add_argument("--batch-size", type=int, default=16)
    parser.add_argument("--lr", type=float, default=1e-4)
    parser.add_argument("--chunk-size", type=int, default=16)
    parser.add_argument("--n-action-steps", type=int, default=10)
    parser.add_argument("--head-dropout-prob", type=float, default=0.40, help="View Dropout probability for head_ego.")
    parser.add_argument("--seed", type=int, default=20261225)
    parser.add_argument("--log-every", type=int, default=25)
    parser.add_argument(
        "--eval-every",
        type=int,
        default=500,
        help="Run dual+mono validation and save best/ checkpoint every N steps (0 = final eval only).",
    )
    parser.add_argument("--eval-batches", type=int, default=16, help="Validation batches (batch=8) per eval pass.")
    args = parser.parse_args()

    random.seed(args.seed)
    np.random.seed(args.seed)
    torch.manual_seed(args.seed)

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    info = json.loads((args.dataset_dir / "meta" / "info.json").read_text(encoding="utf-8"))
    total_eps = int(info["total_episodes"])
    all_ep_ids = list(range(total_eps))
    # Hold out 15% (at least 1 ep if >= 4 eps) for validation
    if total_eps >= 4:
        val_count = max(1, round(total_eps * 0.15))
        train_eps = all_ep_ids[:-val_count]
        val_eps = all_ep_ids[-val_count:]
    else:
        train_eps = all_ep_ids
        val_eps = all_ep_ids

    train_ds = WanzerLeRobotEpisodeDataset(
        args.dataset_dir,
        chunk_size=args.chunk_size,
        episode_indices=train_eps,
        augment=True,
        head_dropout_prob=args.head_dropout_prob,
    )
    val_dual_ds = WanzerLeRobotEpisodeDataset(
        args.dataset_dir,
        chunk_size=args.chunk_size,
        episode_indices=val_eps,
        augment=False,
        head_dropout_prob=0.0,
        force_drop_head=False,
        norm_stats=train_ds.norm_stats,
    )
    val_mono_ds = WanzerLeRobotEpisodeDataset(
        args.dataset_dir,
        chunk_size=args.chunk_size,
        episode_indices=val_eps,
        augment=False,
        head_dropout_prob=0.0,
        force_drop_head=True,
        norm_stats=train_ds.norm_stats,
    )

    print(
        f"[train_smolvla] Device={device}, train_eps={len(train_eps)} ({len(train_ds)} frames), "
        f"val_eps={len(val_eps)} ({len(val_dual_ds)} frames), head_dropout={args.head_dropout_prob:.2f}"
    )

    policy = build_smolvla_policy(args.base_model, args.chunk_size, args.n_action_steps, device)
    tokenizer = getattr(policy.model.vlm_with_expert, "processor", None)
    if tokenizer is not None and hasattr(tokenizer, "tokenizer"):
        tokenizer = tokenizer.tokenizer
    max_lang_len = int(getattr(policy.config, "tokenizer_max_length", 48))

    trainable_params = [p for p in policy.parameters() if p.requires_grad]
    total_params = sum(p.numel() for p in policy.parameters())
    trainable_count = sum(p.numel() for p in trainable_params)
    print(f"[train_smolvla] Params: total={total_params/1e6:.1f}M, trainable={trainable_count/1e6:.1f}M")

    optimizer = torch.optim.AdamW(trainable_params, lr=args.lr, betas=(0.9, 0.95), weight_decay=1e-4)
    warmup = max(1, min(100, args.steps // 10))

    def lr_lambda(step: int) -> float:
        if step < warmup:
            return float(step + 1) / float(warmup)
        progress = float(step - warmup) / float(max(1, args.steps - warmup))
        return 0.1 + 0.9 * 0.5 * (1.0 + math.cos(math.pi * progress))

    scheduler = torch.optim.lr_scheduler.LambdaLR(optimizer, lr_lambda)
    loader = DataLoader(train_ds, batch_size=args.batch_size, shuffle=True, drop_last=False, num_workers=0)
    data_iter = iter(loader)

    if device.type == "cuda":
        torch.cuda.reset_peak_memory_stats(device)

    policy.train()
    t_start = time.perf_counter()
    running_loss = 0.0
    loss_history: list[float] = []
    eval_history: list[dict[str, Any]] = []
    best_score = float("inf")
    best_step = 0
    best_val_dual = float("inf")
    best_val_mono = float("inf")

    for step in range(1, args.steps + 1):
        try:
            raw_batch = next(data_iter)
        except StopIteration:
            data_iter = iter(loader)
            raw_batch = next(data_iter)

        batch = _attach_language_tokens(raw_batch, tokenizer, max_lang_len, device)
        optimizer.zero_grad(set_to_none=True)
        with torch.autocast(device_type=device.type, dtype=torch.bfloat16, enabled=(device.type == "cuda")):
            loss, _info = policy.forward(batch)
        loss.backward()
        torch.nn.utils.clip_grad_norm_(trainable_params, 1.0)
        optimizer.step()
        scheduler.step()

        loss_val = float(loss.item())
        running_loss += loss_val
        loss_history.append(loss_val)

        if step == 1 or step % args.log_every == 0 or step == args.steps:
            elapsed = time.perf_counter() - t_start
            avg_loss = running_loss / (1 if step == 1 else min(args.log_every, step))
            running_loss = 0.0
            vram_mb = (torch.cuda.max_memory_allocated(device) / (1024 * 1024)) if device.type == "cuda" else 0.0
            print(
                f"[step {step:5d}/{args.steps}] loss={avg_loss:.4f} lr={scheduler.get_last_lr()[0]:.2e} "
                f"speed={step/max(elapsed,1e-3):.2f} it/s peak_vram={vram_mb:.0f} MB",
                flush=True,
            )

        should_eval = (args.eval_every > 0 and step % args.eval_every == 0) or step == args.steps
        if should_eval:
            val_dual = evaluate_action_l1(
                policy, val_dual_ds, tokenizer, max_lang_len, device, max_batches=args.eval_batches
            )
            val_mono = evaluate_action_l1(
                policy, val_mono_ds, tokenizer, max_lang_len, device, max_batches=args.eval_batches
            )
            combined = 0.5 * (val_dual + val_mono)
            eval_history.append(
                {
                    "step": step,
                    "val_action_l1_dual_cam": round(val_dual, 5),
                    "val_action_l1_mono_exo_only": round(val_mono, 5),
                    "val_action_l1_combined": round(combined, 5),
                }
            )
            improved = combined < best_score
            if improved:
                best_score = combined
                best_step = step
                best_val_dual = val_dual
                best_val_mono = val_mono
                _save_checkpoint(policy, train_ds.norm_stats, args.output_dir / "best")
            print(
                f"[eval step {step:5d}] val_l1_dual={val_dual:.5f} val_l1_mono={val_mono:.5f} "
                f"combined={combined:.5f}{' *BEST*' if improved else ''}",
                flush=True,
            )

    val_l1_dual = eval_history[-1]["val_action_l1_dual_cam"]
    val_l1_mono = eval_history[-1]["val_action_l1_mono_exo_only"]

    _save_checkpoint(policy, train_ds.norm_stats, args.output_dir)

    elapsed_total = time.perf_counter() - t_start
    peak_vram_mb = (torch.cuda.max_memory_allocated(device) / (1024 * 1024)) if device.type == "cuda" else 0.0
    summary = {
        "base_model": args.base_model,
        "dataset_dir": str(args.dataset_dir),
        "output_dir": str(args.output_dir),
        "steps": args.steps,
        "batch_size": args.batch_size,
        "head_dropout_prob": args.head_dropout_prob,
        "train_episodes": len(train_eps),
        "val_episodes": len(val_eps),
        "train_frames": len(train_ds),
        "val_frames": len(val_dual_ds),
        "initial_loss": loss_history[0] if loss_history else 0.0,
        "final_loss": loss_history[-1] if loss_history else 0.0,
        "val_action_l1_dual_cam": val_l1_dual,
        "val_action_l1_mono_exo_only": val_l1_mono,
        "best_step": best_step,
        "best_val_action_l1_dual_cam": round(best_val_dual, 5),
        "best_val_action_l1_mono_exo_only": round(best_val_mono, 5),
        "eval_history": eval_history,
        "elapsed_sec": round(elapsed_total, 2),
        "peak_vram_mb": round(peak_vram_mb, 1),
    }
    (args.output_dir / "train_summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print("=== TRAIN SUMMARY ===", flush=True)
    print(json.dumps(summary, indent=2), flush=True)


if __name__ == "__main__":
    main()
