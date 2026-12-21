"""Abstract interface for System 2 Embodied Planners (Local VLM, Cloud VLM, Future VLA)."""

from __future__ import annotations

from abc import ABC, abstractmethod
from dataclasses import dataclass

from wanzer_brain.perception.keyframe import ParsedKeyframe
from wanzer_brain.protocol import (
    SceneGraphPayload,
    SkillFeedbackPayload,
    SkillPlanPayload,
    UserCommandPayload,
    WanzerStatePayload,
)


@dataclass
class PlannerContext:
    session_id: str
    mech_id: str
    state: WanzerStatePayload | None
    scene_graph: SceneGraphPayload | None
    latest_rgb_jpeg: bytes | None = None
    latest_keyframe: ParsedKeyframe | None = None
    failed_feedback: SkillFeedbackPayload | None = None
    replan_attempt: int = 0


class PlannerBackend(ABC):
    name: str = "abstract"

    @abstractmethod
    async def plan(
        self,
        command: UserCommandPayload,
        context: PlannerContext,
    ) -> SkillPlanPayload:
        """Translate a natural-language user command + 3D context into a structured SkillPlan."""
