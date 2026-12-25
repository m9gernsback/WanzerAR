"""Binary RGB-D keyframe parser and 2D->3D RH Z-up metric back-projection."""

from __future__ import annotations

import json
import math
import struct
from dataclasses import dataclass, field


@dataclass
class ParsedKeyframe:
    frame_id: str
    timestamp_ms: int
    width: int
    height: int
    intrinsics: tuple[float, float, float, float]  # fx, fy, cx, cy
    camera_pos_m: tuple[float, float, float]  # RH Z-up meters
    camera_yaw_rad: float
    camera_pitch_rad: float
    camera_roll_rad: float
    rgb_jpeg: bytes
    depth_mm: list[int] = field(default_factory=list)
    head_rgb_jpeg: bytes | None = None
    image_mask: dict[str, bool] = field(default_factory=lambda: {"exo_ar": True, "head_ego": False})

    @property
    def has_depth(self) -> bool:
        return len(self.depth_mm) == self.width * self.height and self.width > 0 and self.height > 0

    def sample_depth_m(self, u: float, v: float) -> float | None:
        if not self.has_depth:
            return None
        ix = max(0, min(self.width - 1, round(u)))
        iy = max(0, min(self.height - 1, round(v)))
        mm = self.depth_mm[iy * self.width + ix]
        return (mm * 0.001) if mm > 0 else None


def parse_binary_keyframe(raw: bytes) -> ParsedKeyframe:
    """Parse UE binary keyframe packet: [uint32_le header_len][JSON][JPEG][optional uint16 mm depth].

    Also gracefully accepts a raw JPEG blob for backward compatibility with lightweight clients.
    """
    if len(raw) >= 2 and raw[0] == 0xFF and raw[1] == 0xD8:
        return ParsedKeyframe(
            frame_id="raw-jpeg",
            timestamp_ms=0,
            width=640,
            height=360,
            intrinsics=(520.0, 520.0, 320.0, 180.0),
            camera_pos_m=(0.0, 0.0, 0.5),
            camera_yaw_rad=0.0,
            camera_pitch_rad=0.0,
            camera_roll_rad=0.0,
            rgb_jpeg=raw,
        )

    if len(raw) < 4:
        raise ValueError("Binary keyframe packet too short (< 4 bytes)")

    (header_len,) = struct.unpack_from("<I", raw, 0)
    if header_len == 0 or 4 + header_len > len(raw):
        raise ValueError(f"Invalid keyframe header length: {header_len}")

    header = json.loads(raw[4 : 4 + header_len].decode("utf-8"))
    rgb_len = int(header.get("rgbBytes", len(raw) - 4 - header_len))
    depth_len = int(header.get("depthBytes", 0))
    head_rgb_len = int(header.get("headRgbBytes", 0))

    rgb_start = 4 + header_len
    rgb_end = rgb_start + rgb_len
    if rgb_end > len(raw):
        raise ValueError("Binary keyframe truncated inside RGB payload")
    rgb_jpeg = raw[rgb_start:rgb_end]

    depth_mm: list[int] = []
    depth_end = rgb_end + depth_len
    if depth_len > 0 and depth_end <= len(raw):
        count = depth_len // 2
        depth_mm = list(struct.unpack_from(f"<{count}H", raw, rgb_end))

    head_rgb_jpeg: bytes | None = None
    if head_rgb_len > 0 and depth_end + head_rgb_len <= len(raw):
        head_rgb_jpeg = raw[depth_end : depth_end + head_rgb_len]

    raw_mask = header.get("imageMask")
    if isinstance(raw_mask, dict):
        image_mask = {
            "exo_ar": bool(raw_mask.get("exo_ar", True)),
            "head_ego": bool(raw_mask.get("head_ego", head_rgb_jpeg is not None)),
        }
    else:
        image_mask = {"exo_ar": True, "head_ego": head_rgb_jpeg is not None}

    intr = header.get("intrinsics", [520.0, 520.0, 320.0, 180.0])
    pose = header.get("cameraPoseWorld", {})
    pos = pose.get("position", [0.0, 0.0, 0.5])

    return ParsedKeyframe(
        frame_id=str(header.get("frameId", "kf-unknown")),
        timestamp_ms=int(header.get("timestampMs", 0)),
        width=int(header.get("width", 160)),
        height=int(header.get("height", 90)),
        intrinsics=(float(intr[0]), float(intr[1]), float(intr[2]), float(intr[3])),
        camera_pos_m=(float(pos[0]), float(pos[1]), float(pos[2])),
        camera_yaw_rad=float(pose.get("yawRad", 0.0)),
        camera_pitch_rad=float(pose.get("pitchRad", 0.0)),
        camera_roll_rad=float(pose.get("rollRad", 0.0)),
        rgb_jpeg=rgb_jpeg,
        depth_mm=depth_mm,
        head_rgb_jpeg=head_rgb_jpeg,
        image_mask=image_mask,
    )


def backproject_pixel_to_world_m(
    u: float,
    v: float,
    depth_m: float,
    intrinsics: tuple[float, float, float, float],
    camera_pos_m: tuple[float, float, float],
    camera_yaw_rad: float,
    camera_pitch_rad: float,
) -> tuple[float, float, float]:
    """Unproject pixel (u, v) + metric depth into Protocol RH Z-up world coordinates (meters).

    Camera local frame (Protocol RH Z-up):
      +X forward (optical axis), -Y right, +Z up.
    OpenCV pixel axes:
      u increases rightward (-Y_cam), v increases downward (-Z_cam).
    """
    fx, fy, cx, cy = intrinsics
    x_cam = depth_m
    y_cam = -((u - cx) / max(fx, 1e-6)) * depth_m
    z_cam = -((v - cy) / max(fy, 1e-6)) * depth_m

    # Pitch around local Y (positive pitch looks upward: +X tilts toward +Z)
    cp, sp = math.cos(camera_pitch_rad), math.sin(camera_pitch_rad)
    x_p = x_cam * cp - z_cam * sp
    y_p = y_cam
    z_p = x_cam * sp + z_cam * cp

    # Yaw around world +Z (RH counter-clockwise)
    cyaw, syaw = math.cos(camera_yaw_rad), math.sin(camera_yaw_rad)
    wx = camera_pos_m[0] + (x_p * cyaw - y_p * syaw)
    wy = camera_pos_m[1] + (x_p * syaw + y_p * cyaw)
    wz = camera_pos_m[2] + z_p
    return (round(wx, 4), round(wy, 4), round(wz, 4))
