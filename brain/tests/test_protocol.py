"""Validate Pydantic protocol models against schemas/protocol.schema.json (Draft 2020-12)."""

from __future__ import annotations

import json
from pathlib import Path

import jsonschema
import pytest

from wanzer_brain.protocol import (
    BBox3D,
    ClientCapabilities,
    LedgeAnchor,
    PolicyImageMask,
    PropState,
    ProtocolEnvelope,
    SceneGraphPayload,
    SceneObject,
    SessionHelloPayload,
    SkillDirective,
    SkillFeedbackPayload,
    SkillPlanPayload,
    UserCommandPayload,
    VlaActionChunkPayload,
    VlaActionStep12D,
    WanzerStatePayload,
    decode_weapon_slot,
    encode_weapon_slot,
)

SCHEMA_PATH = Path(__file__).resolve().parents[2] / "schemas" / "protocol.schema.json"


def _load_schema() -> dict:
    return json.loads(SCHEMA_PATH.read_text(encoding="utf-8"))


def _assert_matches_schema(msg: dict) -> None:
    schema = _load_schema()
    jsonschema.validate(instance=msg, schema=schema)


def _dump_env(msg_type: str, msg_id: str, ts: int, payload: dict) -> dict:
    return ProtocolEnvelope(
        type=msg_type,  # type: ignore[arg-type]
        msgId=msg_id,
        timestampMs=ts,
        payload=payload,
    ).model_dump(mode="json")


def test_session_hello_schema_alignment() -> None:
    hello = SessionHelloPayload(
        platform="windows",
        clientEngine="ue5.9",
        mechId="wap002",
        arScale=0.025,
        capabilities=ClientCapabilities(hasLocalNneDepth=True, hasSceneMesh=True),
    )
    env = ProtocolEnvelope(
        type="session_hello",
        msgId="m-hello",
        timestampMs=1797652800000,
        payload=hello.model_dump(),
    ).model_dump()
    _assert_matches_schema(env)


def test_wanzer_state_and_scene_graph_schema_alignment() -> None:
    state = WanzerStatePayload(
        position=(0.3, -0.1, 0.0),
        yaw=0.5,
        arScale=0.025,
        heightMeters=0.2325,
        grounded=True,
        stance="walking",
    )
    _assert_matches_schema(
        _dump_env("wanzer_state", "m-state", 1797652800100, state.model_dump(mode="json", exclude_none=True))
    )

    sg = SceneGraphPayload(
        revision=1,
        floorZ=0.0,
        objects=[
            SceneObject(
                id="obj-1",
                somId="O1",
                label="white box",
                bbox3d=BBox3D(min=(0.2, -0.1, 0.0), max=(0.45, 0.15, 0.14)),
                centroid=(0.325, 0.025, 0.07),
                topSurfaceZ=0.14,
                confidence=0.92,
                affordances=["climbable", "cover"],
            )
        ],
        ledges=[
            LedgeAnchor(
                id="ledge-1",
                objectId="obj-1",
                start=(0.2, -0.1, 0.14),
                end=(0.2, 0.15, 0.14),
                normal=(-1.0, 0.0, 0.0),
                topZ=0.14,
                bottomZ=0.0,
                heightRatioH=0.60,
            )
        ],
    )
    _assert_matches_schema(
        _dump_env("scene_graph_update", "m-sg", 1797652800200, sg.model_dump(mode="json"))
    )


def test_command_plan_feedback_schema_alignment() -> None:
    cmd = UserCommandPayload(commandId="c1", text="爬上白色盒子并攻击水杯")
    _assert_matches_schema(
        ProtocolEnvelope(
            type="user_command",
            msgId="m-cmd",
            timestampMs=1797652800300,
            payload=cmd.model_dump(),
        ).model_dump()
    )

    plan = SkillPlanPayload(
        planId="p1",
        commandId="c1",
        reasoningSummary="导航至白盒边缘并助推攀爬",
        replaceQueue=True,
        steps=[
            SkillDirective(skillId="s1", skill="navigate_to", params={"targetPos": [0.15, 0.0, 0.0]}),
            SkillDirective(skillId="s2", skill="climb_ledge", params={"ledgeId": "ledge-1", "topPos": [0.3, 0.0, 0.14]}),
        ],
    )
    _assert_matches_schema(
        ProtocolEnvelope(
            type="skill_plan",
            msgId="m-plan",
            timestampMs=1797652800400,
            payload=plan.model_dump(),
        ).model_dump()
    )

    fb = SkillFeedbackPayload(
        planId="p1",
        skillId="s1",
        status="failed",
        progress=0.4,
        failureCode="PATH_BLOCKED",
        detail="Dynamic obstacle detected",
    )
    _assert_matches_schema(
        ProtocolEnvelope(
            type="skill_feedback",
            msgId="m-fb",
            timestampMs=1797652800500,
            payload=fb.model_dump(),
        ).model_dump()
    )


def test_g3_vla_action_chunk_proprioception_and_prop_state_schema() -> None:
    # 1) WanzerStatePayload with canonical 10D proprioception & PolicyImageMask
    state = WanzerStatePayload(
        position=(1.2, -0.3, 0.0),
        yaw=0.5,
        arScale=0.13,
        heightMeters=1.209,
        grounded=True,
        stance="attacking",
        proprioception=[0.992, -0.248, 0.0, 0.4794, 0.8776, 0.45, -0.1, 0.7143, 0.15, -0.22],
        imageMask=PolicyImageMask(exo_ar=True, head_ego=False),
    )
    _assert_matches_schema(
        _dump_env(
            "wanzer_state",
            "m-state-vla",
            1797652800600,
            state.model_dump(mode="json", exclude_none=True),
        )
    )

    # 2) SceneObject with G1/G3 PropState
    sg = SceneGraphPayload(
        revision=5,
        floorZ=0.0,
        objects=[
            SceneObject(
                id="prop_jukebox",
                somId="M1",
                label="wurlitzer_jukebox",
                bbox3d=BBox3D(min=(1.0, -0.5, 0.0), max=(1.6, 0.1, 1.4)),
                centroid=(1.3, -0.2, 0.7),
                topSurfaceZ=1.4,
                confidence=1.0,
                affordances=["target", "obstacle", "cover"],
                propState=PropState(
                    deformRatio=0.62,
                    isDestroyed=False,
                    impactCount=3,
                    displacedMeters=0.24,
                ),
            )
        ],
        ledges=[],
    )
    _assert_matches_schema(
        _dump_env("scene_graph_update", "m-sg-prop", 1797652800650, sg.model_dump(mode="json"))
    )

    # 3) Canonical 12D VlaActionChunkPayload
    step0 = VlaActionStep12D(
        move_vx_h=0.65,
        move_vy_h=-0.2,
        yaw_rate=0.15,
        dash_weight=0.8,
        aim_pitch_norm=0.12,
        aim_yaw_norm=-0.35,
        fire_trigger=1.0,
        weapon_id_norm=encode_weapon_slot("shoulder"),
        climb_mantle_trigger=0.0,
        cover_toggle=0.0,
        defend_shield=0.0,
        stop_flag=0.0,
    )
    assert decode_weapon_slot(step0.weapon_id_norm) == "shoulder"
    roundtrip = VlaActionStep12D.from_vector(step0.to_vector())
    assert roundtrip == step0

    chunk = VlaActionChunkPayload(
        chunkId="vla-chunk-001",
        commandId="c1",
        horizonSteps=2,
        rateHz=15.0,
        controlSpace="wanzer_12d_h_norm",
        imageMask=PolicyImageMask(exo_ar=True, head_ego=True),
        actions=[step0.to_vector(), VlaActionStep12D(stop_flag=1.0).to_vector()],
    )
    _assert_matches_schema(
        _dump_env("vla_action_chunk", "m-vla-1", 1797652800700, chunk.model_dump(mode="json"))
    )

    # 4) Reject malformed action dimension or mismatched horizonSteps
    with pytest.raises(ValueError):
        VlaActionChunkPayload(
            chunkId="bad-dim",
            horizonSteps=1,
            rateHz=10.0,
            controlSpace="wanzer_12d_h_norm",
            actions=[[0.0] * 11],
        )
    with pytest.raises(ValueError):
        VlaActionChunkPayload(
            chunkId="bad-horizon",
            horizonSteps=2,
            rateHz=10.0,
            controlSpace="wanzer_12d_h_norm",
            actions=[[0.0] * 12],
        )
