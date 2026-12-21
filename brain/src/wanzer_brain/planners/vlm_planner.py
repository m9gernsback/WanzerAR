"""Pluggable OpenAI-compatible VLM Planner for local RTX 5080 Qwen3-VL-8B (Ollama/vLLM) & Cloud VLM APIs."""

from __future__ import annotations

import json
import os
import re
import uuid

import httpx

from wanzer_brain.perception.scene_graph import SceneGraphManager
from wanzer_brain.protocol import SkillDirective, SkillPlanPayload, UserCommandPayload

from .base import PlannerBackend, PlannerContext
from .mock_planner import MockPlannerBackend

SYSTEM_PROMPT = """You are the System 2 Embodied AI Brain for Zenith HW2 (wap002), a Wanzer mech operating in Augmented Reality.
All coordinates MUST be in Right-Handed Z-up meters (RH Z-up m).
Convert the user's Chinese/English instruction, current Zenith state, and 3D Set-of-Mark SceneGraph into a strictly valid JSON SkillPlan:
{
  "reasoningSummary": "<concise Chinese explanation>",
  "replaceQueue": true,
  "steps": [
    {
      "skillId": "s1",
      "skill": "navigate_to | climb_ledge | take_cover | attack_target | defend | interact_pickup | patrol | stop",
      "params": { ... },
      "timeoutSec": 15.0,
      "onFailure": "replan"
    }
  ]
}
Skill params rules:
- navigate_to: {"targetPos":[x,y,z], "stopRadiusH":0.25, "locomotion":"walk|dash|auto", "faceTargetPos":[x,y,z] (optional)}
- climb_ledge: {"ledgeId":"...", "approachPos":[x,y,z], "ledgeEdge":[[x,y,z],[x,y,z]], "topPos":[x,y,z], "mode":"mantle_boost"}
- take_cover: {"obstacleId":"...", "coverPos":[x,y,z], "threatPos":[x,y,z], "stance":"crouch"}
- attack_target: {"targetPos":[x,y,z], "weapon":"gun|shoulder|both|railgun|melee", "burstCount":1}
- defend: {"threatPos":[x,y,z], "durationSec":4.0}
- interact_pickup: {"targetPos":[x,y,z], "hand":"L|R"}
- patrol: {"waypoints":[[x,y,z],...], "loop":false}
- stop: {"pose":"idle|sit"}
Return ONLY raw JSON with no markdown commentary."""


def extract_json_object(text: str) -> dict:
    """Robustly extract the first JSON object from VLM text output (handles ```json fences)."""
    cleaned = text.strip()
    fence = re.search(r"```(?:json)?\s*(\{.*\})\s*```", cleaned, flags=re.DOTALL)
    if fence:
        cleaned = fence.group(1)
    else:
        start = cleaned.find("{")
        end = cleaned.rfind("}")
        if start != -1 and end > start:
            cleaned = cleaned[start : end + 1]
    return json.loads(cleaned)


class OpenAICompatibleVLMPlanner(PlannerBackend):
    """Calls any OpenAI-compatible Chat Completions VLM endpoint (local Qwen3-VL via Ollama/vLLM or cloud)."""

    def __init__(
        self,
        base_url: str | None = None,
        api_key: str | None = None,
        model: str | None = None,
        timeout_sec: float = 12.0,
        fallback_planner: PlannerBackend | None = None,
    ) -> None:
        self.base_url = (base_url or os.getenv("WANZER_VLM_BASE_URL", "http://127.0.0.1:11434/v1")).rstrip("/")
        self.api_key = api_key or os.getenv("WANZER_VLM_API_KEY", "local-no-key")
        self.model = model or os.getenv("WANZER_VLM_MODEL", "qwen3-vl:8b")
        self.timeout_sec = timeout_sec
        self.fallback_planner = fallback_planner or MockPlannerBackend()
        self.name = f"vlm:{self.model}"

    def build_messages(self, command: UserCommandPayload, context: PlannerContext) -> list[dict]:
        sg_mgr = SceneGraphManager()
        if context.scene_graph is not None:
            sg_mgr.update_from_client_geometry(context.scene_graph)

        state_str = (
            f"Zenith state: pos={context.state.position}, yaw={context.state.yaw:.2f}rad, "
            f"H={context.state.heightMeters:.3f}m, stance={context.state.stance}"
            if context.state
            else "Zenith state: unknown (assume origin [0,0,0], H=0.232m)"
        )
        replan_str = ""
        if context.failed_feedback is not None:
            replan_str = (
                f"\nPREVIOUS ATTEMPT FAILED (replan #{context.replan_attempt}): "
                f"skillId={context.failed_feedback.skillId}, failureCode={context.failed_feedback.failureCode}, "
                f"detail={context.failed_feedback.detail}. Choose a safe alternate route or fallback skill."
            )

        user_text = (
            f"{state_str}\n"
            f"{sg_mgr.format_som_prompt_summary()}{replan_str}\n"
            f"User instruction: {command.text}"
        )

        user_content: list[dict] = [{"type": "text", "text": user_text}]
        b64_img = SceneGraphManager.encode_keyframe_base64(context.latest_rgb_jpeg)
        if b64_img:
            user_content.append(
                {
                    "type": "image_url",
                    "image_url": {"url": f"data:image/jpeg;base64,{b64_img}"},
                }
            )

        return [
            {"role": "system", "content": SYSTEM_PROMPT},
            {"role": "user", "content": user_content},
        ]

    def parse_vlm_response_to_plan(self, raw_content: str, command: UserCommandPayload) -> SkillPlanPayload:
        data = extract_json_object(raw_content)
        raw_steps = data.get("steps", [])
        if not isinstance(raw_steps, list) or len(raw_steps) == 0:
            raise ValueError("VLM returned empty steps list")

        steps: list[SkillDirective] = []
        for idx, item in enumerate(raw_steps, start=1):
            item_copy = dict(item)
            item_copy.setdefault("skillId", f"s{idx}")
            steps.append(SkillDirective.model_validate(item_copy))

        return SkillPlanPayload(
            planId=f"vlm-{uuid.uuid4().hex[:8]}",
            commandId=command.commandId,
            reasoningSummary=str(data.get("reasoningSummary", "VLM 已生成具身行动规划。")),
            replaceQueue=bool(data.get("replaceQueue", True)),
            steps=steps,
        )

    async def plan(
        self,
        command: UserCommandPayload,
        context: PlannerContext,
    ) -> SkillPlanPayload:
        url = f"{self.base_url}/chat/completions"
        payload = {
            "model": self.model,
            "messages": self.build_messages(command, context),
            "temperature": 0.1,
            "max_tokens": 512,
        }
        headers = {
            "Authorization": f"Bearer {self.api_key}",
            "Content-Type": "application/json",
        }

        try:
            async with httpx.AsyncClient(timeout=self.timeout_sec) as client:
                resp = await client.post(url, json=payload, headers=headers)
                resp.raise_for_status()
                body = resp.json()
                content = body["choices"][0]["message"]["content"]
                return self.parse_vlm_response_to_plan(content, command)
        except (httpx.HTTPError, KeyError, IndexError, ValueError, TypeError) as exc:
            # Never crash the real-time loop; degrade safely to scene-aware rule planner with clear Chinese summary
            fallback = await self.fallback_planner.plan(command, context)
            return fallback.model_copy(
                update={"reasoningSummary": f"[VLM降级回退: {type(exc).__name__}] {fallback.reasoningSummary}"}
            )
