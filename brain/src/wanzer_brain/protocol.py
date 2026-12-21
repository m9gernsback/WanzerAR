"""Pydantic v2 protocol models strictly synchronized with schemas/protocol.schema.json (v0.1.0).

All spatial coordinates use Right-Handed Z-up meters (RH Z-up m).
"""

from __future__ import annotations

from typing import Any, Literal

from pydantic import BaseModel, ConfigDict, Field

PROTOCOL_VERSION: Literal["0.1.0"] = "0.1.0"

Vec3 = tuple[float, float, float]
PlatformType = Literal["windows", "macos", "ios", "headless"]
MechId = Literal["wap002", "wap001", "wap004"]
StanceType = Literal[
    "idle",
    "walking",
    "dashing",
    "climbing",
    "in_cover",
    "attacking",
    "guarding",
    "staggered",
]
AffordanceType = Literal["walkable", "climbable", "cover", "obstacle", "target"]
SkillType = Literal[
    "navigate_to",
    "climb_ledge",
    "take_cover",
    "attack_target",
    "defend",
    "interact_pickup",
    "patrol",
    "stop",
]
SkillStatusType = Literal["started", "running", "succeeded", "failed", "cancelled"]
FailureCodeType = Literal[
    "PATH_BLOCKED",
    "TARGET_UNREACHABLE",
    "LEDGE_TOO_HIGH",
    "TARGET_LOST",
    "TIMEOUT",
    "PHYSICS_STUCK",
    "INTERRUPTED",
]
MessageType = Literal[
    "session_hello",
    "session_ack",
    "wanzer_state",
    "scene_graph_update",
    "user_command",
    "skill_plan",
    "skill_feedback",
    "vla_action_chunk",
    "heartbeat",
]


class BBox3D(BaseModel):
    model_config = ConfigDict(extra="forbid")
    min: Vec3
    max: Vec3


class Ray3D(BaseModel):
    model_config = ConfigDict(extra="forbid")
    origin: Vec3
    direction: Vec3


class ClientCapabilities(BaseModel):
    model_config = ConfigDict(extra="allow")
    hasLidarDepth: bool = False
    hasLocalNneDepth: bool = False
    hasNativeVio: bool = False
    hasSceneMesh: bool = False


class SessionHelloPayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    platform: PlatformType
    clientEngine: str = "ue5.9"
    mechId: MechId = "wap002"
    arScale: float = Field(ge=0.01, le=2.0, default=0.025)
    capabilities: ClientCapabilities


class SessionAckPayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    sessionId: str
    activeDepthBackend: str
    activePlannerBackend: str
    recommendedKeyframeHz: float = Field(ge=0.5, le=30.0, default=2.0)


class WanzerResources(BaseModel):
    model_config = ConfigDict(extra="forbid")
    hp: float = 100.0
    boost: float = 100.0
    heat: float = 0.0


class WanzerStatePayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    position: Vec3
    yaw: float
    arScale: float = Field(gt=0)
    heightMeters: float = Field(gt=0)
    grounded: bool = True
    stance: StanceType = "idle"
    activeSkillId: str | None = None
    resources: WanzerResources | None = None


class SceneObject(BaseModel):
    model_config = ConfigDict(extra="forbid")
    id: str
    somId: str | None = None
    label: str
    bbox3d: BBox3D
    centroid: Vec3
    topSurfaceZ: float
    confidence: float = Field(ge=0.0, le=1.0)
    affordances: list[AffordanceType]


class LedgeAnchor(BaseModel):
    model_config = ConfigDict(extra="forbid")
    id: str
    objectId: str | None = None
    start: Vec3
    end: Vec3
    normal: Vec3
    topZ: float
    bottomZ: float
    heightRatioH: float = Field(ge=0.0)


class SceneGraphPayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    revision: int = Field(ge=0)
    floorZ: float = 0.0
    objects: list[SceneObject] = Field(default_factory=list)
    ledges: list[LedgeAnchor] = Field(default_factory=list)


class UserCommandPayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    commandId: str
    text: str = Field(min_length=1)
    pointingRay: Ray3D | None = None
    priority: Literal["normal", "interrupt"] = "normal"


class SkillDirective(BaseModel):
    model_config = ConfigDict(extra="forbid")
    skillId: str
    skill: SkillType
    params: dict[str, Any] = Field(default_factory=dict)
    timeoutSec: float = Field(gt=0, default=15.0)
    onFailure: Literal["replan", "skip", "abort"] = "replan"


class SkillPlanPayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    planId: str
    commandId: str
    reasoningSummary: str
    replaceQueue: bool = True
    steps: list[SkillDirective]


class SkillFeedbackPayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    planId: str
    skillId: str
    status: SkillStatusType
    progress: float = Field(ge=0.0, le=1.0, default=0.0)
    failureCode: FailureCodeType | None = None
    detail: str | None = None


class VlaActionChunkPayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    chunkId: str
    horizonSteps: int = Field(ge=1)
    rateHz: float = Field(gt=0)
    controlSpace: Literal["root_vel_and_ee", "joint_targets"]
    actions: list[list[float]]


class ProtocolEnvelope(BaseModel):
    model_config = ConfigDict(extra="forbid")
    protocolVersion: Literal["0.1.0"] = PROTOCOL_VERSION
    type: MessageType
    msgId: str = Field(min_length=1)
    timestampMs: int = Field(ge=0)
    payload: dict[str, Any]
