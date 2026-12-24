"""Scene-graph-aware deterministic rule planner supporting composite instructions & PATH_BLOCKED replanning."""

from __future__ import annotations

import uuid

from wanzer_brain.protocol import (
    SceneObject,
    SkillDirective,
    SkillPlanPayload,
    UserCommandPayload,
)

from .base import PlannerBackend, PlannerContext


class MockPlannerBackend(PlannerBackend):
    name = "mock-rule-planner"

    @staticmethod
    def _find_object_by_keywords(objects: list[SceneObject], keywords: tuple[str, ...]) -> SceneObject | None:
        # Match keywords in priority order so semantic labels beat fallback SoM IDs (M1/M2)
        for k in keywords:
            for obj in objects:
                label_l = obj.label.lower()
                som_l = (obj.somId or "").lower()
                if k in label_l or k == som_l:
                    return obj
        return objects[0] if objects else None

    async def plan(
        self,
        command: UserCommandPayload,
        context: PlannerContext,
    ) -> SkillPlanPayload:
        text = command.text.strip().lower()
        plan_id = f"plan-{uuid.uuid4().hex[:8]}"
        objects = context.scene_graph.objects if context.scene_graph else []
        ledges = context.scene_graph.ledges if context.scene_graph else []
        cur_pos = context.state.position if context.state else (0.0, 0.0, 0.0)
        floor_z = context.scene_graph.floorZ if context.scene_graph else 0.0

        # Closed-loop automatic replanning when client reports PATH_BLOCKED / TARGET_UNREACHABLE
        if context.failed_feedback is not None and context.failed_feedback.failureCode in (
            "PATH_BLOCKED",
            "TARGET_UNREACHABLE",
            "PHYSICS_STUCK",
        ):
            lateral_sign = -1.0 if (context.replan_attempt % 2 == 1) else 1.0
            detour_wp = [round(cur_pos[0] + 0.15, 3), round(cur_pos[1] + lateral_sign * 0.28, 3), round(floor_z, 3)]
            final_wp = [round(cur_pos[0] + 0.45, 3), round(cur_pos[1] + lateral_sign * 0.10, 3), round(floor_z, 3)]
            return SkillPlanPayload(
                planId=plan_id,
                commandId=command.commandId,
                reasoningSummary=(
                    f"检测到路径受阻（{context.failed_feedback.failureCode}），"
                    f"自动重规划第 {context.replan_attempt} 次：横向绕行至新安全路径。"
                ),
                replaceQueue=True,
                steps=[
                    SkillDirective(
                        skillId="replan-s1",
                        skill="navigate_to",
                        params={"targetPos": detour_wp, "stopRadiusH": 0.30, "locomotion": "walk"},
                    ),
                    SkillDirective(
                        skillId="replan-s2",
                        skill="navigate_to",
                        params={"targetPos": final_wp, "stopRadiusH": 0.25, "locomotion": "auto"},
                    ),
                ],
            )

        steps: list[SkillDirective] = []
        summaries: list[str] = []

        if any(k in text for k in ("坐下", "蹲", "sit", "crouch")):
            steps.append(SkillDirective(skillId="s1", skill="stop", params={"pose": "sit"}))
            return SkillPlanPayload(
                planId=plan_id,
                commandId=command.commandId,
                reasoningSummary="Zenith HW2 切换至蹲坐待机姿态（wap_IDO_wait_sit_lp）。",
                replaceQueue=True,
                steps=steps,
            )

        if any(k in text for k in ("停", "stop", "halt", "待机")):
            steps.append(SkillDirective(skillId="s1", skill="stop", params={"pose": "idle"}))
            return SkillPlanPayload(
                planId=plan_id,
                commandId=command.commandId,
                reasoningSummary="收到停止指令，Zenith HW2 立即进入待机姿态。",
                replaceQueue=True,
                steps=steps,
            )

        if any(k in text for k in ("巡逻", "patrol")):
            wps = [
                [round(cur_pos[0] + 0.35, 3), round(cur_pos[1] - 0.15, 3), round(floor_z, 3)],
                [round(cur_pos[0] + 0.35, 3), round(cur_pos[1] + 0.20, 3), round(floor_z, 3)],
                [round(cur_pos[0], 3), round(cur_pos[1], 3), round(floor_z, 3)],
            ]
            steps.append(SkillDirective(skillId="s1", skill="patrol", params={"waypoints": wps, "loop": False}))
            return SkillPlanPayload(
                planId=plan_id,
                commandId=command.commandId,
                reasoningSummary="规划三点桌面巡逻路线（patrol）。",
                replaceQueue=True,
                steps=steps,
            )

        if any(k in text for k in ("拾取", "捡", "拿", "pickup", "grab")):
            target_obj = self._find_object_by_keywords(objects, ("book", "box", "m1"))
            target_pos = list(target_obj.centroid) if target_obj else [round(cur_pos[0] + 0.25, 3), round(cur_pos[1], 3), round(floor_z, 3)]
            hand = "L" if ("左" in text or "left" in text) else "R"
            steps.append(
                SkillDirective(
                    skillId="s1",
                    skill="interact_pickup",
                    params={"targetPos": target_pos, "hand": hand},
                )
            )
            return SkillPlanPayload(
                planId=plan_id,
                commandId=command.commandId,
                reasoningSummary=f"靠近目标并使用 {hand} 臂执行拾取动作（BTN_pickup_{hand}）。",
                replaceQueue=True,
                steps=steps,
            )

        if any(k in text for k in ("防御", "举盾", "defend", "guard")):
            steps.append(SkillDirective(skillId="s1", skill="defend", params={"durationSec": 4.0}))
            return SkillPlanPayload(
                planId=plan_id,
                commandId=command.commandId,
                reasoningSummary="进入举盾防御姿态（DEF_hand）。",
                replaceQueue=True,
                steps=steps,
            )

        if any(k in text for k in ("掩体", "躲", "隐蔽", "cover")):
            cover_obj = self._find_object_by_keywords(objects, ("mug", "box", "cover", "m2"))
            cover_pos = (
                [round(cover_obj.centroid[0] - 0.18, 3), round(cover_obj.centroid[1], 3), round(floor_z, 3)]
                if cover_obj
                else [0.2, -0.2, round(floor_z, 3)]
            )
            threat_pos = [0.8, 0.0, round(floor_z + 0.15, 3)]
            steps.append(
                SkillDirective(
                    skillId="s1",
                    skill="take_cover",
                    params={
                        "obstacleId": cover_obj.id if cover_obj else "obs-cover",
                        "coverPos": cover_pos,
                        "threatPos": threat_pos,
                        "stance": "crouch",
                    },
                )
            )
            return SkillPlanPayload(
                planId=plan_id,
                commandId=command.commandId,
                reasoningSummary="绕至障碍物背面遮蔽位进入掩体隐蔽状态。",
                replaceQueue=True,
                steps=steps,
            )

        if any(k in text for k in ("爬", "climb", "mantle", "上去")):
            ledge = ledges[0] if ledges else None
            top_pos = list(ledge.end) if ledge else [0.4, 0.0, 0.15]
            approach = list(ledge.start) if ledge else [0.2, 0.0, round(floor_z, 3)]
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
            return SkillPlanPayload(
                planId=plan_id,
                commandId=command.commandId,
                reasoningSummary="规划导航至边缘并执行助推抓缘攀爬。",
                replaceQueue=True,
                steps=steps,
            )

        # Support composite commands: e.g., "绕过杯子走到右侧，然后朝目标开肩炮"
        wants_nav = any(k in text for k in ("走", "去", "绕", "冲刺", "滑步", "右", "左", "前", "后", "move", "go", "dash", "walk"))
        wants_attack = any(k in text for k in ("攻击", "射击", "肩炮", "轨炮", "打", "开炮", "attack", "shoot", "railgun"))

        if wants_nav or not wants_attack:
            use_dash = any(k in text for k in ("冲刺", "滑步", "快", "dash", "sprint"))
            locomotion = "dash" if use_dash else "walk"
            tx, ty = 0.50, 0.05
            if "右" in text or "right" in text:
                tx, ty = 0.48, -0.18
            elif "左" in text or "left" in text:
                tx, ty = -0.25, 0.25
            elif "后" in text or "back" in text:
                tx, ty = round(cur_pos[0] - 0.30, 3), round(cur_pos[1], 3)

            nav_params: dict = {
                "targetPos": [tx, ty, round(floor_z, 3)],
                "stopRadiusH": 0.25,
                "locomotion": locomotion,
            }
            if any(k in text for k in ("斜", "锁定", "退", "back", "drift")) and objects:
                nav_params["faceTargetPos"] = list(objects[0].centroid)

            steps.append(SkillDirective(skillId=f"s{len(steps) + 1}", skill="navigate_to", params=nav_params))
            summaries.append(f"{'助推滑步' if use_dash else '动态避障步行'}前往 ({tx:.2f}, {ty:.2f})m")

        if wants_attack:
            # G1: Prioritize semantic 3DGS interactive prop keywords (jukebox, table_caddy, can, etc.)
            if any(k in text for k in ("点唱机", "音箱", "jukebox")):
                target_obj = self._find_object_by_keywords(objects, ("jukebox", "prop_jukebox", "m1"))
            elif any(k in text for k in ("调料", "餐巾", "瓶", "桌上", "易拉罐", "caddy", "bottle", "can")):
                target_obj = self._find_object_by_keywords(objects, ("table_caddy", "caddy", "can", "bottle", "m2", "m1"))
            else:
                target_obj = self._find_object_by_keywords(objects, ("jukebox", "table_caddy", "mug", "target", "doll", "m1", "m2"))
            target = list(target_obj.centroid) if target_obj else [0.55, -0.10, round(floor_z + 0.15, 3)]
            weapon = "gun"
            if "肩炮" in text or "shoulder" in text:
                weapon = "shoulder"
            elif "轨炮" in text or "railgun" in text:
                weapon = "railgun"
            elif "双炮" in text or "both" in text:
                weapon = "both"
            elif "近战" in text or "打桩" in text or "melee" in text:
                weapon = "melee"
            burst = 2 if any(k in text for k in ("连射", "扫射", "打爆", "破坏", "burst", "destroy")) else 1
            steps.append(
                SkillDirective(
                    skillId=f"s{len(steps) + 1}",
                    skill="attack_target",
                    params={"targetPos": target, "weapon": weapon, "burstCount": burst},
                )
            )
            label_desc = target_obj.label if target_obj else "目标"
            summaries.append(f"锁定 {label_desc} 并发起 {weapon} 攻击（x{burst}）")

        return SkillPlanPayload(
            planId=plan_id,
            commandId=command.commandId,
            reasoningSummary="，然后".join(summaries) + "。",
            replaceQueue=True,
            steps=steps,
        )
