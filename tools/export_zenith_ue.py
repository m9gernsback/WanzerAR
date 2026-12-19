#!/usr/bin/env python
"""Export Zenith HW2 (wap002) from LeftAlive-Remake's Blender scene to lossless FBX + textures for UE 5.9.

Why FBX from Wap02_animated.blend instead of web/assets/wap002.meshopt.glb:
  - Avoids KHR_mesh_quantization / uint16 lossy vertex & animation compression.
  - Preserves exact 131-bone hierarchy, 110 actions, and all packed PBR textures.
  - Normalizes orientation & scale for Unreal Engine 5.9 (Z-up, cm, +X forward, feet at Z=0).

Usage (from repo root):
    "C:/Program Files/Blender Foundation/Blender 5.1/blender.exe" \
        --background --factory-startup \
        --python tools/export_zenith_ue.py -- \
        --manifest assets/manifest.json

Options:
    --manifest <path>   Path to manifest.json (default: assets/manifest.json)
    --mech <id>         Mech key in manifest (default: wap002)
    --clips <glob>      Optional glob filter on action names (e.g. 'wap_IDO_*')
    --limit <n>         Optional cap on exported action count (smoke test)
    --no-anim           Export SkeletalMesh + Skeleton only (skip animation clips)
    --split-anims       Also export one FBX per action into anims/ subfolder
"""

import argparse
import fnmatch
import json
import math
import os
import sys

import bpy
from mathutils import Vector


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    p = argparse.ArgumentParser(description="Export Zenith HW2 from Blender to UE 5.9 FBX")
    p.add_argument("--manifest", default="assets/manifest.json")
    p.add_argument("--mech", default="wap002")
    p.add_argument("--clips", default="", help="Comma-separated glob patterns")
    p.add_argument("--limit", type=int, default=-1)
    p.add_argument("--no-anim", action="store_true")
    p.add_argument("--split-anims", action="store_true")
    return p.parse_args(argv)


def main():
    args = parse_args()
    manifest_path = os.path.abspath(args.manifest)
    if not os.path.exists(manifest_path):
        raise SystemExit(f"[export_zenith_ue] manifest not found: {manifest_path}")

    with open(manifest_path, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    repo_root = os.path.dirname(os.path.dirname(manifest_path))
    mech = manifest["mechs"][args.mech]
    blend_path = os.path.join(manifest["source"]["blenderRoot"], mech["blendFile"])
    out_fbx = os.path.abspath(os.path.join(repo_root, mech["exportFbx"]))
    out_dir = os.path.dirname(out_fbx)
    tex_dir = os.path.join(out_dir, "textures")
    os.makedirs(tex_dir, exist_ok=True)

    print(f"[export_zenith_ue] opening {blend_path}")
    bpy.ops.wm.open_mainfile(filepath=blend_path)

    # 1. Verify zero 0x0 broken images (LeftAlive-Remake docs/WEB.md gotcha 5)
    broken_images = []
    exported_textures = []
    for img in bpy.data.images:
        if img.name in {"Render Result", "Viewer Node"}:
            continue
        w, h = img.size[0], img.size[1]
        if w == 0 or h == 0:
            broken_images.append(img.name)
            continue
        safe_name = os.path.basename(img.filepath.replace("\\", "/")) or f"{img.name}.png"
        if not os.path.splitext(safe_name)[1]:
            safe_name += ".png"
        dst = os.path.join(tex_dir, safe_name)
        img.filepath_raw = dst
        img.file_format = "PNG"
        try:
            img.save()
            exported_textures.append({"name": img.name, "file": safe_name, "size": [w, h]})
        except Exception as exc:
            print(f"[export_zenith_ue] WARN: failed to save image {img.name}: {exc}")

    if broken_images:
        raise SystemExit(
            f"[export_zenith_ue] ERROR: {len(broken_images)} broken 0x0 images found: {broken_images}. "
            "Relink/pack textures in LeftAlive-Remake before exporting."
        )
    print(f"[export_zenith_ue] verified & exported {len(exported_textures)} textures -> {tex_dir}")

    # 2. Remove diagnostic/helper objects (BoneViz, skeleton_wire, cameras, lights)
    removed = []
    for obj in list(bpy.data.objects):
        is_junk = (
            obj.type in {"CAMERA", "LIGHT", "LIGHT_PROBE", "SPEAKER", "EMPTY"}
            or obj.name.lower().startswith("boneviz")
            or obj.name.lower().endswith("skeleton_wire")
            or (obj.type == "MESH" and not obj.data.uv_layers and not obj.vertex_groups)
        )
        if is_junk:
            removed.append(obj.name)
            bpy.data.objects.remove(obj, do_unlink=True)
    print(f"[export_zenith_ue] removed helpers: {removed or '(none)'}")

    armatures = [o for o in bpy.data.objects if o.type == "ARMATURE"]
    meshes = [o for o in bpy.data.objects if o.type == "MESH"]
    if not armatures or not meshes:
        raise SystemExit(f"[export_zenith_ue] ERROR: expected armature + mesh, got {len(armatures)}/{len(meshes)}")
    arm_obj = armatures[0]

    # 3. Measure native bounds before export for validation report
    deps = bpy.context.evaluated_depsgraph_get()
    min_v = Vector((1e9, 1e9, 1e9))
    max_v = Vector((-1e9, -1e9, -1e9))
    total_tris = 0
    for m_obj in meshes:
        eval_obj = m_obj.evaluated_get(deps)
        mesh_data = eval_obj.to_mesh()
        mesh_data.calc_loop_triangles()
        total_tris += len(mesh_data.loop_triangles)
        for v in mesh_data.vertices:
            wp = eval_obj.matrix_world @ v.co
            min_v.x, min_v.y, min_v.z = min(min_v.x, wp.x), min(min_v.y, wp.y), min(min_v.z, wp.z)
            max_v.x, max_v.y, max_v.z = max(max_v.x, wp.x), max(max_v.y, wp.y), max(max_v.z, wp.z)
        eval_obj.to_mesh_clear()

    height_m = max_v.z - min_v.z
    print(
        f"[export_zenith_ue] bounds Z=[{min_v.z:.3f}, {max_v.z:.3f}] height={height_m:.3f}m "
        f"bones={len(arm_obj.data.bones)} tris={total_tris}"
    )

    # 4. Filter actions if requested
    all_actions = sorted(list(bpy.data.actions), key=lambda a: a.name)
    globs = [g.strip() for g in args.clips.split(",") if g.strip()]
    if globs:
        keep_actions = [a for a in all_actions if any(fnmatch.fnmatch(a.name, g) for g in globs)]
    else:
        keep_actions = all_actions
    if args.limit >= 0:
        keep_actions = keep_actions[: args.limit]

    keep_names = {a.name for a in keep_actions}
    for act in list(bpy.data.actions):
        if act.name not in keep_names:
            bpy.data.actions.remove(act)

    # Ensure every kept action is stashed on NLA so Blender FBX exporter sees all clips cleanly
    if not args.no_anim and keep_actions:
        arm_obj.animation_data_create()
        ad = arm_obj.animation_data
        ad.action = None
        for track in list(ad.nla_tracks):
            ad.nla_tracks.remove(track)
        for act in keep_actions:
            f0, f1 = int(act.frame_range[0]), int(act.frame_range[1])
            tr = ad.nla_tracks.new()
            tr.name = act.name
            strip = tr.strips.new(act.name, f0, act)
            strip.action = act
            strip.frame_start = f0
            strip.frame_end = max(f1, f0 + 1)
            try:
                slots = [s for s in act.slots if s.target_id_type == "OBJECT"]
                if slots:
                    strip.action_slot = slots[0]
            except Exception:
                pass

    # 5. Configure scene units to metric, unhide armature/meshes (Wap02_arm starts hidden in .blend), and select
    bpy.context.scene.unit_settings.system = "METRIC"
    bpy.context.scene.unit_settings.scale_length = 1.0

    arm_obj.hide_viewport = False
    arm_obj.hide_set(False)
    for m_obj in meshes:
        m_obj.hide_viewport = False
        m_obj.hide_set(False)

    bpy.ops.object.select_all(action="DESELECT")
    arm_obj.select_set(True)
    for m_obj in meshes:
        m_obj.select_set(True)
    bpy.context.view_layer.objects.active = arm_obj

    # 6. Export SkeletalMesh + Skeleton (+ NLA Animations if enabled) to UE-friendly FBX
    # Blender +Z up / -Y front -> UE +Z up / +X front is handled cleanly with axis_forward='X', axis_up='Z'
    # and global_scale=1.0 (FBX_SCALE_UNITS writes cm = 100x meters so 9.3m arrives as 930 cm in UE).
    mesh_fbx = out_fbx if not args.split_anims else os.path.join(out_dir, f"{args.mech}_mesh.fbx")
    bpy.ops.export_scene.fbx(
        filepath=mesh_fbx,
        use_selection=True,
        global_scale=1.0,
        apply_unit_scale=True,
        apply_scale_options="FBX_SCALE_UNITS",
        axis_forward="X",
        axis_up="Z",
        object_types={"ARMATURE", "MESH"},
        use_mesh_modifiers=True,
        mesh_smooth_type="FACE",
        use_tspace=True,
        add_leaf_bones=False,
        primary_bone_axis="Y",
        secondary_bone_axis="X",
        armature_nodetype="NULL",
        bake_anim=not args.no_anim and not args.split_anims,
        bake_anim_use_all_bones=True,
        bake_anim_use_nla_strips=True,
        bake_anim_use_all_actions=False,
        bake_anim_force_startend_keying=True,
        bake_anim_step=1.0,
        bake_anim_simplify_factor=0.0,
        path_mode="COPY",
        embed_textures=False,
    )
    size_mb = os.path.getsize(mesh_fbx) / 1048576.0
    print(f"[export_zenith_ue] wrote {mesh_fbx} ({size_mb:.2f} MB)")

    exported_anim_files = []
    if args.split_anims and not args.no_anim:
        anims_dir = os.path.join(out_dir, "anims")
        os.makedirs(anims_dir, exist_ok=True)
        bpy.ops.object.select_all(action="DESELECT")
        arm_obj.select_set(True)
        bpy.context.view_layer.objects.active = arm_obj
        ad = arm_obj.animation_data
        for track in list(ad.nla_tracks):
            ad.nla_tracks.remove(track)

        for act in keep_actions:
            ad.action = act
            try:
                slots = [s for s in act.slots if s.target_id_type == "OBJECT"]
                if slots:
                    ad.action_slot = slots[0]
            except Exception:
                pass
            f0, f1 = int(act.frame_range[0]), max(int(act.frame_range[1]), int(act.frame_range[0]) + 1)
            bpy.context.scene.frame_start = f0
            bpy.context.scene.frame_end = f1
            anim_path = os.path.join(anims_dir, f"{act.name}.fbx")
            bpy.ops.export_scene.fbx(
                filepath=anim_path,
                use_selection=True,
                global_scale=1.0,
                apply_unit_scale=True,
                apply_scale_options="FBX_SCALE_UNITS",
                axis_forward="X",
                axis_up="Z",
                object_types={"ARMATURE"},
                add_leaf_bones=False,
                primary_bone_axis="Y",
                secondary_bone_axis="X",
                armature_nodetype="NULL",
                bake_anim=True,
                bake_anim_use_all_bones=True,
                bake_anim_use_nla_strips=False,
                bake_anim_use_all_actions=False,
                bake_anim_force_startend_keying=True,
                bake_anim_step=1.0,
                bake_anim_simplify_factor=0.0,
            )
            exported_anim_files.append(os.path.basename(anim_path))
        print(f"[export_zenith_ue] wrote {len(exported_anim_files)} individual animation FBXs -> {anims_dir}")

    # 7. Write export verification report JSON
    report = {
        "mechId": args.mech,
        "name": mech["name"],
        "sourceBlend": blend_path,
        "meshFbx": mesh_fbx,
        "texturesDir": tex_dir,
        "textureCount": len(exported_textures),
        "boneCount": len(arm_obj.data.bones),
        "triangleCount": total_tris,
        "nativeHeightMeters": round(height_m, 4),
        "boundsMinMeters": [round(min_v.x, 4), round(min_v.y, 4), round(min_v.z, 4)],
        "boundsMaxMeters": [round(max_v.x, 4), round(max_v.y, 4), round(max_v.z, 4)],
        "exportedClipCount": 0 if args.no_anim else len(keep_actions),
        "splitAnims": args.split_anims,
        "clips": [] if args.no_anim else [a.name for a in keep_actions],
    }
    report_path = os.path.join(out_dir, f"{args.mech}_export_report.json")
    with open(report_path, "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)
    print(f"[export_zenith_ue] report written -> {report_path}")


if __name__ == "__main__":
    main()
