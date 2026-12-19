"""FastAPI WebSocket server for the WanzerAR Embodied Brain (PROTOCOL.md v0.1.0)."""

from __future__ import annotations

import time
import uuid
from dataclasses import dataclass

from fastapi import FastAPI, WebSocket, WebSocketDisconnect

from wanzer_brain.planners import MockPlannerBackend, PlannerBackend, PlannerContext
from wanzer_brain.protocol import (
    PROTOCOL_VERSION,
    ProtocolEnvelope,
    SceneGraphPayload,
    SessionAckPayload,
    SessionHelloPayload,
    SkillFeedbackPayload,
    UserCommandPayload,
    WanzerStatePayload,
)


@dataclass
class SessionState:
    session_id: str
    mech_id: str = "wap002"
    platform: str = "windows"
    state: WanzerStatePayload | None = None
    scene_graph: SceneGraphPayload | None = None
    latest_rgb_jpeg: bytes | None = None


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
    active_planner: PlannerBackend = planner or MockPlannerBackend()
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
                    sess.scene_graph = SceneGraphPayload.model_validate(env.payload)

                elif env.type == "user_command":
                    cmd = UserCommandPayload.model_validate(env.payload)
                    ctx = PlannerContext(
                        session_id=session_id,
                        mech_id=sess.mech_id,
                        state=sess.state,
                        scene_graph=sess.scene_graph,
                        latest_rgb_jpeg=sess.latest_rgb_jpeg,
                    )
                    plan = await active_planner.plan(cmd, ctx)
                    await websocket.send_json(make_envelope("skill_plan", plan.model_dump()))

                elif env.type == "skill_feedback":
                    _fb = SkillFeedbackPayload.model_validate(env.payload)
                    # M2 will trigger automatic closed-loop replanning when status == 'failed'.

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
                sess.latest_rgb_jpeg = frame_bytes
        except WebSocketDisconnect:
            pass

    return app


app = create_app()
