"""End-to-end WebSocket handshake & mock planning tests for the Brain Server."""

from __future__ import annotations

from fastapi.testclient import TestClient

from wanzer_brain.server import create_app


def test_health_endpoint() -> None:
    client = TestClient(create_app())
    resp = client.get("/health")
    assert resp.status_code == 200
    body = resp.json()
    assert body["status"] == "ok"
    assert body["protocolVersion"] == "0.1.0"


def test_websocket_hello_and_climb_plan() -> None:
    client = TestClient(create_app())
    with client.websocket_connect("/ws/session/test-ue59") as ws:
        ws.send_json(
            {
                "protocolVersion": "0.1.0",
                "type": "session_hello",
                "msgId": "hello-1",
                "timestampMs": 1797652800000,
                "payload": {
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
            }
        )
        ack = ws.receive_json()
        assert ack["type"] == "session_ack"
        assert ack["payload"]["activeDepthBackend"] == "client-nne"
        assert ack["payload"]["activePlannerBackend"] == "mock-rule-planner"

        ws.send_json(
            {
                "protocolVersion": "0.1.0",
                "type": "user_command",
                "msgId": "cmd-1",
                "timestampMs": 1797652800500,
                "payload": {
                    "commandId": "c-climb",
                    "text": "爬上前面的盒子",
                    "priority": "normal",
                },
            }
        )
        plan = ws.receive_json()
        assert plan["type"] == "skill_plan"
        assert plan["payload"]["commandId"] == "c-climb"
        skills = [s["skill"] for s in plan["payload"]["steps"]]
        assert skills == ["navigate_to", "climb_ledge"]
