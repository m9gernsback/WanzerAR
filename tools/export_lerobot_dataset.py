"""Compile raw UE 5.9 G3 VLA rollout episodes into a standard LeRobot v2.1 multi-camera dataset.

Reads raw episodes produced by AWanzerVlaDatasetRecorderActor:
    datasets/raw_rollouts/<run_name>/episode_XXXXXX/
        ├── episode_meta.json
        ├── steps.jsonl
        ├── exo_ar/frame_XXXXXX.jpg
        └── head_ego/frame_XXXXXX.jpg

Produces a Hugging Face LeRobot v2.1 dataset compatible with SmolVLA, OpenPI (pi0/pi0.5),
and NVIDIA Isaac GR00T via --rename_map:
    datasets/wanzer_vla_v1/
        ├── meta/
        │   ├── info.json
        │   ├── tasks.jsonl
        │   ├── episodes.jsonl
        │   └── episodes_stats.jsonl
        ├── data/chunk-000/episode_000000.parquet
        └── videos/chunk-000/
            ├── observation.images.exo_ar/episode_000000.mp4
            └── observation.images.head_ego/episode_000000.mp4
"""

from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
from typing import Any

import av
import numpy as np
import pyarrow as pa
import pyarrow.parquet as pq
from PIL import Image

STATE_NAMES = [
    "pos_x_h",
    "pos_y_h",
    "pos_z_h",
    "yaw_sin",
    "yaw_cos",
    "vel_local_x_h",
    "vel_local_y_h",
    "stance_norm",
    "aim_pitch_norm",
    "aim_yaw_norm",
]

ACTION_NAMES = [
    "move_vx_h",
    "move_vy_h",
    "yaw_rate",
    "dash_weight",
    "aim_pitch_norm",
    "aim_yaw_norm",
    "fire_trigger",
    "weapon_id_norm",
    "climb_mantle_trigger",
    "cover_toggle",
    "defend_shield",
    "stop_flag",
]


def encode_frames_to_mp4(frame_paths: list[Path], out_mp4: Path, fps: int, size: int) -> dict[str, Any]:
    """Encode sequential JPEG frames into a standard H.264 yuv420p MP4 via PyAV."""
    out_mp4.parent.mkdir(parents=True, exist_ok=True)
    container = av.open(str(out_mp4), mode="w")
    stream = container.add_stream("libx264", rate=fps)
    ctx = getattr(stream, "cctx", None) or stream.codec_context
    ctx.width = size
    ctx.height = size
    ctx.pix_fmt = "yuv420p"
    ctx.options = {"crf": "18", "preset": "fast"}

    # Accumulate per-channel image stats (normalized [0, 1]) for LeRobot episodes_stats.jsonl
    ch_sum = np.zeros(3, dtype=np.float64)
    ch_sq_sum = np.zeros(3, dtype=np.float64)
    ch_min = np.ones(3, dtype=np.float64)
    ch_max = np.zeros(3, dtype=np.float64)
    total_pixels = 0

    for fp in frame_paths:
        with Image.open(fp) as im:
            rgb = im.convert("RGB")
            if rgb.size != (size, size):
                rgb = rgb.resize((size, size), Image.Resampling.BILINEAR)
            arr = np.asarray(rgb, dtype=np.uint8)

        arr_f = arr.astype(np.float64) / 255.0
        ch_sum += arr_f.sum(axis=(0, 1))
        ch_sq_sum += (arr_f * arr_f).sum(axis=(0, 1))
        ch_min = np.minimum(ch_min, arr_f.min(axis=(0, 1)))
        ch_max = np.maximum(ch_max, arr_f.max(axis=(0, 1)))
        total_pixels += arr.shape[0] * arr.shape[1]

        video_frame = av.VideoFrame.from_ndarray(arr, format="rgb24")
        for packet in stream.encode(video_frame):
            container.mux(packet)

    for packet in stream.encode():
        container.mux(packet)
    container.close()

    mean = ch_sum / max(total_pixels, 1)
    var = np.maximum(ch_sq_sum / max(total_pixels, 1) - mean * mean, 1e-8)
    std = np.sqrt(var)
    # LeRobot image stats shape: (3, 1, 1)
    return {
        "min": [[[float(v)]] for v in ch_min],
        "max": [[[float(v)]] for v in ch_max],
        "mean": [[[float(v)]] for v in mean],
        "std": [[[float(v)]] for v in std],
        "count": [len(frame_paths)],
    }


def compute_vector_stats(mat: np.ndarray) -> dict[str, Any]:
    """Compute LeRobot min/max/mean/std/count for a 2D (T, D) float array."""
    return {
        "min": [float(v) for v in mat.min(axis=0)],
        "max": [float(v) for v in mat.max(axis=0)],
        "mean": [float(v) for v in mat.mean(axis=0)],
        "std": [float(v) for v in np.maximum(mat.std(axis=0), 1e-6)],
        "count": [int(mat.shape[0])],
    }


def save_contact_sheet(sample_pairs: list[tuple[Path, Path, str]], out_png: Path, tile: int = 224) -> None:
    """Render a quick visual contact sheet (top row exo_ar, bottom row head_ego) for human QA."""
    if not sample_pairs:
        return
    cols = len(sample_pairs)
    canvas = Image.new("RGB", (cols * tile, 2 * tile), (16, 18, 22))
    for idx, (exo_p, head_p, _label) in enumerate(sample_pairs):
        with Image.open(exo_p) as exo_im:
            canvas.paste(exo_im.convert("RGB").resize((tile, tile)), (idx * tile, 0))
        with Image.open(head_p) as head_im:
            canvas.paste(head_im.convert("RGB").resize((tile, tile)), (idx * tile, tile))
    out_png.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(out_png)


def compile_lerobot_dataset(
    raw_dirs: list[Path],
    output_dir: Path,
    only_success: bool = False,
    min_frames: int = 8,
    chunks_size: int = 1000,
    max_sync_skew_ms: float = 10.0,
) -> dict[str, Any]:
    ep_dirs: list[Path] = []
    for rd in raw_dirs:
        if not rd.exists():
            continue
        for sub in sorted(rd.glob("episode_*")):
            if (sub / "episode_meta.json").exists() and (sub / "steps.jsonl").exists():
                ep_dirs.append(sub)

    if not ep_dirs:
        raise FileNotFoundError(f"No raw episodes found under {[str(p) for p in raw_dirs]}")

    meta_dir = output_dir / "meta"
    meta_dir.mkdir(parents=True, exist_ok=True)

    task_to_index: dict[str, int] = {}
    episodes_rows: list[dict[str, Any]] = []
    episodes_stats_rows: list[dict[str, Any]] = []
    contact_samples: list[tuple[Path, Path, str]] = []

    global_index = 0
    exported_ep_idx = 0
    dataset_fps: int | None = None
    image_size = 224
    max_observed_skew_ms = 0.0
    skipped_failed = 0
    skipped_short = 0

    for ep_dir in ep_dirs:
        ep_meta = json.loads((ep_dir / "episode_meta.json").read_text(encoding="utf-8"))
        if only_success and not ep_meta.get("success", False):
            skipped_failed += 1
            continue

        raw_lines = [
            json.loads(line)
            for line in (ep_dir / "steps.jsonl").read_text(encoding="utf-8").splitlines()
            if line.strip()
        ]
        if len(raw_lines) < min_frames:
            skipped_short += 1
            continue

        fps = max(1, int(round(float(ep_meta.get("fps", 10.0)))))
        if dataset_fps is None:
            dataset_fps = fps
        image_size = int(ep_meta.get("image_size", 224))

        instruction = str(ep_meta.get("instruction", "")).strip() or str(ep_meta.get("task_key", "default_task"))
        if instruction not in task_to_index:
            task_to_index[instruction] = len(task_to_index)
        task_idx = task_to_index[instruction]

        exo_frames: list[Path] = []
        head_frames: list[Path] = []
        states: list[list[float]] = []
        actions: list[list[float]] = []
        masks: list[list[float]] = []
        timestamps: list[float] = []
        frame_indices: list[int] = []
        ep_indices: list[int] = []
        global_indices: list[int] = []
        task_indices: list[int] = []

        for local_i, row in enumerate(raw_lines):
            src_fidx = int(row["frame_index"])
            exo_p = ep_dir / "exo_ar" / f"frame_{src_fidx:06d}.jpg"
            head_p = ep_dir / "head_ego" / f"frame_{src_fidx:06d}.jpg"
            if not exo_p.exists() or not head_p.exists():
                raise FileNotFoundError(f"Missing frame pair at {ep_dir} frame {src_fidx}")

            skew_ms = abs(float(row.get("exo_timestamp", 0.0)) - float(row.get("head_timestamp", 0.0))) * 1000.0
            max_observed_skew_ms = max(max_observed_skew_ms, skew_ms)
            if skew_ms > max_sync_skew_ms:
                raise ValueError(f"Dual-camera timestamp skew {skew_ms:.2f}ms exceeds {max_sync_skew_ms}ms in {ep_dir}")

            st = [float(v) for v in row["observation_state"]]
            act = [float(v) for v in row["action"]]
            if len(st) != 10 or len(act) != 12:
                raise ValueError(f"Invalid state/action dim ({len(st)}, {len(act)}) in {ep_dir}")
            if any(not math.isfinite(v) for v in st + act):
                raise ValueError(f"Non-finite value in state/action at {ep_dir} frame {src_fidx}")

            m = row.get("image_mask", {"exo_ar": True, "head_ego": True})
            exo_frames.append(exo_p)
            head_frames.append(head_p)
            states.append(st)
            actions.append(act)
            masks.append([1.0 if m.get("exo_ar", True) else 0.0, 1.0 if m.get("head_ego", True) else 0.0])
            timestamps.append(local_i / float(dataset_fps))
            frame_indices.append(local_i)
            ep_indices.append(exported_ep_idx)
            global_indices.append(global_index)
            task_indices.append(task_idx)
            global_index += 1

        chunk_idx = exported_ep_idx // chunks_size
        parquet_path = output_dir / "data" / f"chunk-{chunk_idx:03d}" / f"episode_{exported_ep_idx:06d}.parquet"
        parquet_path.parent.mkdir(parents=True, exist_ok=True)

        table = pa.table(
            {
                "observation.state": pa.array(states, type=pa.list_(pa.float32(), 10)),
                "action": pa.array(actions, type=pa.list_(pa.float32(), 12)),
                "observation.image_mask": pa.array(masks, type=pa.list_(pa.float32(), 2)),
                "timestamp": pa.array(timestamps, type=pa.float32()),
                "frame_index": pa.array(frame_indices, type=pa.int64()),
                "episode_index": pa.array(ep_indices, type=pa.int64()),
                "index": pa.array(global_indices, type=pa.int64()),
                "task_index": pa.array(task_indices, type=pa.int64()),
            }
        )
        pq.write_table(table, parquet_path)

        exo_mp4 = output_dir / "videos" / f"chunk-{chunk_idx:03d}" / "observation.images.exo_ar" / f"episode_{exported_ep_idx:06d}.mp4"
        head_mp4 = output_dir / "videos" / f"chunk-{chunk_idx:03d}" / "observation.images.head_ego" / f"episode_{exported_ep_idx:06d}.mp4"
        exo_stats = encode_frames_to_mp4(exo_frames, exo_mp4, dataset_fps, image_size)
        head_stats = encode_frames_to_mp4(head_frames, head_mp4, dataset_fps, image_size)

        state_np = np.asarray(states, dtype=np.float32)
        action_np = np.asarray(actions, dtype=np.float32)
        mask_np = np.asarray(masks, dtype=np.float32)
        ts_np = np.asarray(timestamps, dtype=np.float32)[:, None]

        episodes_rows.append(
            {
                "episode_index": exported_ep_idx,
                "tasks": [instruction],
                "length": len(raw_lines),
                "scene_id": ep_meta.get("scene_id", "bttf_cafe_v1"),
                "task_key": ep_meta.get("task_key", ""),
                "success": bool(ep_meta.get("success", False)),
                "max_prop_deform_ratio": float(ep_meta.get("max_prop_deform_ratio", 0.0)),
                "any_prop_destroyed": bool(ep_meta.get("any_prop_destroyed", False)),
                "max_prop_displaced_m": float(ep_meta.get("max_prop_displaced_m", 0.0)),
            }
        )
        episodes_stats_rows.append(
            {
                "episode_index": exported_ep_idx,
                "stats": {
                    "observation.state": compute_vector_stats(state_np),
                    "action": compute_vector_stats(action_np),
                    "observation.image_mask": compute_vector_stats(mask_np),
                    "timestamp": compute_vector_stats(ts_np),
                    "observation.images.exo_ar": exo_stats,
                    "observation.images.head_ego": head_stats,
                },
            }
        )

        if len(contact_samples) < 6:
            mid = len(exo_frames) // 2
            contact_samples.append((exo_frames[mid], head_frames[mid], ep_meta.get("task_key", "")))

        exported_ep_idx += 1

    if exported_ep_idx == 0:
        raise RuntimeError("No episodes passed filters for LeRobot export.")

    fps_final = dataset_fps or 10
    total_chunks = (exported_ep_idx + chunks_size - 1) // chunks_size

    video_info = {
        "video.fps": float(fps_final),
        "video.height": image_size,
        "video.width": image_size,
        "video.channels": 3,
        "video.codec": "h264",
        "video.pix_fmt": "yuv420p",
        "video.is_depth_map": False,
        "has_audio": False,
    }

    info = {
        "codebase_version": "v2.1",
        "robot_type": "wanzer_zenith_hw2_wap002",
        "total_episodes": exported_ep_idx,
        "total_frames": global_index,
        "total_tasks": len(task_to_index),
        "total_videos": exported_ep_idx * 2,
        "total_chunks": total_chunks,
        "chunks_size": chunks_size,
        "fps": fps_final,
        "splits": {"train": f"0:{exported_ep_idx}"},
        "data_path": "data/chunk-{episode_chunk:03d}/episode_{episode_index:06d}.parquet",
        "video_path": "videos/chunk-{episode_chunk:03d}/{video_key}/episode_{episode_index:06d}.mp4",
        "features": {
            "observation.images.exo_ar": {
                "dtype": "video",
                "shape": [image_size, image_size, 3],
                "names": ["height", "width", "channels"],
                "info": video_info,
            },
            "observation.images.head_ego": {
                "dtype": "video",
                "shape": [image_size, image_size, 3],
                "names": ["height", "width", "channels"],
                "info": video_info,
            },
            "observation.state": {
                "dtype": "float32",
                "shape": [10],
                "names": STATE_NAMES,
            },
            "action": {
                "dtype": "float32",
                "shape": [12],
                "names": ACTION_NAMES,
            },
            "observation.image_mask": {
                "dtype": "float32",
                "shape": [2],
                "names": ["exo_ar", "head_ego"],
            },
            "timestamp": {"dtype": "float32", "shape": [1], "names": None},
            "frame_index": {"dtype": "int64", "shape": [1], "names": None},
            "episode_index": {"dtype": "int64", "shape": [1], "names": None},
            "index": {"dtype": "int64", "shape": [1], "names": None},
            "task_index": {"dtype": "int64", "shape": [1], "names": None},
        },
    }

    (meta_dir / "info.json").write_text(json.dumps(info, indent=2, ensure_ascii=False), encoding="utf-8")
    (meta_dir / "tasks.jsonl").write_text(
        "\n".join(json.dumps({"task_index": idx, "task": text}, ensure_ascii=False) for text, idx in task_to_index.items()) + "\n",
        encoding="utf-8",
    )
    (meta_dir / "episodes.jsonl").write_text(
        "\n".join(json.dumps(row, ensure_ascii=False) for row in episodes_rows) + "\n",
        encoding="utf-8",
    )
    (meta_dir / "episodes_stats.jsonl").write_text(
        "\n".join(json.dumps(row, ensure_ascii=False) for row in episodes_stats_rows) + "\n",
        encoding="utf-8",
    )

    preview_png = meta_dir / "preview_contact_sheet.png"
    save_contact_sheet(contact_samples, preview_png, tile=image_size)

    return {
        "output_dir": str(output_dir),
        "total_episodes": exported_ep_idx,
        "total_frames": global_index,
        "total_tasks": len(task_to_index),
        "fps": fps_final,
        "max_sync_skew_ms": max_observed_skew_ms,
        "skipped_failed": skipped_failed,
        "skipped_short": skipped_short,
        "preview_png": str(preview_png),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description="Export raw UE 5.9 VLA rollouts to LeRobot v2.1 format.")
    parser.add_argument(
        "--raw-dir",
        type=Path,
        nargs="+",
        required=True,
        help="One or more raw rollout run directories (containing episode_XXXXXX subfolders).",
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=Path("datasets/wanzer_vla_v1"),
        help="Destination LeRobot v2.1 dataset directory (gitignored).",
    )
    parser.add_argument("--only-success", action="store_true", help="Exclude failed/timed-out episodes.")
    parser.add_argument("--min-frames", type=int, default=8, help="Minimum frame count to retain an episode.")
    args = parser.parse_args()

    summary = compile_lerobot_dataset(
        raw_dirs=args.raw_dir,
        output_dir=args.output_dir,
        only_success=args.only_success,
        min_frames=args.min_frames,
    )
    print(json.dumps(summary, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()
