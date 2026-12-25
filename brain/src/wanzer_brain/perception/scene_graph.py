"""3D Scene Graph management and Set-of-Mark (SoM) grounding utilities."""

from __future__ import annotations

import base64
from dataclasses import dataclass

from wanzer_brain.perception.keyframe import ParsedKeyframe, backproject_pixel_to_world_m
from wanzer_brain.protocol import BBox3D, SceneGraphPayload, SceneObject


@dataclass
class GroundedDetection2D:
    label: str
    bbox_xyxy: tuple[float, float, float, float]  # x1, y1, x2, y2 in pixels
    confidence: float = 0.9
    affordances: tuple[str, ...] = ("obstacle",)


class SceneGraphManager:
    """Maintains per-session 3D Scene Graph with deterministic Set-of-Mark (SoM) IDs."""

    def __init__(self) -> None:
        self._graph: SceneGraphPayload = SceneGraphPayload(revision=0, floorZ=0.0, objects=[], ledges=[])

    @property
    def graph(self) -> SceneGraphPayload:
        return self._graph

    def update_from_client_geometry(self, incoming: SceneGraphPayload) -> SceneGraphPayload:
        """Assign stable SoM IDs (M1, M2, ...) to client-reported geometric obstacles while preserving semantic labels."""
        existing_by_id = {obj.id: obj for obj in self._graph.objects}
        enriched_objects: list[SceneObject] = []

        for idx, obj in enumerate(incoming.objects, start=1):
            som_id = obj.somId or f"M{idx}"
            prev = existing_by_id.get(obj.id)
            label = obj.label
            if prev and prev.label not in ("obstacle", "low_step_book", "climbable_box", "tall_obstacle_mug"):
                # Keep previously grounded semantic label from VLM/SAM2 if geometric ID matches
                label = prev.label
            enriched_objects.append(
                obj.model_copy(update={"somId": som_id, "label": label})
            )

        self._graph = SceneGraphPayload(
            revision=max(incoming.revision, self._graph.revision + 1),
            floorZ=incoming.floorZ,
            objects=enriched_objects,
            ledges=incoming.ledges,
        )
        return self._graph

    def merge_grounded_detections(
        self,
        detections: list[GroundedDetection2D],
        keyframe: ParsedKeyframe,
    ) -> SceneGraphPayload:
        """Back-project 2D open-vocabulary detections into 3D SceneObjects using keyframe metric depth."""
        merged = list(self._graph.objects)
        next_idx = len(merged) + 1

        for det in detections:
            x1, y1, x2, y2 = det.bbox_xyxy
            cu = 0.5 * (x1 + x2)
            cv = 0.5 * (y1 + y2)
            depth_m = keyframe.sample_depth_m(cu, cv)
            if depth_m is None:
                depth_m = 0.8

            cx, cy, cz = backproject_pixel_to_world_m(
                cu, cv, depth_m,
                keyframe.intrinsics,
                keyframe.camera_pos_m,
                keyframe.camera_yaw_rad,
                keyframe.camera_pitch_rad,
            )
            half_w = max(abs(x2 - x1) * 0.5 * depth_m / max(keyframe.intrinsics[0], 1.0), 0.04)
            half_h = max(abs(y2 - y1) * 0.5 * depth_m / max(keyframe.intrinsics[1], 1.0), 0.04)

            top_z = round(max(cz + half_h, self._graph.floorZ + 0.02), 4)
            obj = SceneObject(
                id=f"sem-{next_idx}",
                somId=f"M{next_idx}",
                label=det.label,
                bbox3d=BBox3D(
                    min=(round(cx - half_w, 4), round(cy - half_w, 4), round(self._graph.floorZ, 4)),
                    max=(round(cx + half_w, 4), round(cy + half_w, 4), top_z),
                ),
                centroid=(cx, cy, cz),
                topSurfaceZ=top_z,
                confidence=det.confidence,
                affordances=list(det.affordances),  # type: ignore[arg-type]
            )
            merged.append(obj)
            next_idx += 1

        self._graph = SceneGraphPayload(
            revision=self._graph.revision + 1,
            floorZ=self._graph.floorZ,
            objects=merged,
            ledges=self._graph.ledges,
        )
        return self._graph

    def format_som_prompt_summary(self) -> str:
        """Compact Set-of-Mark textual summary for VLM System 2 prompting."""
        if not self._graph.objects and not self._graph.ledges:
            return "SceneGraph: empty tabletop (floorZ=0.0m, no obstacles detected)."

        lines = [f"SceneGraph (rev={self._graph.revision}, floorZ={self._graph.floorZ:.3f}m):"]
        for obj in self._graph.objects:
            aff = ",".join(obj.affordances)
            c = obj.centroid
            prop_suffix = ""
            if obj.propState is not None:
                ps = obj.propState
                prop_suffix = (
                    f", propState(deform={ps.deformRatio:.2f}, "
                    f"destroyed={ps.isDestroyed}, impacts={ps.impactCount}, disp={ps.displacedMeters:.2f}m)"
                )
            lines.append(
                f"  - [{obj.somId or obj.id}] {obj.label}: centroid=({c[0]:.2f}, {c[1]:.2f}, {c[2]:.2f})m, "
                f"topZ={obj.topSurfaceZ:.2f}m, affordances=[{aff}]{prop_suffix}"
            )
        for ledge in self._graph.ledges:
            lines.append(
                f"  - Ledge {ledge.id} (obj={ledge.objectId}): start={ledge.start}, end={ledge.end}, "
                f"heightRatioH={ledge.heightRatioH:.2f}H"
            )
        return "\n".join(lines)

    @staticmethod
    def encode_keyframe_base64(rgb_jpeg: bytes | None) -> str | None:
        if not rgb_jpeg:
            return None
        return base64.b64encode(rgb_jpeg).decode("ascii")
