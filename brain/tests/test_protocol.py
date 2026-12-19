"""Validate Pydantic protocol models against schemas/protocol.schema.json (Draft 2020-12)."""

from __future__ import annotations

import json
from pathlib import Path

import jsonschema

from wanzer_brain.protocol import (
    ClientCapabilities,
    LedgeAnchor,
    ProtocolEnvelope,
    SceneGraphPayload,
    SceneObject,
    BBox3D,
    SessionHelloPayload,
    SkillDirective,
    SkillFeedbackPayload,
    SkillPlanPayload,
    UserCommandPayload,
    WanzerStatePayload,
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
