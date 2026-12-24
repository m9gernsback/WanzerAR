"""M2 tests: binary RGB-D keyframes, 2D->3D SoM SceneGraph, VLM JSON parser/fallback, and PATH_BLOCKED replanning."""

from __future__ import annotations

import json
import math
import struct

import pytest
from fastapi.testclient import TestClient

from wanzer_brain.perception import (
    SceneGraphManager,
    backproject_pixel_to_world_m,
    parse_binary_keyframe,
)
from wanzer_brain.perception.scene_graph import GroundedDetection2D
from wanzer_brain.planners import MockPlannerBackend, OpenAICompatibleVLMPlanner, PlannerContext
from wanzer_brain.protocol import SceneGraphPayload, UserCommandPayload
from wanzer_brain.server import create_app, make_envelope


def _build_ue_binary_packet(width: int = 4, height: int = 2) -> bytes:
    jpeg = b"\xff\xd8\xff\xe0MOCKJPEG\xff\xd9"
    depth_vals = [1000, 1200, 1400, 1600, 1000, 1200, 1400, 1600]
    depth_bytes = struct.pack(f"<{len(depth_vals)}H", *depth_vals)
    header = {
        "frameId": "kf-42",
        "timestampMs": 1797652800123,
        "width": width,
        "height": height,
        "intrinsics": [100.0, 100.0, 2.0, 1.0],
        "cameraPoseWorld": {
            "position": [0.0, 0.0, 0.5],
            "yawRad": 0.0,
            "pitchRad": 0.0,
            "rollRad": 0.0,
        },
        "hasDepth": True,
        "rgbBytes": len(jpeg),
        "depthBytes": len(depth_bytes),
    }
    header_bytes = json.dumps(header).encode("utf-8")
    return struct.pack("<I", len(header_bytes)) + header_bytes + jpeg + depth_bytes


def test_binary_keyframe_parse_and_backprojection() -> None:
    pkt = _build_ue_binary_packet()
    kf = parse_binary_keyframe(pkt)
    assert kf.frame_id == "kf-42"
    assert kf.has_depth is True
    assert math.isclose(kf.sample_depth_m(1, 0) or 0.0, 1.2, rel_tol=1e-4)

    # Center pixel (cx=2, cy=1) at depth 1.0m looking along +X from (0, 0, 0.5) -> (1.0, 0.0, 0.5)
    wx, wy, wz = backproject_pixel_to_world_m(
        u=2.0, v=1.0, depth_m=1.0,
        intrinsics=kf.intrinsics,
        camera_pos_m=kf.camera_pos_m,
        camera_yaw_rad=0.0,
        camera_pitch_rad=0.0,
    )
    assert math.isclose(wx, 1.0, abs_tol=1e-3)
    assert math.isclose(wy, 0.0, abs_tol=1e-3)
    assert math.isclose(wz, 0.5, abs_tol=1e-3)

    # Pixel right of center (u > cx) maps to -Y in RH Z-up world space
    _, wy_right, _ = backproject_pixel_to_world_m(
        u=3.0, v=1.0, depth_m=1.0,
        intrinsics=kf.intrinsics,
        camera_pos_m=kf.camera_pos_m,
        camera_yaw_rad=0.0,
        camera_pitch_rad=0.0,
    )
    assert wy_right < 0.0


def test_scene_graph_som_grounding_and_prompt_summary() -> None:
    kf = parse_binary_keyframe(_build_ue_binary_packet())
    mgr = SceneGraphManager()
    graph = mgr.merge_grounded_detections(
        [GroundedDetection2D(label="ceramic_mug", bbox_xyxy=(1.0, 0.0, 3.0, 2.0), affordances=("cover", "target"))],
        kf,
    )
    assert len(graph.objects) == 1
    assert graph.objects[0].somId == "M1"
    assert graph.objects[0].label == "ceramic_mug"
    summary = mgr.format_som_prompt_summary()
    assert "[M1] ceramic_mug" in summary


def test_vlm_planner_json_extraction_and_graceful_fallback() -> None:
    vlm = OpenAICompatibleVLMPlanner(
        base_url="http://127.0.0.1:19999/v1",  # unreachable local port -> tests safe fallback
        model="qwen3-vl:8b",
        timeout_sec=0.3,
    )
    cmd = UserCommandPayload(commandId="c-vlm", text="绕过杯子走到右侧，然后朝目标开肩炮")

    # 1) Strict extraction from fenced markdown JSON
    fenced = """```json
    {
      "reasoningSummary": "先绕障再肩炮射击。",
      "replaceQueue": true,
      "steps": [
        {"skillId": "s1", "skill": "navigate_to", "params": {"targetPos": [0.4, -0.2, 0.0], "locomotion": "dash"}},
        {"skillId": "s2", "skill": "attack_target", "params": {"targetPos": [0.6, -0.1, 0.15], "weapon": "shoulder"}}
      ]
    }
    ```"""
    parsed = vlm.parse_vlm_response_to_plan(fenced, cmd)
    assert len(parsed.steps) == 2
    assert parsed.steps[0].skill == "navigate_to"
    assert parsed.steps[1].skill == "attack_target"


@pytest.mark.anyio
async def test_vlm_planner_falls_back_cleanly_when_offline() -> None:
    vlm = OpenAICompatibleVLMPlanner(
        base_url="http://127.0.0.1:19999/v1",
        model="qwen3-vl:8b",
        timeout_sec=0.25,
    )
    cmd = UserCommandPayload(commandId="c-offline", text="绕过杯子走到右侧，然后开肩炮")
    ctx = PlannerContext(session_id="s-1", mech_id="wap002", state=None, scene_graph=SceneGraphPayload(revision=1))
    plan = await vlm.plan(cmd, ctx)
    assert len(plan.steps) == 2
    assert "降级回退" in plan.reasoningSummary


def test_websocket_closed_loop_path_blocked_replanning() -> None:
    app = create_app(planner=MockPlannerBackend())
    client = TestClient(app)

    with client.websocket_connect("/ws/session/m2-replan") as ws:
        # 1) Handshake
        ws.send_json(
            make_envelope(
                "session_hello",
                {
                    "platform": "windows",
                    "clientEngine": "ue5.9",
                    "mechId": "wap002",
                    "arScale": 0.025,
                    "capabilities": {
                        "hasLidarDepth": False,
                        "hasLocalNneDepth": True,
                        "hasNativeVio": False,
                        "hasSceneMesh": True,
                    },
                },
            )
        )
        ack = ws.receive_json()
        assert ack["type"] == "session_ack"

        # 2) Upload geometric SceneGraph -> expect SoM-enriched echo back
        ws.send_json(
            make_envelope(
                "scene_graph_update",
                {
                    "revision": 1,
                    "floorZ": 0.0,
                    "objects": [
                        {
                            "id": "obs-1",
                            "label": "tall_obstacle_mug",
                            "bbox3d": {"min": [0.2, -0.1, 0.0], "max": [0.35, 0.1, 0.2]},
                            "centroid": [0.28, 0.0, 0.1],
                            "topSurfaceZ": 0.2,
                            "confidence": 0.9,
                            "affordances": ["cover", "obstacle", "target"],
                        }
                    ],
                    "ledges": [],
                },
            )
        )
        sg_echo = ws.receive_json()
        assert sg_echo["type"] == "scene_graph_update"
        assert sg_echo["payload"]["objects"][0]["somId"] == "M1"

        # 3) Composite natural-language command -> expect 2-step SkillPlan
        ws.send_json(
            make_envelope(
                "user_command",
                {"commandId": "cmd-1", "text": "绕过杯子走到右侧，然后朝目标开肩炮", "priority": "normal"},
            )
        )
        plan1 = ws.receive_json()
        assert plan1["type"] == "skill_plan"
        assert len(plan1["payload"]["steps"]) == 2
        plan_id = plan1["payload"]["planId"]
        first_skill_id = plan1["payload"]["steps"][0]["skillId"]

        # 4) Client reports PATH_BLOCKED (e.g. user puts hand in front of Zenith) -> Brain auto-replans!
        ws.send_json(
            make_envelope(
                "skill_feedback",
                {
                    "planId": plan_id,
                    "skillId": first_skill_id,
                    "status": "failed",
                    "progress": 0.35,
                    "failureCode": "PATH_BLOCKED",
                    "detail": "Hand blocked corridor",
                },
            )
        )
        replan = ws.receive_json()
        assert replan["type"] == "skill_plan"
        assert "PATH_BLOCKED" in replan["payload"]["reasoningSummary"]
        assert replan["payload"]["steps"][0]["skill"] == "navigate_to"

    # 5) Binary keyframe stream smoke test
    with client.websocket_connect("/ws/stream/m2-replan") as stream_ws:
        stream_ws.send_bytes(_build_ue_binary_packet())


@pytest.mark.anyio
async def test_g1_cafe_3dgs_prop_natural_language_attack_planning() -> None:
    """G1: Brain targets interactive 3DGS cafe props (jukebox & table_caddy) by natural language."""
    planner = MockPlannerBackend()
    graph = SceneGraphPayload(
        revision=3,
        floorZ=0.0,
        objects=[
            {
                "id": "prop_jukebox",
                "somId": "M1",
                "label": "jukebox",
                "bbox3d": {"min": [-1.85, 2.30, 0.0], "max": [-0.96, 2.99, 1.56]},
                "centroid": [-1.404, 2.645, 0.782],
                "topSurfaceZ": 1.56,
                "confidence": 1.0,
                "affordances": ["target", "obstacle", "cover"],
            },
            {
                "id": "prop_table_caddy",
                "somId": "M2",
                "label": "table_caddy",
                "bbox3d": {"min": [1.07, 0.73, 0.75], "max": [1.20, 1.23, 0.92]},
                "centroid": [1.134, 0.979, 0.834],
                "topSurfaceZ": 0.92,
                "confidence": 1.0,
                "affordances": ["target", "obstacle", "cover"],
            },
        ],
    )
    ctx = PlannerContext(session_id="g1-cafe", mech_id="wap002", state=None, scene_graph=graph)

    plan_juke = await planner.plan(
        UserCommandPayload(commandId="cmd-juke", text="用轨炮打爆点唱机"),
        ctx,
    )
    assert len(plan_juke.steps) == 1
    assert plan_juke.steps[0].skill == "attack_target"
    assert plan_juke.steps[0].params["weapon"] == "railgun"
    assert plan_juke.steps[0].params["burstCount"] == 2
    assert plan_juke.steps[0].params["targetPos"] == [-1.404, 2.645, 0.782]

    plan_caddy = await planner.plan(
        UserCommandPayload(commandId="cmd-caddy", text="用肩炮射击桌上的调料瓶"),
        ctx,
    )
    assert len(plan_caddy.steps) == 1
    assert plan_caddy.steps[0].skill == "attack_target"
    assert plan_caddy.steps[0].params["weapon"] == "shoulder"
    assert plan_caddy.steps[0].params["targetPos"] == [1.134, 0.979, 0.834]

