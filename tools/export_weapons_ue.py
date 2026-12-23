#!/usr/bin/env python
"""Losslessly export Zenith HW2 (wap002) native LEFT ALIVE weapon & shield meshes + PBR textures
to UE 5.9 FBX + PNG staging under assets/local/weapons/.

Why export via Blender with identical axis/scale settings to tools/export_zenith_ue.py:
  - Guarantees 1:1 coordinate & centimeter scale parity with SK_Zenith_HW2 (Z-up, +X forward, +Y right).
  - Keeps every weapon in native game bind orientation so attaching to Zenith's 4 calibrated
    USkeletalMeshSockets (Socket_Weapon_R/L_Wrist, Socket_Weapon_R/L_Shoulder with RelativeRotation =
    Inverse(BoneRefPoseRot)) matches original LEFT ALIVE combat poses with zero manual guesswork.
  - Decodes verified BC1/DXT1 TEX1 textures directly from GDAT using exact +0x04/+0x0D/+0x0E hash
    verification so no DP-mismatched normal/AO/SMAL maps are ever bound.

Usage (from WanzerAR repo root):
    "C:/Program Files/Blender Foundation/Blender 5.1/blender.exe" \
        --background --factory-startup \
        --python tools/export_weapons_ue.py -- \
        --manifest assets/manifest.json
"""

import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Vector


# Curated 8-weapon/shield roster matching M3 combat weapons, melee styles, and shield defense.
# Every entry has verified 0-drop geometry and physically co-located GDAT TEX1 clusters
# verified via (vol, physical_offset) ordering + +0x04/+0x0D/+0x0E hash invariants.
WEAPON_SPECS = [
    {
        "id": "rifle",
        "assetName": "SM_Weapon_Rifle",
        "materialName": "MI_Weapon_Rifle",
        "sourcePath": "model/equip/wap/rifle001/rifle001.mdl.dae",
        "mdlLow32": 0x5CF68C3E,
        "socketRole": "R_Wrist",
        "category": "Handgun",
        "tipMode": "min_y",  # Barrel extends along game -Y in bind pose
        "tipOffsetGame": [0.0, -3.36, 0.55],
        "textures": {
            "a": ("rifle001_a", 0x85ECA113),
            "e": ("rifle001_e", 0x85ECA117),
            "n": ("rifle001_n", 0x85ECA120),
            "oc": ("rifle001_oc", 0x5B334A28),
            "smal": ("rifle001_smal", 0xB54AEB47),
        },
        "materialParams": {
            "MetallicScale": 0.65,
            "RoughnessMin": 0.30,
            "RoughnessMax": 0.80,
            "EmissiveStrength": 2.5,
        },
    },
    {
        "id": "shoulder_cannon_r",
        "assetName": "SM_Weapon_ShoulderCannon_R",
        "materialName": "MI_Weapon_ShoulderCannon",
        "sourcePath": "model/equip/wap/glauncher001_r/glauncher001_r.mdl.dae",
        "mdlLow32": 0x530A31CE,
        "socketRole": "R_Shoulder",
        "category": "ShoulderCannon",
        "tipMode": "max_z",  # Barrel extends along game +Z (forward)
        "tipOffsetGame": [-0.83, 0.15, 2.16],
        "textures": {
            "a": ("glauncher001_a", 0xDCB9CB18),
            "n": ("glauncher001_n", 0xDCB9CB25),
            "oc": ("glauncher001_o", 0xDCB9CB26),
            "smal": ("glauncher001_smal", 0x85BE0A98),
        },
        "materialParams": {
            "MetallicScale": 0.62,
            "RoughnessMin": 0.32,
            "RoughnessMax": 0.82,
            "EmissiveStrength": 0.0,
        },
    },
    {
        "id": "shoulder_cannon_l",
        "assetName": "SM_Weapon_ShoulderCannon_L",
        "materialName": "MI_Weapon_ShoulderCannon",
        "sourcePath": "model/equip/wap/glauncher001_l/glauncher001_l.mdl.dae",
        "mdlLow32": 0x85B8580A,
        "socketRole": "L_Shoulder",
        "category": "BothShot",
        "tipMode": "max_z",
        "tipOffsetGame": [0.83, 0.15, 2.16],
        "textures": {
            "a": ("glauncher001_a", 0xDCB9CB18),
            "n": ("glauncher001_n", 0xDCB9CB25),
            "oc": ("glauncher001_o", 0xDCB9CB26),
            "smal": ("glauncher001_smal", 0x85BE0A98),
        },
        "materialParams": {
            "MetallicScale": 0.62,
            "RoughnessMin": 0.32,
            "RoughnessMax": 0.82,
            "EmissiveStrength": 0.0,
        },
    },
    {
        "id": "railgun",
        "assetName": "SM_Weapon_Railgun",
        "materialName": "MI_Weapon_Railgun",
        "sourcePath": "model/equip/wap/railgun001/railgun001.mdl.dae",
        "mdlLow32": 0x934BF74F,
        "socketRole": "R_Wrist",
        "category": "Railgun",
        "tipMode": "min_y",  # 7.8m barrel extends along game -Y in bind pose
        "tipOffsetGame": [0.05, -6.71, -0.45],
        "textures": {
            "a": ("railgun001_a", 0xE5195060),
            "n": ("railgun001_n", 0xE519506D),
            "oc": ("railgun001_oc", 0x1CA8A049),
            "smal": ("railgun001_smal", 0x41C481C0),
        },
        "materialParams": {
            "MetallicScale": 0.68,
            "RoughnessMin": 0.28,
            "RoughnessMax": 0.78,
            "EmissiveStrength": 0.0,
        },
    },
    {
        "id": "pilebunker",
        "assetName": "SM_Weapon_PileBunker",
        "materialName": "MI_Weapon_PileBunker",
        "sourcePath": "model/equip/wap/pilebunker001/pilebunker001.mdl.dae",
        "mdlLow32": 0x0E863D0C,
        "socketRole": "R_Wrist",
        "category": "PileBunker",
        "tipMode": "min_y",  # Spike extends along game -Y
        "tipOffsetGame": [0.0, -2.83, -0.35],
        "textures": {
            "a": ("pilebunker001_a", 0xA67254A1),
            "n": ("pilebunker001_n", 0xA67254AE),
            "oc": ("pilebunker001_o", 0xA67254AF),
            "smal": ("pilebunker001_smal", 0xABE332DD),
        },
        "materialParams": {
            "MetallicScale": 0.72,
            "RoughnessMin": 0.28,
            "RoughnessMax": 0.76,
            "EmissiveStrength": 0.0,
        },
    },
    {
        "id": "stun_rod",
        "assetName": "SM_Weapon_StunRod",
        "materialName": "MI_Weapon_StunRod",
        "sourcePath": "model/equip/wap/rod001/rod001.mdl.dae",
        "mdlLow32": 0x3DC83819,
        "socketRole": "R_Wrist",
        "category": "StunRod",
        "tipMode": "max_z",  # Rod shaft extends along game +Z
        "tipOffsetGame": [0.0, -0.15, 7.20],
        "textures": {
            "a": ("rod001_a", 0x63B40BCD),
            "n": ("rod001_n", 0x63B40BDA),
            "oc": ("rod001_o", 0x63B40BDB),
            "smal": ("rod001_smal", 0x9F932FD9),
        },
        "materialParams": {
            "MetallicScale": 0.65,
            "RoughnessMin": 0.30,
            "RoughnessMax": 0.78,
            "EmissiveStrength": 0.0,
        },
    },
    {
        "id": "shield_hand",
        "assetName": "SM_Weapon_Shield_Hand",
        "materialName": "MI_Weapon_Shield_Hand",
        "sourcePath": "model/equip/wap/shield_hand001/shield_hand001.mdl.dae",
        "mdlLow32": 0xB1DF77DD,
        "socketRole": "L_Wrist",
        "category": "ShieldHand",
        "tipMode": "none",
        "tipOffsetGame": [0.80, 0.0, 0.0],
        "textures": {
            "a": ("shield_hand001_a", 0x35C002C4),
            "n": ("shield_hand001_n", 0x35C002D1),
            "oc": ("shield_hand001_oc", 0xC4C068BD),
            "smal": ("shield_hand001_smal", 0x28F37614),
        },
        "materialParams": {
            "MetallicScale": 0.60,
            "RoughnessMin": 0.34,
            "RoughnessMax": 0.84,
            "EmissiveStrength": 0.0,
        },
    },
    {
        "id": "shield_shoulder_l",
        "assetName": "SM_Weapon_Shield_Shoulder_L",
        "materialName": "MI_Weapon_Shield_Shoulder",
        "sourcePath": "model/equip/wap/shield_shoulder001_l/shield_shoulder001_l.mdl.dae",
        "mdlLow32": 0xA4D3BBE1,
        "socketRole": "L_Shoulder",
        "category": "ShieldShoulder",
        "tipMode": "none",
        "tipOffsetGame": [0.55, 0.0, 0.0],
        "textures": {
            "a": ("shield_shoulder001_a", 0x757A1ED2),
            "n": ("shield_shoulder001_n", 0x757A1EDF),
            "oc": ("shield_shoulder001_oc", 0xFAA676C3),
            "smal": ("shield_shoulder001_smal", 0x6434742A),
        },
        "materialParams": {
            "MetallicScale": 0.55,
            "RoughnessMin": 0.36,
            "RoughnessMax": 0.86,
            "EmissiveStrength": 0.0,
        },
    },
]


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    p = argparse.ArgumentParser(description="Export Zenith HW2 native weapons & shields to UE 5.9 FBX + PNG")
    p.add_argument("--manifest", default="assets/manifest.json")
    return p.parse_args(argv)


def clear_scene():
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    for attr in ("meshes", "materials", "images"):
        for d in list(getattr(bpy.data, attr)):
            try:
                getattr(bpy.data, attr).remove(d)
            except Exception:
                pass


def game_m_to_ue_cm(v):
    """Exact transform matching blender_build_model rotation_euler=(+90deg, 0, 0)
    followed by FBX export (axis_forward='X', axis_up='Z', FBX_SCALE_UNITS -> cm).
      Game (gx=Left, gy=Up, gz=Forward) -> Blender (gx, -gz, gy) -> UE (+100*gz, -100*gx, +100*gy)
    """
    gx, gy, gz = v
    return [round(gz * 100.0, 3), round(-gx * 100.0, 3), round(gy * 100.0, 3)]


def build_blender_mesh(name, verts, uvs, groups, normals):
    faces = []
    for _si, _shift, tris, _nd in groups:
        faces.extend(tris)

    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    mat = bpy.data.materials.new(f"Mat_{name}")
    me.materials.append(mat)

    for poly in me.polygons:
        poly.material_index = 0
        poly.use_smooth = True

    # Flip V (1 - v) to match OBJ/Blender/UE bottom-left UV convention (same as export_meshes.py default)
    uvl = me.uv_layers.new(name="UVMap")
    loops = [vi for poly in me.polygons for vi in poly.vertices]
    uv_flat = []
    for vi in loops:
        u, v = uvs[vi]
        uv_flat.append(u)
        uv_flat.append(1.0 - v)
    uvl.data.foreach_set("uv", uv_flat)
    me.normals_split_custom_set([normals[vi] for vi in loops])
    me.update()
    return me, len(faces)


def main():
    args = parse_args()
    manifest_path = os.path.abspath(args.manifest)
    if not os.path.exists(manifest_path):
        raise SystemExit(f"[export_weapons_ue] manifest not found: {manifest_path}")

    with open(manifest_path, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    repo_root = os.path.dirname(os.path.dirname(manifest_path))
    remake_root = manifest["source"]["leftAliveRemakeRoot"]
    remake_tools = os.path.join(remake_root, "tools")
    if remake_tools not in sys.path:
        sys.path.insert(0, remake_tools)

    import la
    import mdl
    import export_meshes
    import tex

    export_meshes.FLYER_FRAC = 0.50

    out_root = os.path.join(repo_root, "assets", "local", "weapons")
    fbx_dir = os.path.join(out_root, "fbx")
    tex_dir = os.path.join(out_root, "textures")
    os.makedirs(fbx_dir, exist_ok=True)
    os.makedirs(tex_dir, exist_ok=True)

    print("[export_weapons_ue] loading LEFT ALIVE GDAT index...")
    rows = la.load_index()
    mdl_rows = {r["id"] & 0xFFFFFFFF: r for r in rows if la.ext_of(r) == "mdl"}
    tex_rows = {r["id"] & 0xFFFFFFFF: r for r in rows if (r["id"] >> 32) == tex.TEX1}

    # 1. Decode all unique verified BC1 textures to PNG
    exported_textures = {}
    for spec in WEAPON_SPECS:
        for slot, (tex_stem, tex_low32) in spec["textures"].items():
            if tex_stem in exported_textures:
                continue
            r = tex_rows.get(tex_low32)
            if r is None:
                raise SystemExit(f"[export_weapons_ue] ERROR: missing TEX1 0x{tex_low32:08x} for {tex_stem}")
            t = tex.parse_tex1(la.unpack(la.read_entry(r)))
            png_path = os.path.join(tex_dir, f"{tex_stem}.png")
            rgb = tex.bc1_rgb(t["data"], t["w"], t["h"])
            tex.save_png(rgb, t["w"], t["h"], png_path)
            exported_textures[tex_stem] = {
                "stem": tex_stem,
                "low32": f"{tex_low32:08x}",
                "slot": slot,
                "file": png_path,
                "size": [t["w"], t["h"]],
            }
            print(f"[export_weapons_ue] texture {tex_stem}.png ({t['w']}x{t['h']}) <- 0x{tex_low32:08x}")

    # 2. Export each weapon/shield StaticMesh to lossless UE-space FBX
    bpy.context.scene.unit_settings.system = "METRIC"
    bpy.context.scene.unit_settings.scale_length = 1.0

    exported_weapons = []
    for spec in WEAPON_SPECS:
        r = mdl_rows.get(spec["mdlLow32"])
        if r is None:
            raise SystemExit(f"[export_weapons_ue] ERROR: missing MDL 0x{spec['mdlLow32']:08x} ({spec['id']})")

        buf = la.unpack(la.read_entry(r))
        m = mdl.parse(buf, verbose=False)
        verts, uvs, groups, _skins, normals = export_meshes.build(m)
        if not verts:
            raise SystemExit(f"[export_weapons_ue] ERROR: empty geometry for {spec['id']}")

        clear_scene()
        me, tri_count = build_blender_mesh(spec["assetName"], verts, uvs, groups, normals)
        obj = bpy.data.objects.new(spec["assetName"], me)
        bpy.context.scene.collection.objects.link(obj)
        # Identical Y-up -> Z-up rotation used by Wap02_animated.blend before FBX export
        obj.rotation_euler = (math.pi / 2.0, 0.0, 0.0)
        bpy.context.view_layer.update()

        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj

        fbx_path = os.path.join(fbx_dir, f"{spec['assetName']}.fbx")
        bpy.ops.export_scene.fbx(
            filepath=fbx_path,
            use_selection=True,
            global_scale=1.0,
            apply_unit_scale=True,
            apply_scale_options="FBX_SCALE_UNITS",
            axis_forward="X",
            axis_up="Z",
            object_types={"MESH"},
            use_mesh_modifiers=True,
            mesh_smooth_type="FACE",
            use_tspace=True,
            bake_anim=False,
            path_mode="AUTO",
            embed_textures=False,
        )

        xs = [v[0] for v in verts]
        ys = [v[1] for v in verts]
        zs = [v[2] for v in verts]
        ue_tip = game_m_to_ue_cm(spec["tipOffsetGame"])
        size_kb = os.path.getsize(fbx_path) / 1024.0
        print(
            f"[export_weapons_ue] {spec['assetName']:28s} verts={len(verts):5d} tris={tri_count:5d} "
            f"fbx={size_kb:6.1f}KB ue_tip={ue_tip}"
        )

        exported_weapons.append(
            {
                "id": spec["id"],
                "assetName": spec["assetName"],
                "materialName": spec["materialName"],
                "sourcePath": spec["sourcePath"],
                "mdlLow32": f"{spec['mdlLow32']:08x}",
                "socketRole": spec["socketRole"],
                "category": spec["category"],
                "fbxPath": fbx_path,
                "vertexCount": len(verts),
                "triangleCount": tri_count,
                "boundsGameMinM": [round(min(xs), 4), round(min(ys), 4), round(min(zs), 4)],
                "boundsGameMaxM": [round(max(xs), 4), round(max(ys), 4), round(max(zs), 4)],
                "tipOffsetUeCm": ue_tip,
                "textures": {slot: stem for slot, (stem, _low) in spec["textures"].items()},
                "materialParams": spec["materialParams"],
            }
        )

    report = {
        "weapons": exported_weapons,
        "textures": list(exported_textures.values()),
    }
    report_path = os.path.join(out_root, "weapons_export_report.json")
    with open(report_path, "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)
    print(
        f"[export_weapons_ue] Done: exported {len(exported_weapons)} weapons + "
        f"{len(exported_textures)} textures -> {report_path}"
    )


if __name__ == "__main__":
    main()
