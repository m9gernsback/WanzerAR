#!/usr/bin/env python
"""Download & validate Depth Anything V2 Metric Indoor Small ONNX for UE 5.9 NNE.

Saves the single-file ONNX into assets/local/models/ (gitignored per AGENTS.md)
and runs an ONNX Runtime smoke test to print exact tensor names, shapes, and
metric depth output range before importing into /Game/AI/Models/ inside UE 5.9.
"""

from __future__ import annotations

import argparse
import os
import shutil
import time
from pathlib import Path

import numpy as np
import onnxruntime as ort
from huggingface_hub import hf_hub_download

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUT = REPO_ROOT / "assets" / "local" / "models" / "DA2_Metric_Indoor_Small_FP16.onnx"
DEFAULT_HF_REPO = "Rishabh12j/depth-anything-v2-metric-indoor-small-ONNX"
DEFAULT_HF_FILE = "onnx/model_fp16.onnx"


def download_model(repo_id: str, filename: str, dest: Path, force: bool = False) -> Path:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists() and dest.stat().st_size > 10_000_000 and not force:
        print(f"[setup_depth_model] Using cached ONNX: {dest} ({dest.stat().st_size / 1e6:.1f} MB)")
        return dest

    print(f"[setup_depth_model] Downloading {repo_id}/{filename} ...")
    cached_path = Path(hf_hub_download(repo_id=repo_id, filename=filename))
    shutil.copy2(cached_path, dest)
    print(f"[setup_depth_model] Saved to {dest} ({dest.stat().st_size / 1e6:.1f} MB)")
    return dest


def validate_model(onnx_path: Path, test_h: int = 518, test_w: int = 518) -> None:
    sess = ort.InferenceSession(str(onnx_path), providers=["CPUExecutionProvider"])
    inputs = sess.get_inputs()
    outputs = sess.get_outputs()
    print("[setup_depth_model] Inputs:")
    for inp in inputs:
        print(f"  - {inp.name}: shape={inp.shape}, type={inp.type}")
    print("[setup_depth_model] Outputs:")
    for out in outputs:
        print(f"  - {out.name}: shape={out.shape}, type={out.type}")

    in_shape = inputs[0].shape
    h = in_shape[2] if isinstance(in_shape[2], int) and in_shape[2] > 0 else test_h
    w = in_shape[3] if isinstance(in_shape[3], int) and in_shape[3] > 0 else test_w

    # Create simple tabletop-like gradient input (ImageNet normalized)
    rng = np.random.default_rng(42)
    dummy = rng.normal(0.0, 0.5, size=(1, 3, h, w)).astype(np.float32)

    t0 = time.perf_counter()
    res = sess.run(None, {inputs[0].name: dummy})
    dt_ms = (time.perf_counter() - t0) * 1000.0
    depth = res[0]
    print(
        f"[setup_depth_model] Smoke test OK ({h}x{w}) in {dt_ms:.1f} ms (CPU): "
        f"out_shape={depth.shape}, dtype={depth.dtype}, "
        f"min={float(depth.min()):.3f} m, max={float(depth.max()):.3f} m, mean={float(depth.mean()):.3f} m"
    )


def main() -> None:
    parser = argparse.ArgumentParser(description="Setup Depth Anything V2 Metric Indoor Small ONNX for WanzerAR")
    parser.add_argument("--repo", default=DEFAULT_HF_REPO)
    parser.add_argument("--file", default=DEFAULT_HF_FILE)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args()

    model_path = download_model(args.repo, args.file, args.out, force=args.force)
    validate_model(model_path)


if __name__ == "__main__":
    main()
