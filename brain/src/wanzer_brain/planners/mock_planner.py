"""Deterministic mock planner for M0/M1 protocol testing and offline smoke runs."""

from __future__ import annotations

import uuid

from wanzer_brain.protocol import (
    SkillDirective,
    SkillPlanPayload,
    UserCommandPayload,
)
from .base import PlannerBackend, PlannerContext


class MockPlannerBackend(PlannerBackend):
    name = "mock-rule-planner"

    async def plan(
        self,
        command: UserCommandPayload,
        context: PlannerContext,
    ) -> SkillPlanPayload:
        text = command.text.strip().lower()
        plan_id = f"plan-{uuid.uuid4().hex[:8]}"
        steps: list[SkillDirective] = []

        if any(k in text for k in ("停", "stop", "halt", "待机")):
            steps.append(SkillDirective(skillId="s1", skill="stop", params={"pose": "idle"}))
            summary = "收到停止指令，Zenith HW2 立即进入待机姿态。"
        elif any(k in text for k in ("防御", "举盾", "defend", "guard")):
            steps.append(SkillDirective(skillId="s1", skill="defend", params={"durationSec": 4.0}))
            summary = "进入举盾防御姿态（DEF_hand）。"
        elif any(k in text for k in ("爬", "climb", "mantle", "上去")):
            ledge = context.scene_graph.ledges[0] if (context.scene_graph and context.scene_graph.ledges) else None
            top_pos = list(ledge.end) if ledge else [0.4, 0.0, 0.15]
            approach = list(ledge.start) if ledge else [0.2, 0.0, 0.0]
            steps.append(
                SkillDirective(
                    skillId="s1",
                    skill="navigate_to",
                    params={"targetPos": approach, "stopRadiusH": 0.35, "locomotion": "walk"},
                )
            )
            steps.append(
                SkillDirective(
                    skillId="s2",
                    skill="climb_ledge",
                    params={
                        "ledgeId": ledge.id if ledge else "mock-ledge-0",
                        "approachPos": approach,
                        "ledgeEdge": [approach, top_pos],
                        "topPos": top_pos,
                        "mode": "mantle_boost",
                    },
                )
            )
            summary = "规划导航至边缘并执行助推抓缘攀爬（Mock Planner）。"
        elif any(k in text for k in ("攻击", "射击", "肩炮", "打", "attack", "shoot")):
            target = (
                list(context.scene_graph.objects[0].centroid)
                if (context.scene_graph and context.scene_graph.objects)
                else [0.8, 0.0, 0.15]
            )
            weapon = "shoulder" if ("肩炮" in text or "shoulder" in text) else "gun"
            steps.append(
                SkillDirective(
                    skillId="s1",
                    skill="attack_target",
                    params={"targetPos": target, "weapon": weapon, "burstCount": 1},
                )
            )
            summary = f"锁定目标并发起 {weapon} 攻击（Mock Planner）。"
        else:
            steps.append(
                SkillDirective(
                    skillId="s1",
                    skill="navigate_to",
                    params={"targetPos": [0.5, 0.0, 0.0], "stopRadiusH": 0.25, "locomotion": "walk"},
                )
            )
            summary = "默认规划向前导航 0.5m（Mock Planner）。"

        return SkillPlanPayload(
            planId=plan_id,
            commandId=command.commandId,
            reasoningSummary=summary,
            replaceQueue=True,
            steps=steps,
        )
