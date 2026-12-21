"""FastAPI WebSocket server for the WanzerAR Embodied Brain (PROTOCOL.md v0.1.0)."""

from __future__ import annotations

import time
import uuid
from dataclasses import dataclass, field

from fastapi import FastAPI, WebSocket, WebSocketDisconnect

from wanzer_brain.perception import ParsedKeyframe, SceneGraphManager, parse_binary_keyframe
from wanzer_brain.planners import (
    PlannerBackend,
    PlannerContext,
    create_planner_from_env,
)
from wanzer_brain.protocol import (
    PROTOCOL_VERSION,
    ProtocolEnvelope,
    SceneGraphPayload,
    SessionAckPayload,
    SessionHelloPayload,
    SkillFeedbackPayload,
    SkillPlanPayload,
    UserCommandPayload,
    WanzerStatePayload,
)

MAX_AUTO_REPLANS_PER_COMMAND = 3


@dataclass
class SessionState:
    session_id: str
    mech_id: str = "wap002"
    platform: str = "windows"
    state: WanzerStatePayload | None = None
    scene_mgr: SceneGraphManager = field(default_factory=SceneGraphManager)
    latest_rgb_jpeg: bytes | None = None
    latest_keyframe: ParsedKeyframe | None = None
    active_command: UserCommandPayload | None = None
    active_plan: SkillPlanPayload | None = None
    replan_attempts: int = 0


def now_ms() -> int:
    return int(time.time() * 1000)


def make_envelope(msg_type: str, payload: dict) -> dict:
    return ProtocolEnvelope(
        protocolVersion=PROTOCOL_VERSION,
        type=msg_type,  # type: ignore[arg-type]
        msgId=uuid.uuid4().hex,
        timestampMs=now_ms(),
        payload=payload,
    ).model_dump(mode="json")


def create_app(planner: PlannerBackend | None = None) -> FastAPI:
    app = FastAPI(title="WanzerAR Embodied Brain", version="0.1.0")
    active_planner: PlannerBackend = planner or create_planner_from_env()
    sessions: dict[str, SessionState] = {}

    @app.get("/health")
    async def health() -> dict:
        return {
            "status": "ok",
            "protocolVersion": PROTOCOL_VERSION,
            "plannerBackend": active_planner.name,
            "activeSessions": len(sessions),
        }

    @app.websocket("/ws/session/{session_id}")
    async def ws_session(websocket: WebSocket, session_id: str) -> None:
        await websocket.accept()
        sess = sessions.setdefault(session_id, SessionState(session_id=session_id))
        try:
            while True:
                raw = await websocket.receive_json()
                env = ProtocolEnvelope.model_validate(raw)

                if env.type == "session_hello":
                    hello = SessionHelloPayload.model_validate(env.payload)
                    sess.mech_id = hello.mechId
                    sess.platform = hello.platform
                    depth_backend = (
                        "client-lidar"
                        if hello.capabilities.hasLidarDepth
                        else ("client-nne" if hello.capabilities.hasLocalNneDepth else "brain-da3")
                    )
                    ack = SessionAckPayload(
                        sessionId=session_id,
                        activeDepthBackend=depth_backend,
                        activePlannerBackend=active_planner.name,
                        recommendedKeyframeHz=2.0,
                    )
                    await websocket.send_json(make_envelope("session_ack", ack.model_dump()))

                elif env.type == "wanzer_state":
                    sess.state = WanzerStatePayload.model_validate(env.payload)

                elif env.type == "scene_graph_update":
                    incoming = SceneGraphPayload.model_validate(env.payload)
                    enriched = sess.scene_mgr.update_from_client_geometry(incoming)
                    # Echo Set-of-Mark enriched SceneGraph back to UE HUD for 3D SoM overlay
                    await websocket.send_json(make_envelope("scene_graph_update", enriched.model_dump()))

                elif env.type == "user_command":
                    cmd = UserCommandPayload.model_validate(env.payload)
                    sess.active_command = cmd
                    sess.replan_attempts = 0
                    ctx = PlannerContext(
                        session_id=session_id,
                        mech_id=sess.mech_id,
                        state=sess.state,
                        scene_graph=sess.scene_mgr.graph,
                        latest_rgb_jpeg=sess.latest_rgb_jpeg,
                        latest_keyframe=sess.latest_keyframe,
                    )
                    plan = await active_planner.plan(cmd, ctx)
                    sess.active_plan = plan
                    await websocket.send_json(make_envelope("skill_plan", plan.model_dump()))

                elif env.type == "skill_feedback":
                    fb = SkillFeedbackPayload.model_validate(env.payload)
                    if fb.status == "failed" and sess.active_command is not None:
                        should_replan = True
                        if sess.active_plan is not None:
                            for step in sess.active_plan.steps:
                                if step.skillId == fb.skillId:
                                    should_replan = (step.onFailure == "replan")
                                    break
                        if should_replan and sess.replan_attempts < MAX_AUTO_REPLANS_PER_COMMAND:
                            sess.replan_attempts += 1
                            ctx = PlannerContext(
                                session_id=session_id,
                                mech_id=sess.mech_id,
                                state=sess.state,
                                scene_graph=sess.scene_mgr.graph,
                                latest_rgb_jpeg=sess.latest_rgb_jpeg,
                                latest_keyframe=sess.latest_keyframe,
                                failed_feedback=fb,
                                replan_attempt=sess.replan_attempts,
                            )
                            replan = await active_planner.plan(sess.active_command, ctx)
                            sess.active_plan = replan
                            await websocket.send_json(make_envelope("skill_plan", replan.model_dump()))

                elif env.type == "heartbeat":
                    await websocket.send_json(make_envelope("heartbeat", {"ok": True}))

        except WebSocketDisconnect:
            sessions.pop(session_id, None)

    @app.websocket("/ws/stream/{session_id}")
    async def ws_stream(websocket: WebSocket, session_id: str) -> None:
        await websocket.accept()
        sess = sessions.setdefault(session_id, SessionState(session_id=session_id))
        try:
            while True:
                frame_bytes = await websocket.receive_bytes()
                try:
                    parsed = parse_binary_keyframe(frame_bytes)
                    sess.latest_keyframe = parsed
                    sess.latest_rgb_jpeg = parsed.rgb_jpeg
                except ValueError:
                    sess.latest_rgb_jpeg = frame_bytes
        except WebSocketDisconnect:
            pass

    return app


app = create_app()
