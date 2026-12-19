# WanzerAR 通信与技能协议规范（PROTOCOL）

本文档规定 **AR 客户端（Desktop / iOS）** 与 **具身大脑服务（Brain Server）** 之间的通信传输、消息格式与技能执行契约。机器可读的唯一契约定义位于 [`schemas/protocol.schema.json`](../schemas/protocol.schema.json)。

---

## 1. 传输层设计

### 1.1 通道划分
- **控制与状态通道（WebSocket Text / JSON）**：`ws://<host>:8765/ws/session/<session_id>`
  - 低频结构化消息：会话握手、用户自然语言指令、3D 场景图摘要、技能计划、逐帧状态遥测、技能执行反馈。
- **感知帧通道（WebSocket Binary 或独立通道）**：`ws://<host>:8765/ws/stream/<session_id>`
  - 客户端上传压缩 RGB 关键帧（JPEG，带时间戳、相机内参 `K` 与 6DoF 位姿 `T_world_cam`）；
  - iOS 端可选附带压缩 LiDAR 深度帧（16-bit PNG / float16 毫米图）与增量 `ARMeshAnchor` 网格块；
  - Desktop 端由 Brain 侧运行 DA3 推理后，通过同通道下发低分辨率量化深度图（供客户端做实时深度遮挡 Pre-Pass）与 2.5D Heightfield 碰撞块。

### 1.2 局域网发现与断线安全
- Brain Server 启动时支持 mDNS / Bonjour 广播（`_wanzer-brain._tcp`），供 iOS 客户端自动发现局域网内的 PC/Mac 大脑主机，同时支持手动输入 IP/端口或云端 `wss://` 地址。
- **断线保护**：客户端若超过 `3.0 s` 未收到 Brain 心跳，**不得中断本地 60 Hz 渲染与物理**，当前正在执行的单步技能安全收尾后进入 `idle` 待机，并在 HUD 显示重连状态。

---

## 2. 核心消息类型

所有 JSON 控制消息遵循统一信封：

```json
{
  "protocolVersion": "0.1.0",
  "type": "user_command",
  "msgId": "uuid-v4",
  "timestampMs": 1797652800000,
  "payload": {}
}
```

### 2.1 会话与能力握手（`session_hello` / `session_ack`）
- 客户端上报：`platform`（`windows` | `macos` | `ios`）、`capabilities`（`hasLidarDepth`, `hasNativeVio`, `hasSceneMesh`, `supportedMechs`）、当前 `mechId`（如 `wap002`）与 `arScale`。
- 脑端回复：`sessionId`、`activeDepthBackend`、`activePlannerBackend`、推荐关键帧上传频率。

### 2.2 本体感知上报（`wanzer_state`，Client → Brain，5–10 Hz）
- `pose`: `{ position: [x, y, z], yaw: rad }`（AR 世界坐标系，米）
- `arScale`: 当前缩放比例 & 有效身高 `heightMeters`
- `grounded`: 是否着地
- `stance`: `idle` | `walking` | `dashing` | `climbing` | `in_cover` | `attacking` | `guarding` | `staggered`
- `activeSkillId`: 当前正在执行的技能 ID（可为空）
- `resources`: `{ hp, boost, heat }`

### 2.3 3D 场景图同步（`scene_graph_update`，双向）
- iOS 端由本地 ARKit 几何解析后上报骨架节点 + 脑端补充语义标签；Desktop 端由脑端 DA3 + Grounding 融合后下发给客户端渲染调试与导航。
- 核心字段：
  - `floorY`: 主支撑平面高度
  - `objects[]`: `{ id, label, somId, bbox3d: { min, max }, centroid, topSurfaceY, confidence, affordances: ["walkable"|"climbable"|"cover"|"obstacle"|"target"] }`
  - `ledges[]`: `{ id, start: [x,y,z], end: [x,y,z], normal: [x,y,z], topY, bottomY, heightRatioH }`

### 2.4 用户指令（`user_command`，Client → Brain）
- `text`: 自然语言文本（支持中/英文，来自文本输入框或客户端语音转写）
- `pointingRay`: 可选，用户在 AR 画面上点击/指认屏幕坐标转换出的世界空间射线 `{ origin, direction }`（用于消歧“爬上**这个**盒子”）
- `priority`: `normal` | `interrupt`（`interrupt` 如“停下！”、“立刻防御！”会直接中断当前计划）

### 2.5 规划与技能下发（`skill_plan`，Brain → Client）
- `planId`: 规划批次 ID
- `reasoningSummary`: 面向用户的简短中文思考摘要（显示在 HUD 气泡中，如“识别到白色收纳盒 [O2] 高 0.65H，规划先绕过水杯 [O1] 再助推攀爬”）
- `replaceQueue`: `true`（抢占现有队列）或 `false`（追加）
- `steps[]`: 有序 `SkillDirective` 列表，每步包含：
  - `skillId`
  - `skill`: 技能名（见第 3 节）
  - `params`: 技能参数对象
  - `timeoutSec`: 单步超时保护
  - `onFailure`: `replan` | `skip` | `abort`

### 2.6 技能执行反馈（`skill_feedback`，Client → Brain）
- `planId`, `skillId`
- `status`: `started` | `running` | `succeeded` | `failed` | `cancelled`
- `progress`: `0.0 ~ 1.0`
- `failureCode`: 当 `failed` 时必须给出明确枚举：`PATH_BLOCKED` | `TARGET_UNREACHABLE` | `LEDGE_TOO_HIGH` | `TARGET_LOST` | `TIMEOUT` | `PHYSICS_STUCK` | `INTERRUPTED`
- `detail`: 可读诊断信息（附带触发重规划的关键帧编号）

---

## 3. Wanzer 技能原语契约（Skill Primitives v0.1）

所有客户端（Desktop / iOS）与无头仿真器必须一致实现以下 8 个核心技能原语：

| 技能名 `skill` | 关键参数 `params` | 客户端预期行为与动画映射 | 成功条件 |
|---|---|---|---|
| `navigate_to` | `targetPos: [x,y,z]`, `stopRadiusH?`, `locomotion?: "walk"\|"dash"\|"auto"`, `faceTargetPos?` | 2.5D/3D A\* 寻路 + 动态避障；按距离与设置选择 `walkF`/`walkB`/`dash`，自动距离匹配零滑步 | 水平距离 `≤ stopRadiusH * H` 且速度归零 |
| `climb_ledge` | `ledgeId?`, `approachPos`, `ledgeEdge: [p1, p2]`, `topPos: [x,y,z]`, `mode?: "autostep"\|"mantle_boost"` | 走至起攀位对齐边缘法线 → 启动助推/跳跃起势 + 双臂 2-Bone IK 抓缘抬升质心 → 顶部 `IDO_landing` 着陆 | 机甲双足着地于 `topPos` 附近且 `y ≥ topPos.y - 0.08*H` |
| `take_cover` | `obstacleId`, `coverPos`, `threatPos`, `stance?: "crouch"\|"wall_hug"` | 移动到障碍物背面遮蔽点，切入 `CVR_move_*` 或 `IDO_wait_sit_lp`，朝向安全观察位 | 位于掩体位且与 `threatPos` 之间存在障碍遮挡 |
| `attack_target` | `targetId?`, `targetPos: [x,y,z]`, `weapon: "gun"\|"shoulder"\|"both"\|"railgun"\|"melee"`, `meleeStyle?: "strike"\|"pile"\|"rod"`, `burstCount?` | 上身骨骼遮罩瞄准 `targetPos`；若超出射程先返回 `TARGET_UNREACHABLE` 或由规划器前置 `navigate_to`；播放对应 `ATK_*` 链并触发真实表面弹着 VFX | 完成指定轮次攻击动画收势 |
| `defend` | `threatPos?`, `durationSec` | 面向威胁方向进入 `DEF_hand_st → lp → ed` 举盾防御 | 持续满 `durationSec` 或被高优先级指令打断 |
| `interact_pickup` | `targetId?`, `targetPos`, `hand?: "L"\|"R"` | 靠近目标后播放 `BTN_pickup_L/R_st → ed` + 手臂 IK 伸向目标坐标 | 动作收势完成 |
| `patrol` | `waypoints: [x,y,z][]`, `loop: boolean` | 沿路点循环导航并配合 `J_neck` 头部周期性扫视环境 | 非循环走完所有路点；循环模式运行至被打断 |
| `stop` | `pose?: "idle"\|"sit"` | 立即中止当前动作链并平滑过渡到 `IDO_wait_lp` 或 `IDO_wait_sit_lp` | 进入静止目标姿态 |

---

## 4. 未来扩展槽位：Continuous VLA Action Chunk（v0.2 预留）

当 Phase 5 接入连续动作型 VLA（如微调后的 `Qwen-VLA` / `GR00T` / `π0.5`）时，协议通过新增 `vla_action_chunk` 消息平滑扩展，不破坏既有 Skill 协议：

- `horizonSteps`: 动作块步数（例如 16~50 步 @ 20–50 Hz）
- `controlSpace`: `"root_vel_and_ee"`（根部速度 + 末端目标位姿，驱动客户端 IK/AnimGraph）或 `"joint_targets"`（驱动物理 WBC 关节目标角）
- `actions`: 连续浮点张量序列 + `chunkStartTimeMs`
