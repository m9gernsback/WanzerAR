"""Unit & WebSocket integration tests for G3 Step 4 dual-camera stream and VLA Action Expert loop."""

from __future__ import annotations

import json
import struct
from pathlib import Path

import jsonschema
from fastapi.testclient import TestClient

from wanzer_brain.perception import parse_binary_keyframe
from wanzer_brain.protocol import VlaActionChunkPayload
from wanzer_brain.server import create_app, make_envelope
from wanzer_brain.vla import MockVLAActionExpert

SCHEMA_PATH = Path(__file__).resolve().parents[2] / "schemas" / "protocol.schema.json"


def _build_dual_camera_packet(exo_jpeg: bytes, head_jpeg: bytes | None, mask: dict[str, bool]) -> bytes:
    header = {
        "frameId": "kf-dual-1",
        "timestampMs": 1797652801000,
        "width": 224,
        "height": 224,
        "intrinsics": [210.0, 210.0, 112.0, 112.0],
        "cameraPoseWorld": {"position": [-2.65, -1.45, 1.45], "yawRad": 0.84, "pitchRad": -0.28, "rollRad": 0.0},
        "hasDepth": False,
        "rgbBytes": len(exo_jpeg),
        "depthBytes": 0,
        "headRgbBytes": len(head_jpeg) if head_jpeg else 0,
        "imageMask": mask,
    }
    hbytes = json.dumps(header).encode("utf-8")
    return struct.pack("<I", len(hbytes)) + hbytes + exo_jpeg + (head_jpeg or b"")


def test_dual_camera_binary_keyframe_parse_and_mask() -> None:
    exo = b"\xff\xd8EXO_FRAME\xff\xd9"
    head = b"\xff\xd8HEAD_FRAME\xff\xd9"
    raw = _build_dual_camera_packet(exo, head, {"exo_ar": True, "head_ego": True})
    parsed = parse_binary_keyframe(raw)

    assert parsed.width == 224 and parsed.height == 224
    assert parsed.rgb_jpeg == exo
    assert parsed.head_rgb_jpeg == head
    assert parsed.image_mask == {"exo_ar": True, "head_ego": True}

    # Monocular View-Dropout packet (head_ego masked out)
    raw_mono = _build_dual_camera_packet(exo, b"", {"exo_ar": True, "head_ego": False})
    parsed_mono = parse_binary_keyframe(raw_mono)
    assert parsed_mono.head_rgb_jpeg is None
    assert parsed_mono.image_mask == {"exo_ar": True, "head_ego": False}


def test_websocket_vla_closed_loop_streaming_and_stop() -> None:
    schema = json.loads(SCHEMA_PATH.read_text(encoding="utf-8"))
    vla = MockVLAActionExpert(horizon_steps=8, rate_hz=10.0)
    vla.chunk_refresh_hz = 100.0  # allow immediate stream-driven chunk during fast test
    app = create_app(vla_backend=vla)
    client = TestClient(app)

    health = client.get("/health").json()
    assert health["controlMode"] == "vla"
    assert health["vlaBackend"] == "mock-vla-12d"

    with (
        client.websocket_connect("/ws/session/vla-test") as ws_ctrl,
        client.websocket_connect("/ws/stream/vla-test") as ws_stream,
    ):
        # 1) Handshake recommends 10 Hz policy stream
        ws_ctrl.send_json(
            make_envelope(
                "session_hello",
                {
                    "platform": "windows",
                    "clientEngine": "ue5.9",
                    "mechId": "wap002",
                    "arScale": 0.13,
                    "capabilities": {
                        "hasLidarDepth": False,
                        "hasLocalNneDepth": True,
                        "hasNativeVio": False,
                        "hasSceneMesh": True,
                    },
                },
            )
        )
        ack = ws_ctrl.receive_json()
        assert ack["type"] == "session_ack"
        assert ack["payload"]["recommendedKeyframeHz"] == 10.0
        assert ack["payload"]["activePlannerBackend"] == "mock-vla-12d"

        # 2) Upload 10D proprioception + dual-camera policy frame
        ws_ctrl.send_json(
            make_envelope(
                "wanzer_state",
                {
                    "position": [-1.5, -0.5, 0.6],
                    "yaw": 1.3,
                    "arScale": 0.13,
                    "heightMeters": 1.209,
                    "grounded": True,
                    "stance": "idle",
                    "proprioception": [-1.24, -0.41, 0.5, 0.96, 0.27, 0.0, 0.0, 0.0, 0.0, 0.0],
                    "imageMask": {"exo_ar": True, "head_ego": True},
                },
            )
        )
        ws_stream.send_bytes(
            _build_dual_camera_packet(
                b"\xff\xd8EXO\xff\xd9",
                b"\xff\xd8HEAD\xff\xd9",
                {"exo_ar": True, "head_ego": True},
            )
        )

        # 3) Send natural-language command -> immediately receives 12D vla_action_chunk
        ws_ctrl.send_json(
            make_envelope(
                "user_command",
                {"commandId": "cmd-vla-1", "text": "冲刺靠近复古点唱机并用轨炮打爆"},
            )
        )
        chunk_env = ws_ctrl.receive_json()
        jsonschema.validate(instance=chunk_env, schema=schema)
        assert chunk_env["type"] == "vla_action_chunk"
        chunk = VlaActionChunkPayload.model_validate(chunk_env["payload"])
        assert chunk.controlSpace == "wanzer_12d_h_norm"
        assert chunk.horizonSteps == 8
        assert len(chunk.actions[0]) == 12
        assert chunk.actions[0][3] == 1.0  # dash_weight=1.0
        assert chunk.actions[0][6] == 1.0  # fire_trigger=1.0
        assert chunk.imageMask is not None and chunk.imageMask.exo_ar and chunk.imageMask.head_ego

        # 4) Send stop command -> receives StopFlag=1.0 chunk
        ws_ctrl.send_json(
            make_envelope("user_command", {"commandId": "cmd-vla-stop", "text": "停止"})
        )
        # Drain any in-flight chunk from the previous command until stop chunk arrives
        stop_env = None
        for _ in range(5):
            msg = ws_ctrl.receive_json()
            if msg["type"] == "vla_action_chunk" and msg["payload"]["actions"][0][11] == 1.0:
                stop_env = msg
                break
        assert stop_env is not None
        jsonschema.validate(instance=stop_env, schema=schema)
        assert stop_env["payload"]["actions"][0][11] == 1.0


def test_websocket_same_session_reconnect_does_not_clobber_new_socket() -> None:
    """Closing an old control socket must never clear a newly connected socket sharing the same session_id."""
    vla = MockVLAActionExpert(horizon_steps=6, rate_hz=10.0)
    app = create_app(vla_backend=vla)
    client = TestClient(app)

    # Exact UE reconnect order: open old -> open new with same session_id -> close old -> use new
    ws_old_cm = client.websocket_connect("/ws/session/ue-reconnect-order")
    ws_old = ws_old_cm.__enter__()
    ws_old.send_json(make_envelope("heartbeat", {}))
    assert ws_old.receive_json()["type"] == "heartbeat"

    with client.websocket_connect("/ws/session/ue-reconnect-order") as ws_new:
        # Old socket disconnects AFTER new socket has already connected
        ws_old_cm.__exit__(None, None, None)

        # New socket must remain alive and able to run VLA commands + heartbeats
        ws_new.send_json(make_envelope("heartbeat", {}))
        assert ws_new.receive_json()["type"] == "heartbeat"

        ws_new.send_json(
            make_envelope("user_command", {"commandId": "cmd-after-reconn", "text": "攻击点唱机"})
        )
        msg = ws_new.receive_json()
        assert msg["type"] == "vla_action_chunk"
        assert msg["payload"]["controlSpace"] == "wanzer_12d_h_norm"


def test_websocket_heartbeat_never_blocked_by_vla_inference() -> None:
    """Control channel heartbeats must reply immediately even while a slow VLA GPU chunk is running."""
    import asyncio
    import time

    class _SlowVLA(MockVLAActionExpert):
        async def predict_chunk(self, ctx):  # type: ignore[override]
            await asyncio.sleep(0.35)
            return await super().predict_chunk(ctx)

    app = create_app(vla_backend=_SlowVLA(horizon_steps=6, rate_hz=10.0))
    client = TestClient(app)

    with client.websocket_connect("/ws/session/vla-hb-test") as ws_ctrl:
        ws_ctrl.send_json(
            make_envelope("user_command", {"commandId": "cmd-slow", "text": "攻击点唱机"})
        )
        t0 = time.perf_counter()
        ws_ctrl.send_json(make_envelope("heartbeat", {}))
        reply = ws_ctrl.receive_json()
        hb_elapsed = time.perf_counter() - t0
        assert reply["type"] == "heartbeat"
        assert hb_elapsed < 0.25, f"Heartbeat was blocked by VLA inference ({hb_elapsed:.3f}s)"

        # Next message should be the completed VLA chunk
        chunk_msg = ws_ctrl.receive_json()
        assert chunk_msg["type"] == "vla_action_chunk"
