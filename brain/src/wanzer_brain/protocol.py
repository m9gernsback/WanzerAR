"""Pydantic v2 protocol models strictly synchronized with schemas/protocol.schema.json (v0.1.0).

All spatial coordinates use Right-Handed Z-up meters (RH Z-up m).
"""

from __future__ import annotations

from collections.abc import Sequence
from typing import Any, Literal

from pydantic import BaseModel, ConfigDict, Field, model_validator

PROTOCOL_VERSION: Literal["0.1.0"] = "0.1.0"
PROPRIOCEPTION_DIM = 10
VLA_ACTION_DIM = 12
VLA_WEAPON_SLOTS: tuple[str, ...] = ("none", "gun", "shoulder", "both", "railgun", "melee")

Vec3 = tuple[float, float, float]
PlatformType = Literal["windows", "macos", "ios", "headless"]
MechId = Literal["wap002", "wap001", "wap004"]
ControlSpaceType = Literal["wanzer_12d_h_norm", "root_vel_and_ee", "joint_targets"]
VlaWeaponSlot = Literal["none", "gun", "shoulder", "both", "railgun", "melee"]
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


class PolicyImageMask(BaseModel):
    model_config = ConfigDict(extra="forbid")
    exo_ar: bool = True
    head_ego: bool = True


class PropState(BaseModel):
    model_config = ConfigDict(extra="forbid")
    deformRatio: float = Field(ge=0.0, le=1.0, default=0.0)
    isDestroyed: bool = False
    impactCount: int = Field(ge=0, default=0)
    displacedMeters: float = Field(ge=0.0, default=0.0)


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
    proprioception: list[float] | None = Field(
        default=None,
        min_length=PROPRIOCEPTION_DIM,
        max_length=PROPRIOCEPTION_DIM,
    )
    imageMask: PolicyImageMask | None = None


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
    propState: PropState | None = None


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


def encode_weapon_slot(weapon: VlaWeaponSlot) -> float:
    idx = VLA_WEAPON_SLOTS.index(weapon)
    return idx / float(len(VLA_WEAPON_SLOTS) - 1)


def decode_weapon_slot(value: float) -> VlaWeaponSlot:
    clamped = max(0.0, min(1.0, float(value)))
    idx = round(clamped * (len(VLA_WEAPON_SLOTS) - 1))
    return VLA_WEAPON_SLOTS[idx]  # type: ignore[return-value]


class VlaActionStep12D(BaseModel):
    """Canonical 12D H-normalized Zenith action step (wanzer_12d_h_norm, RH Z-up)."""

    model_config = ConfigDict(extra="forbid")
    move_vx_h: float = Field(ge=-1.0, le=1.0, default=0.0)
    move_vy_h: float = Field(ge=-1.0, le=1.0, default=0.0)
    yaw_rate: float = Field(ge=-1.0, le=1.0, default=0.0)
    dash_weight: float = Field(ge=0.0, le=1.0, default=0.0)
    aim_pitch_norm: float = Field(ge=-1.0, le=1.0, default=0.0)
    aim_yaw_norm: float = Field(ge=-1.0, le=1.0, default=0.0)
    fire_trigger: float = Field(ge=0.0, le=1.0, default=0.0)
    weapon_id_norm: float = Field(ge=0.0, le=1.0, default=0.0)
    climb_mantle_trigger: float = Field(ge=0.0, le=1.0, default=0.0)
    cover_toggle: float = Field(ge=0.0, le=1.0, default=0.0)
    defend_shield: float = Field(ge=0.0, le=1.0, default=0.0)
    stop_flag: float = Field(ge=0.0, le=1.0, default=0.0)

    def to_vector(self) -> list[float]:
        return [
            self.move_vx_h,
            self.move_vy_h,
            self.yaw_rate,
            self.dash_weight,
            self.aim_pitch_norm,
            self.aim_yaw_norm,
            self.fire_trigger,
            self.weapon_id_norm,
            self.climb_mantle_trigger,
            self.cover_toggle,
            self.defend_shield,
            self.stop_flag,
        ]

    @classmethod
    def from_vector(cls, vec: Sequence[float]) -> VlaActionStep12D:
        if len(vec) != VLA_ACTION_DIM:
            raise ValueError(f"Expected {VLA_ACTION_DIM}D wanzer_12d_h_norm action, got {len(vec)}")
        return cls(
            move_vx_h=max(-1.0, min(1.0, float(vec[0]))),
            move_vy_h=max(-1.0, min(1.0, float(vec[1]))),
            yaw_rate=max(-1.0, min(1.0, float(vec[2]))),
            dash_weight=max(0.0, min(1.0, float(vec[3]))),
            aim_pitch_norm=max(-1.0, min(1.0, float(vec[4]))),
            aim_yaw_norm=max(-1.0, min(1.0, float(vec[5]))),
            fire_trigger=max(0.0, min(1.0, float(vec[6]))),
            weapon_id_norm=max(0.0, min(1.0, float(vec[7]))),
            climb_mantle_trigger=max(0.0, min(1.0, float(vec[8]))),
            cover_toggle=max(0.0, min(1.0, float(vec[9]))),
            defend_shield=max(0.0, min(1.0, float(vec[10]))),
            stop_flag=max(0.0, min(1.0, float(vec[11]))),
        )


class VlaActionChunkPayload(BaseModel):
    model_config = ConfigDict(extra="forbid")
    chunkId: str = Field(min_length=1)
    commandId: str | None = None
    horizonSteps: int = Field(ge=1, le=64)
    rateHz: float = Field(gt=0.0, le=100.0)
    controlSpace: ControlSpaceType = "wanzer_12d_h_norm"
    imageMask: PolicyImageMask | None = None
    actions: list[list[float]] = Field(min_length=1)

    @model_validator(mode="after")
    def _validate_shape(self) -> VlaActionChunkPayload:
        if len(self.actions) != self.horizonSteps:
            raise ValueError(
                f"horizonSteps ({self.horizonSteps}) must match len(actions) ({len(self.actions)})"
            )
        if self.controlSpace == "wanzer_12d_h_norm":
            for idx, step in enumerate(self.actions):
                if len(step) != VLA_ACTION_DIM:
                    raise ValueError(
                        f"actions[{idx}] must have length {VLA_ACTION_DIM} for wanzer_12d_h_norm, got {len(step)}"
                    )
        return self


class ProtocolEnvelope(BaseModel):
    model_config = ConfigDict(extra="forbid")
    protocolVersion: Literal["0.1.0"] = PROTOCOL_VERSION
    type: MessageType
    msgId: str = Field(min_length=1)
    timestampMs: int = Field(ge=0)
    payload: dict[str, Any]
