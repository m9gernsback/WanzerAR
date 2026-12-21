import os

from .base import PlannerBackend, PlannerContext
from .mock_planner import MockPlannerBackend
from .vlm_planner import OpenAICompatibleVLMPlanner


def create_planner_from_env() -> PlannerBackend:
    """Select planner backend via WANZER_PLANNER env var ('mock' | 'vlm')."""
    mode = os.getenv("WANZER_PLANNER", "mock").strip().lower()
    if mode in ("vlm", "openai", "qwen", "local_vlm", "cloud_vlm"):
        return OpenAICompatibleVLMPlanner()
    return MockPlannerBackend()


__all__ = [
    "MockPlannerBackend",
    "OpenAICompatibleVLMPlanner",
    "PlannerBackend",
    "PlannerContext",
    "create_planner_from_env",
]
