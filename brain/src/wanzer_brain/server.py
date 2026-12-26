"""FastAPI WebSocket server for the WanzerAR Embodied Brain (PROTOCOL.md v0.1.0).

Supports both:
- System 2 Skill Planner mode (`WANZER_CONTROL_MODE=skill`, default): emits `skill_plan`.
- System 1.5 Continuous VLA mode (`WANZER_CONTROL_MODE=vla` or `WANZER_VLA_CHECKPOINT=...`):
  streams 10-20 Hz 12D H-normalized `vla_action_chunk` payloads driven by dual-camera
  (`exo_ar` + `head_ego` + `imageMask`) observations & 10D proprioception.

Concurrency guarantees:
- Control channel heartbeats and state telemetry are NEVER blocked by GPU VLA inference.
- Binary keyframe ingestion (`ws_stream`) is non-blocking and always overwrites with the
  freshest frame so stale frames never pile up during GPU inference.
- Per-session WebSocket writes are serialized via `control_ws_lock`, and disconnect cleanup
  verifies `sess.control_ws is websocket` so a closing old socket can never clobber a
  freshly reconnected session with the same `session_id`.
"""

from __future__ import annotations

import asyncio
import contextlib
import logging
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
    PROPRIOCEPTION_DIM,
    PROTOCOL_VERSION,
    PolicyImageMask,
    ProtocolEnvelope,
    SceneGraphPayload,
    SessionAckPayload,
    SessionHelloPayload,
    SkillFeedbackPayload,
    SkillPlanPayload,
    UserCommandPayload,
    WanzerStatePayload,
)
from wanzer_brain.vla import (
    VLAActionExpertBackend,
    VLAContext,
    create_vla_backend_from_env,
)

logger = logging.getLogger("uvicorn.error")

MAX_AUTO_REPLANS_PER_COMMAND = 3


@dataclass
class SessionState:
    session_id: str
    mech_id: str = "wap002"
    platform: str = "windows"
    state: WanzerStatePayload | None = None
    scene_mgr: SceneGraphManager = field(default_factory=SceneGraphManager)
    latest_rgb_jpeg: bytes | None = None
    latest_head_rgb_jpeg: bytes | None = None
    latest_image_mask: PolicyImageMask = field(
        default_factory=lambda: PolicyImageMask(exo_ar=True, head_ego=False)
    )
    latest_keyframe: ParsedKeyframe | None = None
    latest_frame_seq: int = 0
    active_command: UserCommandPayload | None = None
    active_plan: SkillPlanPayload | None = None
    replan_attempts: int = 0
    control_ws: WebSocket | None = None
    control_ws_lock: asyncio.Lock = field(default_factory=asyncio.Lock)
    vla_streaming_active: bool = False
    vla_task: asyncio.Task[None] | None = None
    vla_wakeup_event: asyncio.Event = field(default_factory=asyncio.Event)
    last_vla_chunk_sent_sec: float = 0.0
    vla_chunks_emitted: int = 0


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


def _build_vla_context(sess: SessionState, cmd: UserCommandPayload) -> VLAContext:
    prop = (
        list(sess.state.proprioception)
        if (sess.state is not None and sess.state.proprioception is not None)
        else [0.0] * PROPRIOCEPTION_DIM
    )
    mask = (
        sess.state.imageMask
        if (sess.state is not None and sess.state.imageMask is not None)
        else sess.latest_image_mask
    )
    return VLAContext(
        session_id=sess.session_id,
        command_id=cmd.commandId,
        instruction=cmd.text,
        exo_ar_jpeg=sess.latest_rgb_jpeg,
        head_ego_jpeg=sess.latest_head_rgb_jpeg,
        image_mask=mask,
        proprioception_10d=prop,
    )


async def _send_control_json(sess: SessionState, target_ws: WebSocket, data: dict) -> bool:
    """Serialize writes onto a specific control WebSocket and fail gracefully if closed."""
    async with sess.control_ws_lock:
        if sess.control_ws is not target_ws:
            return False
        try:
            await target_ws.send_json(data)
            return True
        except (WebSocketDisconnect, RuntimeError):
            return False


async def _cancel_vla_task(sess: SessionState) -> None:
    sess.vla_streaming_active = False
    task = sess.vla_task
    sess.vla_task = None
    if task is not None and not task.done():
        task.cancel()
        with contextlib.suppress(asyncio.CancelledError):
            await task


async def _run_vla_stream_loop(
    sess: SessionState,
    target_ws: WebSocket,
    vla_backend: VLAActionExpertBackend,
    cmd: UserCommandPayload,
) -> None:
    """Background continuous VLA inference loop isolated from ws_session heartbeats and ws_stream reads."""
    min_interval = 1.0 / max(vla_backend.chunk_refresh_hz, 0.5)
    local_chunks = 0
    logger.info("[VLA] Starting command=%s session=%s text=%r", cmd.commandId, sess.session_id, cmd.text)

    try:
        while sess.vla_streaming_active and sess.control_ws is target_ws and sess.active_command is cmd:
            if local_chunks > 0:
                # Wait for either a fresh camera frame or the next cadence slot
                elapsed = time.monotonic() - sess.last_vla_chunk_sent_sec
                wait_s = max(0.0, min_interval - elapsed)
                if wait_s > 0.0:
                    await asyncio.sleep(wait_s)
                if not sess.vla_streaming_active or sess.control_ws is not target_ws:
                    break
                # Wait briefly for a fresh frame if none arrived yet, while still keeping chunks alive
                sess.vla_wakeup_event.clear()
                with contextlib.suppress(TimeoutError):
                    await asyncio.wait_for(sess.vla_wakeup_event.wait(), timeout=min_interval)

            if not sess.vla_streaming_active or sess.control_ws is not target_ws or sess.active_command is not cmd:
                break

            t0 = time.perf_counter()
            ctx = _build_vla_context(sess, cmd)
            chunk = await vla_backend.predict_chunk(ctx)
            infer_ms = (time.perf_counter() - t0) * 1000.0

            if not sess.vla_streaming_active or sess.control_ws is not target_ws or sess.active_command is not cmd:
                break

            sent = await _send_control_json(
                sess,
                target_ws,
                make_envelope("vla_action_chunk", chunk.model_dump(mode="json")),
            )
            if not sent:
                logger.info("[VLA] Control socket closed; stopping stream for session=%s", sess.session_id)
                break

            sess.last_vla_chunk_sent_sec = time.monotonic()
            sess.vla_chunks_emitted += 1
            local_chunks += 1

            mean_stop = 0.0
            if chunk.actions:
                half = max(1, len(chunk.actions) // 2)
                mean_stop = sum(step[11] for step in chunk.actions[:half] if len(step) >= 12) / float(half)

            if local_chunks == 1 or local_chunks % 10 == 0 or mean_stop >= 0.75:
                first = chunk.actions[0] if chunk.actions else [0.0] * 12
                logger.info(
                    "[VLA] session=%s cmd=%s chunk#%d infer=%.1fms vx=%.2f vy=%.2f yaw=%.2f fire=%.2f stop=%.2f mask=(%d,%d)",
                    sess.session_id,
                    cmd.commandId,
                    local_chunks,
                    infer_ms,
                    first[0],
                    first[1],
                    first[2],
                    first[6],
                    mean_stop,
                    int(ctx.image_mask.exo_ar),
                    int(ctx.image_mask.head_ego),
                )

            if mean_stop >= 0.75:
                sess.vla_streaming_active = False
                logger.info(
                    "[VLA] Policy emitted stop_flag=%.2f; completed cmd=%s after %d chunks",
                    mean_stop,
                    cmd.commandId,
                    local_chunks,
                )
                break
    except asyncio.CancelledError:
        raise
    except Exception:
        logger.exception("[VLA] Unhandled error in VLA stream loop for session=%s", sess.session_id)
        sess.vla_streaming_active = False


def create_app(
    planner: PlannerBackend | None = None,
    vla_backend: VLAActionExpertBackend | None = None,
) -> FastAPI:
    app = FastAPI(title="WanzerAR Embodied Brain", version="0.1.0")
    active_planner: PlannerBackend = planner or create_planner_from_env()
    active_vla: VLAActionExpertBackend | None = (
        vla_backend if vla_backend is not None else create_vla_backend_from_env()
    )
    sessions: dict[str, SessionState] = {}

    @app.get("/health")
    async def health() -> dict:
        return {
            "status": "ok",
            "protocolVersion": PROTOCOL_VERSION,
            "controlMode": "vla" if active_vla is not None else "skill",
            "plannerBackend": active_vla.name if active_vla is not None else active_planner.name,
            "vlaBackend": active_vla.name if active_vla is not None else None,
            "activeSessions": len(sessions),
        }

    @app.websocket("/ws/session/{session_id}")
    async def ws_session(websocket: WebSocket, session_id: str) -> None:
        await websocket.accept()
        sess = sessions.setdefault(session_id, SessionState(session_id=session_id))
        if sess.control_ws is not None and sess.control_ws is not websocket:
            logger.info("[Brain] Replacing existing control socket for session=%s", session_id)
            await _cancel_vla_task(sess)
        sess.control_ws = websocket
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
                        activePlannerBackend=active_vla.name if active_vla is not None else active_planner.name,
                        recommendedKeyframeHz=active_vla.rate_hz if active_vla is not None else 2.0,
                    )
                    await _send_control_json(sess, websocket, make_envelope("session_ack", ack.model_dump()))

                elif env.type == "wanzer_state":
                    sess.state = WanzerStatePayload.model_validate(env.payload)
                    if sess.state.imageMask is not None:
                        sess.latest_image_mask = sess.state.imageMask

                elif env.type == "scene_graph_update":
                    incoming = SceneGraphPayload.model_validate(env.payload)
                    enriched = sess.scene_mgr.update_from_client_geometry(incoming)
                    # Echo Set-of-Mark enriched SceneGraph back to UE HUD for 3D SoM overlay
                    await _send_control_json(
                        sess, websocket, make_envelope("scene_graph_update", enriched.model_dump())
                    )

                elif env.type == "user_command":
                    cmd = UserCommandPayload.model_validate(env.payload)
                    sess.active_command = cmd
                    sess.replan_attempts = 0
                    if active_vla is not None:
                        await _cancel_vla_task(sess)
                        active_vla.reset_session(session_id)
                        sess.vla_streaming_active = True
                        sess.vla_wakeup_event.set()
                        sess.vla_task = asyncio.create_task(
                            _run_vla_stream_loop(sess, websocket, active_vla, cmd)
                        )
                    else:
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
                        await _send_control_json(
                            sess, websocket, make_envelope("skill_plan", plan.model_dump())
                        )

                elif env.type == "skill_feedback":
                    fb = SkillFeedbackPayload.model_validate(env.payload)
                    if active_vla is None and fb.status == "failed" and sess.active_command is not None:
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
                            await _send_control_json(
                                sess, websocket, make_envelope("skill_plan", replan.model_dump())
                            )

                elif env.type == "heartbeat":
                    await _send_control_json(sess, websocket, make_envelope("heartbeat", {"ok": True}))

        except WebSocketDisconnect:
            pass
        finally:
            # Only clean up if this socket is still the active owner of session_id
            if sess.control_ws is websocket:
                await _cancel_vla_task(sess)
                sess.control_ws = None
                if sessions.get(session_id) is sess:
                    sessions.pop(session_id, None)
                logger.info("[Brain] Control session closed cleanly: %s", session_id)
            else:
                logger.info("[Brain] Stale control socket closed for session=%s (new socket preserved)", session_id)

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
                    sess.latest_head_rgb_jpeg = parsed.head_rgb_jpeg
                    sess.latest_image_mask = PolicyImageMask(
                        exo_ar=parsed.image_mask.get("exo_ar", True),
                        head_ego=parsed.image_mask.get("head_ego", parsed.head_rgb_jpeg is not None),
                    )
                except ValueError:
                    sess.latest_rgb_jpeg = frame_bytes

                sess.latest_frame_seq += 1
                if sess.vla_streaming_active:
                    sess.vla_wakeup_event.set()
        except WebSocketDisconnect:
            pass

    return app


app = create_app()
