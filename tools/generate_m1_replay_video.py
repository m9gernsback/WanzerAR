#!/usr/bin/env python
"""Generate a deterministic, photoreal-styled L2 offline tabletop replay video (.mp4)
for WanzerAR M1 verification (WmfMedia + NNE DA2_Metric_Indoor_Small + Depth Occlusion).

Scene features:
  - Perspective wooden desk surface with realistic studio lighting gradient & soft shadows
  - Left foreground ceramic coffee mug (~0.65 m from camera)
  - Right mid-table stacked hardcover books (~1.05 m from camera)
  - Rear monitor stand & desk wall (~1.7 m from camera)
  - Animated realistic foreground hand sweeping smoothly across the front of the desk
    (seconds 2.0..7.5) to test real-time dynamic depth occlusion in front of Zenith HW2.

Output: assets/local/videos/tabletop_replay_m1.mp4 (1280x720, 30 fps, 10 s, H.264/mp4v)
"""

from __future__ import annotations

import argparse
from pathlib import Path

import cv2
import numpy as np

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUT = REPO_ROOT / "assets" / "local" / "videos" / "tabletop_replay_m1.mp4"


def render_static_background(w: int, h: int) -> np.ndarray:
    img = np.zeros((h, w, 3), dtype=np.uint8)
    horizon = int(h * 0.34)

    # 1. Rear office wall with subtle warm studio gradient
    for y in range(horizon):
        t = y / max(horizon - 1, 1)
        b = int(52 + 26 * t)
        g = int(56 + 28 * t)
        r = int(62 + 30 * t)
        img[y, :] = (b, g, r)

    # Rear monitor silhouette + stand for clear depth cue (~1.7 m away)
    cv2.rectangle(img, (int(w * 0.28), int(h * 0.04)), (int(w * 0.72), int(h * 0.28)), (32, 34, 38), -1)
    cv2.rectangle(img, (int(w * 0.295), int(h * 0.055)), (int(w * 0.705), int(h * 0.265)), (68, 76, 88), -1)
    cv2.rectangle(img, (int(w * 0.48), int(h * 0.28)), (int(w * 0.52), int(h * 0.36)), (40, 42, 46), -1)
    cv2.ellipse(img, (int(w * 0.50), int(h * 0.36)), (78, 12), 0, 0, 360, (46, 48, 52), -1)

    # 2. Perspective wooden tabletop (warm oak tones + wood grain + perspective grid cues)
    yy = np.linspace(0.0, 1.0, h - horizon)[:, None]
    xx = np.linspace(-1.0, 1.0, w)[None, :]
    grain = (
        np.sin(yy * 48.0 + np.sin(xx * 6.0) * 1.5) * 6.0
        + np.sin(yy * 140.0 + xx * 3.0) * 3.0
    )
    vignette = 1.0 - 0.18 * (xx ** 2)
    desk_r = np.clip((148 + 38 * yy + grain) * vignette, 0, 255).astype(np.uint8)
    desk_g = np.clip((118 + 30 * yy + grain * 0.8) * vignette, 0, 255).astype(np.uint8)
    desk_b = np.clip((88 + 20 * yy + grain * 0.6) * vignette, 0, 255).astype(np.uint8)
    img[horizon:, :, 0] = desk_b
    img[horizon:, :, 1] = desk_g
    img[horizon:, :, 2] = desk_r

    # Subtle desk mat in the center where Zenith walks
    mat_pts = np.array(
        [
            [int(w * 0.24), int(h * 0.45)],
            [int(w * 0.76), int(h * 0.45)],
            [int(w * 0.88), int(h * 0.90)],
            [int(w * 0.12), int(h * 0.90)],
        ],
        dtype=np.int32,
    )
    overlay = img.copy()
    cv2.fillPoly(overlay, [mat_pts], (56, 58, 62))
    cv2.polylines(overlay, [mat_pts], True, (82, 85, 90), 2, cv2.LINE_AA)
    cv2.addWeighted(overlay, 0.72, img, 0.28, 0, img)

    # 3. Right mid-table hardcover book stack (~1.05 m)
    # Soft contact shadow
    cv2.ellipse(img, (int(w * 0.76), int(h * 0.66)), (120, 34), 0, 0, 360, (38, 36, 34), -1)
    # Bottom navy book
    book1_top = np.array([[850, 370], [1070, 360], [1110, 445], [875, 460]], dtype=np.int32)
    book1_front = np.array([[875, 460], [1110, 445], [1110, 495], [875, 510]], dtype=np.int32)
    book1_side = np.array([[850, 370], [875, 460], [875, 510], [850, 418]], dtype=np.int32)
    cv2.fillPoly(img, [book1_front], (185, 190, 196))  # pages
    cv2.fillPoly(img, [book1_side], (78, 52, 34))
    cv2.fillPoly(img, [book1_top], (112, 74, 46))
    # Top crimson book
    book2_top = np.array([[870, 326], [1058, 318], [1092, 398], [892, 410]], dtype=np.int32)
    book2_front = np.array([[892, 410], [1092, 398], [1092, 438], [892, 450]], dtype=np.int32)
    book2_side = np.array([[870, 326], [892, 410], [892, 450], [870, 366]], dtype=np.int32)
    cv2.fillPoly(img, [book2_front], (202, 206, 210))
    cv2.fillPoly(img, [book2_side], (44, 48, 128))
    cv2.fillPoly(img, [book2_top], (62, 68, 168))

    # 4. Left foreground ceramic coffee mug (~0.62 m -> strong foreground occluder!)
    mug_cx, mug_cy = int(w * 0.24), int(h * 0.70)
    mug_rw, mug_rh = 68, 26
    mug_h = 165
    # Contact shadow
    cv2.ellipse(img, (mug_cx + 22, mug_cy + 14), (mug_rw + 18, mug_rh + 6), 0, 0, 360, (30, 30, 32), -1)
    # Handle
    cv2.ellipse(img, (mug_cx - mug_rw - 6, mug_cy - mug_h // 2 + 8), (34, 48), 0, 80, 280, (215, 218, 224), 16, cv2.LINE_AA)
    # Cylindrical body with horizontal shading gradient
    for dx in range(-mug_rw, mug_rw + 1):
        nx = dx / float(mug_rw)
        shade = 0.62 + 0.38 * max(0.0, np.cos((nx - 0.28) * 1.45))
        spec = 0.22 * (max(0.0, np.cos((nx - 0.35) * 4.5)) ** 6)
        c = np.clip(np.array([218, 222, 228]) * shade + spec * 255.0, 0, 255).astype(np.uint8)
        y_bot = int(mug_cy + mug_rh * np.sqrt(max(0.0, 1.0 - nx * nx)))
        y_top = int(mug_cy - mug_h + mug_rh * np.sqrt(max(0.0, 1.0 - nx * nx)))
        cv2.line(img, (mug_cx + dx, y_top), (mug_cx + dx, y_bot), tuple(int(v) for v in c), 1)
    # Rim & dark coffee inside
    cv2.ellipse(img, (mug_cx, mug_cy - mug_h), (mug_rw, mug_rh), 0, 0, 360, (236, 238, 242), -1, cv2.LINE_AA)
    cv2.ellipse(img, (mug_cx, mug_cy - mug_h + 4), (mug_rw - 9, mug_rh - 5), 0, 0, 360, (34, 48, 72), -1, cv2.LINE_AA)

    return img


def draw_foreground_hand(frame: np.ndarray, t_sec: float) -> None:
    """Animate a close-range human hand sweeping across the lower-center foreground
    between t=2.0s and t=8.0s so Depth Anything predicts a ~0.40 m occluder in front of Zenith."""
    if t_sec < 1.8 or t_sec > 8.2:
        return

    h, w = frame.shape[:2]
    phase = (t_sec - 1.8) / 6.4  # 0..1
    # Smooth horizontal sweep from right edge across center and back
    cx = int(w * (0.85 - 0.50 * np.sin(phase * np.pi)))
    cy = int(h * (0.78 - 0.10 * np.sin(phase * np.pi)))

    skin_base = (145, 178, 218)
    skin_shadow = (108, 138, 176)
    skin_hi = (168, 202, 238)

    # Soft cast shadow on desk
    shadow_layer = frame.copy()
    cv2.ellipse(shadow_layer, (cx + 28, cy + 55), (105, 45), -12, 0, 360, (25, 25, 28), -1)
    cv2.addWeighted(shadow_layer, 0.45, frame, 0.55, 0, frame)

    # Forearm entering from bottom-right
    arm_pts = np.array(
        [[cx + 35, cy + 40], [cx + 150, h + 20], [cx + 260, h + 20], [cx + 100, cy - 10]],
        dtype=np.int32,
    )
    cv2.fillPoly(frame, [arm_pts], skin_shadow, cv2.LINE_AA)

    # Palm
    cv2.ellipse(frame, (cx, cy), (76, 60), -18, 0, 360, skin_base, -1, cv2.LINE_AA)
    cv2.ellipse(frame, (cx - 10, cy - 10), (54, 38), -18, 0, 360, skin_hi, -1, cv2.LINE_AA)

    # Four fingers + thumb reaching left-upward
    fingers = [
        ((-55, -38), (-128, -72), 18),
        ((-42, -52), (-120, -108), 18),
        ((-18, -56), (-86, -124), 17),
        ((10, -48), (-42, -112), 15),
        ((-58, 12), (-118, 24), 19),
    ]
    for (sx, sy), (ex, ey), rad in fingers:
        cv2.line(frame, (cx + sx, cy + sy), (cx + ex, cy + ey), skin_base, rad * 2, cv2.LINE_AA)
        cv2.line(frame, (cx + sx - 2, cy + sy - 4), (cx + ex - 2, cy + ey - 4), skin_hi, max(rad - 5, 4), cv2.LINE_AA)


def generate_video(out_path: Path, width: int = 1280, height: int = 720, fps: int = 30, duration_s: float = 10.0) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    bg = render_static_background(width, height)

    # Prefer avc1/H264 for Windows WmfMedia compatibility, fallback to mp4v
    writer = None
    used_codec = None
    for codec in ("avc1", "H264", "mp4v"):
        fourcc = cv2.VideoWriter_fourcc(*codec)
        candidate = cv2.VideoWriter(str(out_path), fourcc, float(fps), (width, height))
        if candidate.isOpened():
            writer = candidate
            used_codec = codec
            break

    if writer is None:
        raise RuntimeError(f"Failed to open cv2.VideoWriter for {out_path}")

    total_frames = int(fps * duration_s)
    for i in range(total_frames):
        frame = bg.copy()
        t_sec = i / float(fps)
        draw_foreground_hand(frame, t_sec)
        writer.write(frame)

    writer.release()
    size_mb = out_path.stat().st_size / 1e6
    print(f"[generate_m1_replay_video] Wrote {out_path} ({width}x{height} @ {fps}fps, {duration_s:.1f}s, codec={used_codec}, {size_mb:.2f} MB)")


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate M1 L2 offline tabletop replay video")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--fps", type=int, default=30)
    parser.add_argument("--duration", type=float, default=10.0)
    args = parser.parse_args()
    generate_video(args.out, args.width, args.height, args.fps, args.duration)


if __name__ == "__main__":
    main()
