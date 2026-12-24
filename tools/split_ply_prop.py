#!/usr/bin/env python
"""G1 3DGS Local Prop Splitting & Occluded Base Patching Tool.

Reads a standard 3DGS binary little-endian PLY (e.g., Back to the future cafe scene.ply),
extracts interactive props defined in UE LH Z-up cm coordinates, re-centers each prop around
its local 3D bounding-box center (so Chaos RigidBody & Local-Space Niagara SimStage align 1:1),
removes the props from the background PLY, and clones neighboring floor/tabletop splats to
patch the vacated base footprints with zero black holes.

Coordinate convention matching UE 5.9 UGaussianSplatFactory (RH_RDF, ImportScale=100):
    UE.X =  PLY.Z * 100
    UE.Y =  PLY.X * 100
    UE.Z = -PLY.Y * 100

Inverse (UE delta cm -> PLY delta m):
    PLY.X =  UE.Y / 100
    PLY.Y = -UE.Z / 100
    PLY.Z =  UE.X / 100

Outputs (under assets/local/3dgs/bttf_cafe/split/ by default):
    - background.ply          (patched static cafe background)
    - prop_jukebox.ply        (re-centered ~18.8k splats Wurlitzer jukebox)
    - prop_table_caddy.ply    (re-centered ~3.2k splats diner napkin & condiment caddy)
    - split_manifest.json     (UE cm & Protocol RH Z-up m transforms, extents, albedo, mass)
    - verify_split.png        (optional visual verification render if Pillow is installed)
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from dataclasses import dataclass
from typing import Any

import numpy as np

SH_C0 = 0.28209479177387814
FLOATS_PER_SPLAT = 59


@dataclass(frozen=True)
class PropSpec:
    prop_id: str
    label: str
    display_name_zh: str
    # Extraction box in UE LH Z-up cm relative to floor_z
    box_min_ue_cm: tuple[float, float, float]
    box_max_ue_cm: tuple[float, float, float]
    # Neighboring patch donor box (UE cm rel to floor_z) and shift vector (dx, dy, dz) in UE cm
    patch_donor_min_ue_cm: tuple[float, float, float]
    patch_donor_max_ue_cm: tuple[float, float, float]
    patch_shift_ue_cm: tuple[float, float, float]
    mass_kg: float
    proxy_shape: str  # "box" or "cylinder"
    support_surface: str  # "floor" or "tabletop"
    support_z_cm: float


DEFAULT_CAFE_PROPS: list[PropSpec] = [
    PropSpec(
        prop_id="prop_jukebox",
        label="jukebox",
        display_name_zh="复古点唱机",
        box_min_ue_cm=(-202.0, -300.0, 2.0),
        box_max_ue_cm=(-92.0, -230.0, 158.0),
        # Clone adjacent checkerboard diner floor patch immediately in front (+Y) of jukebox
        patch_donor_min_ue_cm=(-202.0, -226.0, -3.5),
        patch_donor_max_ue_cm=(-92.0, -156.0, 2.5),
        patch_shift_ue_cm=(0.0, -74.0, 0.0),
        mass_kg=55.0,
        proxy_shape="box",
        support_surface="floor",
        support_z_cm=0.0,
    ),
    PropSpec(
        prop_id="prop_table_caddy",
        label="table_caddy",
        display_name_zh="桌面调料瓶组",
        box_min_ue_cm=(95.0, -125.0, 75.5),
        box_max_ue_cm=(126.0, -68.0, 95.0),
        # Clone adjacent flat Booth Table 1 tabletop splats (-X) under the removed caddy
        patch_donor_min_ue_cm=(58.0, -125.0, 71.5),
        patch_donor_max_ue_cm=(89.0, -68.0, 76.2),
        patch_shift_ue_cm=(37.0, 0.0, 0.0),
        mass_kg=3.5,
        proxy_shape="box",
        support_surface="tabletop",
        support_z_cm=75.0,
    ),
]


def read_ply(ply_path: str) -> tuple[list[str], np.ndarray]:
    """Read standard 59-float binary little-endian 3DGS PLY."""
    header_lines: list[str] = []
    vertex_count = 0
    with open(ply_path, "rb") as f:
        while True:
            raw = f.readline()
            if not raw:
                raise ValueError(f"Unexpected EOF in PLY header: {ply_path}")
            line = raw.decode("ascii").rstrip("\r\n")
            header_lines.append(line)
            if line.startswith("element vertex "):
                vertex_count = int(line.split()[-1])
            if line == "end_header":
                break
        payload = np.frombuffer(f.read(), dtype="<f4")

    if payload.size < vertex_count * FLOATS_PER_SPLAT:
        raise ValueError(
            f"Truncated PLY payload: expected {vertex_count * FLOATS_PER_SPLAT} floats, got {payload.size}"
        )
    pts = payload[: vertex_count * FLOATS_PER_SPLAT].reshape(vertex_count, FLOATS_PER_SPLAT).copy()
    return header_lines, pts


def write_ply(ply_path: str, header_template: list[str], pts: np.ndarray) -> None:
    """Write standard 59-float binary little-endian 3DGS PLY with updated vertex count."""
    os.makedirs(os.path.dirname(os.path.abspath(ply_path)), exist_ok=True)
    n = int(pts.shape[0])
    out_header = []
    for line in header_template:
        if line.startswith("element vertex "):
            out_header.append(f"element vertex {n}")
        else:
            out_header.append(line)
    header_bytes = ("\n".join(out_header) + "\n").encode("ascii")
    with open(ply_path, "wb") as f:
        f.write(header_bytes)
        f.write(np.ascontiguousarray(pts, dtype="<f4").tobytes())


def ply_to_ue_cm(pts: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Convert PLY RH_RDF meters -> UE LH Z-up cm (matching UGaussianSplatFactory)."""
    ux = pts[:, 2] * 100.0
    uy = pts[:, 0] * 100.0
    uz = -pts[:, 1] * 100.0
    return ux, uy, uz


def ue_delta_cm_to_ply_m(dx_cm: float, dy_cm: float, dz_cm: float) -> tuple[float, float, float]:
    """Convert UE LH Z-up cm offset -> PLY RH_RDF meters offset."""
    return (dy_cm / 100.0, -dz_cm / 100.0, dx_cm / 100.0)


def ue_cm_to_protocol_m(x_cm: float, y_cm: float, z_cm: float) -> list[float]:
    """Match UWanzerCoordConvert::UEPositionToBrainMeters (RH Z-up meters, Y negated)."""
    return [round(x_cm * 0.01, 5), round(-y_cm * 0.01, 5), round(z_cm * 0.01, 5)]


def estimate_floor_z_cm(ux: np.ndarray, uy: np.ndarray, uz: np.ndarray, op_logit: np.ndarray) -> float:
    op = 1.0 / (1.0 + np.exp(-np.clip(op_logit, -20.0, 20.0)))
    valid = (op > 0.25) & np.isfinite(ux) & np.isfinite(uy) & np.isfinite(uz)
    floor_mask = (
        valid
        & (ux >= -400.0)
        & (ux <= 350.0)
        & (uy >= -900.0)
        & (uy <= 450.0)
        & (uz >= -12.0)
        & (uz <= 12.0)
    )
    if floor_mask.sum() == 0:
        return 0.0
    return float(np.median(uz[floor_mask]))


def save_verification_preview(
    out_png: str,
    bg_pts: np.ndarray,
    prop_entries: list[tuple[PropSpec, np.ndarray, tuple[float, float, float]]],
    floor_z: float,
) -> None:
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        return

    ux, uy, uz = ply_to_ue_cm(bg_pts)
    uz_rel = uz - floor_z
    op = 1.0 / (1.0 + np.exp(-np.clip(bg_pts[:, 10], -20.0, 20.0)))
    rgb = np.clip(bg_pts[:, 3:6] * SH_C0 + 0.5, 0.0, 1.0)
    valid = (op > 0.25) & np.isfinite(ux) & np.isfinite(uy) & np.isfinite(uz)

    # Top-down view of patched background (X in [-300, 200], Y in [-360, 180], Z in [-5, 160])
    x_min, x_max = -300.0, 200.0
    y_min, y_max = -360.0, 180.0
    W, H = int(x_max - x_min), int(y_max - y_min)
    img = np.full((H, W, 3), 16, dtype=np.uint8)
    m = valid & (ux >= x_min) & (ux < x_max) & (uy >= y_min) & (uy < y_max) & (uz_rel >= -5.0) & (uz_rel <= 160.0)
    idx = np.where(m)[0]
    idx = idx[np.argsort(uz_rel[idx])]
    px = np.clip((ux[idx] - x_min).astype(int), 0, W - 1)
    py = np.clip((uy[idx] - y_min).astype(int), 0, H - 1)
    img[py, px] = (rgb[idx] * 255).astype(np.uint8)

    im = Image.fromarray(img)
    draw = ImageDraw.Draw(im)
    for spec, p_pts, center_ue in prop_entries:
        x0, y0, _ = spec.box_min_ue_cm
        x1, y1, _ = spec.box_max_ue_cm
        draw.rectangle(
            [(x0 - x_min, y0 - y_min), (x1 - x_min, y1 - y_min)],
            outline=(0, 255, 140),
            width=2,
        )
        draw.text(
            (x0 - x_min + 2, y0 - y_min - 14),
            f"PATCHED: {spec.prop_id} ({len(p_pts)} splats)",
            fill=(0, 255, 140),
        )
    draw.text((8, 6), "Patched Background Top-Down (Props Extracted & Base Filled)", fill=(255, 255, 0))
    im.save(out_png)


def split_scene(input_ply: str, out_dir: str, props: list[PropSpec]) -> dict[str, Any]:
    header, pts = read_ply(input_ply)
    ux, uy, uz = ply_to_ue_cm(pts)
    floor_z = estimate_floor_z_cm(ux, uy, uz, pts[:, 10])
    uz_rel = uz - floor_z
    op = 1.0 / (1.0 + np.exp(-np.clip(pts[:, 10], -20.0, 20.0)))
    rgb_all = np.clip(pts[:, 3:6] * SH_C0 + 0.5, 0.0, 1.0)

    remove_mask = np.zeros(pts.shape[0], dtype=bool)
    patch_chunks: list[np.ndarray] = []
    manifest_props: list[dict[str, Any]] = []
    preview_entries: list[tuple[PropSpec, np.ndarray, tuple[float, float, float]]] = []

    for spec in props:
        x0, y0, z0 = spec.box_min_ue_cm
        x1, y1, z1 = spec.box_max_ue_cm
        in_box = (
            (ux >= x0)
            & (ux <= x1)
            & (uy >= y0)
            & (uy <= y1)
            & (uz_rel >= z0)
            & (uz_rel <= z1)
            & np.isfinite(ux)
            & np.isfinite(uy)
            & np.isfinite(uz)
        )
        prop_mask = in_box & (~remove_mask)
        prop_pts = pts[prop_mask].copy()
        if prop_pts.shape[0] == 0:
            raise RuntimeError(f"Prop '{spec.prop_id}' matched 0 splats in box {spec.box_min_ue_cm}..{spec.box_max_ue_cm}")

        remove_mask |= prop_mask

        # Compute tight visible bounds (1st..99th percentile on visible splats to reject stray floaters)
        vis_local = op[prop_mask] > 0.18
        p_ux = ux[prop_mask]
        p_uy = uy[prop_mask]
        p_uz = uz_rel[prop_mask]
        if vis_local.sum() >= 32:
            bmin = np.array(
                [
                    np.percentile(p_ux[vis_local], 1.5),
                    np.percentile(p_uy[vis_local], 1.5),
                    np.percentile(p_uz[vis_local], 1.0),
                ],
                dtype=np.float64,
            )
            bmax = np.array(
                [
                    np.percentile(p_ux[vis_local], 98.5),
                    np.percentile(p_uy[vis_local], 98.5),
                    np.percentile(p_uz[vis_local], 99.0),
                ],
                dtype=np.float64,
            )
            mean_srgb = rgb_all[prop_mask][vis_local].mean(axis=0)
        else:
            bmin = np.array([p_ux.min(), p_uy.min(), p_uz.min()], dtype=np.float64)
            bmax = np.array([p_ux.max(), p_uy.max(), p_uz.max()], dtype=np.float64)
            mean_srgb = rgb_all[prop_mask].mean(axis=0)

        # Keep bottom seated flush on support surface if close
        if abs(bmin[2] - spec.support_z_cm) < 6.0:
            bmin[2] = spec.support_z_cm

        center_ue = (bmin + bmax) * 0.5
        extents_ue = np.maximum(bmax - bmin, 4.0)

        # Re-center prop splats around (0, 0, 0) in UE space (accounting for global floor_z offset!)
        # When placed in UE at world location (center_ue.x, center_ue.y, center_ue.z),
        # every splat lands at its exact original world position (ux, uy, uz - floor_z).
        shift_ply_x, shift_ply_y, shift_ply_z = ue_delta_cm_to_ply_m(
            float(center_ue[0]),
            float(center_ue[1]),
            float(center_ue[2] + floor_z),
        )
        prop_pts[:, 0] -= np.float32(shift_ply_x)
        prop_pts[:, 1] -= np.float32(shift_ply_y)
        prop_pts[:, 2] -= np.float32(shift_ply_z)

        prop_filename = f"{spec.prop_id}.ply"
        prop_path = os.path.join(out_dir, prop_filename)
        write_ply(prop_path, header, prop_pts)

        # Patch occluded base footprint in background using neighboring floor/tabletop donor splats
        dx0, dy0, dz0 = spec.patch_donor_min_ue_cm
        dx1, dy1, dz1 = spec.patch_donor_max_ue_cm
        donor_mask = (
            (~remove_mask)
            & (ux >= dx0)
            & (ux <= dx1)
            & (uy >= dy0)
            & (uy <= dy1)
            & (uz_rel >= dz0)
            & (uz_rel <= dz1)
        )
        donor_pts = pts[donor_mask].copy()
        if donor_pts.shape[0] > 0:
            psx, psy, psz = ue_delta_cm_to_ply_m(*spec.patch_shift_ue_cm)
            donor_pts[:, 0] += np.float32(psx)
            donor_pts[:, 1] += np.float32(psy)
            donor_pts[:, 2] += np.float32(psz)
            patch_chunks.append(donor_pts)

        # Convert mean sRGB -> Linear RGB for Niagara debris/splash tinting
        mean_linear = np.where(
            mean_srgb <= 0.04045,
            mean_srgb / 12.92,
            np.power((mean_srgb + 0.055) / 1.055, 2.4),
        )

        manifest_props.append(
            {
                "prop_id": spec.prop_id,
                "label": spec.label,
                "display_name_zh": spec.display_name_zh,
                "ply_file": prop_filename,
                "num_splats": int(prop_pts.shape[0]),
                "patch_splats_added": int(donor_pts.shape[0]),
                "world_center_ue_cm": [round(float(v), 3) for v in center_ue],
                "world_center_protocol_m": ue_cm_to_protocol_m(
                    float(center_ue[0]), float(center_ue[1]), float(center_ue[2])
                ),
                "size_ue_cm": [round(float(v), 3) for v in extents_ue],
                "mass_kg": spec.mass_kg,
                "proxy_shape": spec.proxy_shape,
                "support_surface": spec.support_surface,
                "support_z_cm": spec.support_z_cm,
                "mean_albedo_linear_rgb": [round(float(v), 4) for v in mean_linear],
            }
        )
        preview_entries.append((spec, prop_pts, (float(center_ue[0]), float(center_ue[1]), float(center_ue[2]))))
        print(
            f"[split_ply_prop] Extracted {spec.prop_id}: {prop_pts.shape[0]} splats, "
            f"center_ue=({center_ue[0]:.1f}, {center_ue[1]:.1f}, {center_ue[2]:.1f}) cm, "
            f"size=({extents_ue[0]:.1f}x{extents_ue[1]:.1f}x{extents_ue[2]:.1f}) cm, "
            f"base_patch=+{donor_pts.shape[0]} splats"
        )

    bg_pts = pts[~remove_mask]
    if patch_chunks:
        bg_pts = np.concatenate([bg_pts, *patch_chunks], axis=0)

    bg_path = os.path.join(out_dir, "background.ply")
    write_ply(bg_path, header, bg_pts)

    manifest: dict[str, Any] = {
        "schema_version": "0.1.0",
        "source_ply": os.path.abspath(input_ply),
        "source_num_splats": int(pts.shape[0]),
        "floor_z_cm": round(floor_z, 4),
        "background_ply": "background.ply",
        "background_num_splats": int(bg_pts.shape[0]),
        "props": manifest_props,
    }
    manifest_path = os.path.join(out_dir, "split_manifest.json")
    with open(manifest_path, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)

    preview_png = os.path.join(out_dir, "verify_split_topdown.png")
    save_verification_preview(preview_png, bg_pts, preview_entries, floor_z)

    print(
        f"[split_ply_prop] Wrote patched background.ply ({bg_pts.shape[0]} splats) "
        f"and {len(manifest_props)} props -> {out_dir}"
    )
    return manifest


def main(argv: list[str] | None = None) -> int:
    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), os.pardir))
    default_in = os.path.join(repo_root, "assets", "local", "3dgs", "bttf_cafe", "scene.ply")
    default_out = os.path.join(repo_root, "assets", "local", "3dgs", "bttf_cafe", "split")

    parser = argparse.ArgumentParser(description="Split interactive 3DGS props from a PLY scene and patch occluded bases.")
    parser.add_argument("--input", default=default_in, help="Input 3DGS scene.ply path")
    parser.add_argument("--out-dir", default=default_out, help="Output directory for background.ply, prop_*.ply & manifest")
    args = parser.parse_args(argv)

    if not os.path.exists(args.input):
        print(f"ERROR: Input PLY not found: {args.input}", file=sys.stderr)
        return 1

    split_scene(args.input, args.out_dir, DEFAULT_CAFE_PROPS)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
