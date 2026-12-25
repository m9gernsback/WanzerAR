# WanzerAR 通信与技能协议规范（PROTOCOL）

本文档规定 **UE 5.9 客户端（Win / macOS / iOS）** 与 **Python 具身大脑服务（Brain Server）** 之间的传输机制、坐标系约定、消息结构与 8 个核心技能原语契约。机器可读的唯一契约源为 [`schemas/protocol.schema.json`](../schemas/protocol.schema.json)。

---

## 1. 坐标系与传输约定

### 1.1 协议世界坐标系
- 所有协议消息中的三维点、包围盒、法线、射线均使用 **右手系、Z-up、单位：米（m）**。
- UE 客户端在 WebSocket 收发边界通过 `FWanzerCoordConvert` 完成与 UE 内部（左手系、Z-up、厘米）的统一互转。

### 1.2 通道划分
- **控制与状态通道（WebSocket Text / JSON）**：`ws://<host>:8765/ws/session/<session_id>`
  - 使用 UE 内置 `WebSockets` 模块连接，传输会话握手、用户自然语言指令、3D Scene Graph、SkillPlan、Zenith 本体遥测与技能反馈。
- **关键帧感知通道（WebSocket Binary）**：`ws://<host>:8765/ws/stream/<session_id>`
  - UE 客户端按需或低频（`2–5 Hz`，用户下达指令瞬间立刻触发一帧即时上传）发送压缩关键帧包：
    - Header（JSON 长度前缀）：`frameId`, `timestampMs`, `width`, `height`, `intrinsics: [fx, fy, cx, cy]`, `cameraPoseWorld`（RH Z-up m）, `hasDepth`；
    - Payload 1：JPEG RGB 关键帧；
    - Payload 2（可选）：16-bit 毫米深度图（来自 iOS ARKit LiDAR 或桌面 UE NNE DA3），供 Brain 精确完成 **2D Open-Vocab Grounding → 3D 物体坐标反投影**；
  - 若某桌面端未开启本地 NNE 深度模型（`hasLocalDepth: false`），则由 Brain 侧运行 DA3 后经同一通道回传压缩深度图与高度场块（作为降级兼容模式）。

### 1.3 局域网发现与断线保护
- Brain Server 支持 mDNS / Bonjour 广播（`_wanzer-brain._tcp`），供 iOS / macOS 真机零配置发现局域网内的 PC 大脑主机，同时支持手动配置 `ws://` 或云端 `wss://`。
- **断线保护**：客户端超过 `3.0 s` 未收到心跳时，UE 本地 60 FPS 渲染、物理、深度遮挡与当前单步动作收尾不受影响，安全转入 `idle` 并后台自动重连。

---

## 2. 核心消息类型

统一信封格式：

```json
{
  "protocolVersion": "0.1.0",
  "type": "user_command",
  "msgId": "uuid-v4",
  "timestampMs": 1797652800000,
  "payload": {}
}
```

### 2.1 `session_hello` / `session_ack`
- 客户端上报：`platform`（`windows` | `macos` | `ios` | `headless`）、`clientEngine`（`ue5.9`）、`mechId`（默认 `wap002`，即 Zenith HW2）、`arScale`、`capabilities`（`hasLidarDepth`, `hasLocalNneDepth`, `hasNativeVio`, `hasSceneMesh`）。
- 脑端回复：`sessionId`、`activeDepthBackend`、`activePlannerBackend`、`recommendedKeyframeHz`。

### 2.2 `wanzer_state`（UE → Brain，5–20 Hz）
- `position`: `[x, y, z]`（RH Z-up, m）
- `yaw`: 偏航角（rad，RH Z-up）
- `arScale` & `heightMeters`（当前有效身高 `H`）
- `grounded`: 是否着地
- `stance`: `idle` | `walking` | `dashing` | `climbing` | `in_cover` | `attacking` | `guarding` | `staggered`
- `activeSkillId`: 当前正在执行的技能 ID
- `resources`: `{ hp, boost, heat }`
- `proprioception`（可选，G3 正式化）：长度为 **10** 的 `H`-归一化本体状态向量（与 LeRobot `observation.state` 严格 1:1 对齐，全部在 Protocol RH Z-up 空间）：
  `[pos_x_h, pos_y_h, pos_z_h, yaw_sin, yaw_cos, vel_local_x_h, vel_local_y_h, stance_norm, aim_pitch_norm, aim_yaw_norm]`
- `imageMask`（可选，G3 正式化）：`{ "exo_ar": bool, "head_ego": bool }`，上报当前离屏策略相机的有效可见性掩码（用于 View Dropout 与 G4 单目实拍退化）。

### 2.3 `scene_graph_update`（双向同步）
- UE 客户端上报从 `UDynamicMeshComponent` / ARKit Mesh 自动提取的支撑平面高度 `floorZ`、候选可攀爬边缘 `ledges[]` 以及 G1 动态 3DGS 可交互物体（携带可选 `propState: { deformRatio, isDestroyed, impactCount, displacedMeters }` 实时形变/击毁/位移遥测）；Brain 补充经开放词汇 Grounding 识别的语义物体 `objects[]`（含 `somId` 视觉编号、`bbox3d`、`topSurfaceZ`、`affordances`）并下发同步给 UE 渲染调试 HUD 与技能瞄准。

### 2.4 `user_command`（UE → Brain）
- `commandId`、`text`（中文/英文自然语言，来自文本框或语音转写）
- `pointingRay`: 可选，用户点击屏幕某物体时转换出的世界射线 `{ origin, direction }`（用于消歧“爬上**这个**盒子”）
- `priority`: `normal` | `interrupt`

### 2.5 `skill_plan`（Brain → UE）
- `planId`、`commandId`、`reasoningSummary`（中文思维摘要，显示在 UE UMG HUD 上）
- `replaceQueue`: `true` 抢占当前技能队列 / `false` 追加
- `steps[]`: 有序 `SkillDirective`（`skillId`, `skill`, `params`, `timeoutSec`, `onFailure`）

### 2.6 `skill_feedback`（UE → Brain）
- `planId`, `skillId`, `status`（`started` | `running` | `succeeded` | `failed` | `cancelled`）, `progress`
- `failureCode`: `PATH_BLOCKED` | `TARGET_UNREACHABLE` | `LEDGE_TOO_HIGH` | `TARGET_LOST` | `TIMEOUT` | `PHYSICS_STUCK` | `INTERRUPTED`
- 收到 `failed` 且 `onFailure == "replan"` 时，Brain 立即请求最新关键帧并触发闭环重规划。

---

## 3. Zenith 技能原语契约（Skill Primitives v0.1）

UE `UStateTreeComponent` 必须确定性实现以下 8 个正交技能原语：

| 技能名 `skill` | 关键参数 `params` | UE 5.9 执行与动画映射 | 成功条件 |
|---|---|---|---|
| `navigate_to` | `targetPos: [x,y,z]`, `stopRadiusH?`, `locomotion?: "walk"\|"dash"\|"auto"`, `faceTargetPos?` | Dynamic Recast NavMesh 寻路 + 动态避障；Distance Matching 零滑步播放 `walkF`/`walkB`/`dash` | 水平距离 `≤ stopRadiusH * H` 且停稳 |
| `climb_ledge` | `ledgeId?`, `approachPos`, `ledgeEdge: [p1, p2]`, `topPos: [x,y,z]`, `mode?: "autostep"\|"mantle_boost"` | 走至起攀点对齐法线 → Motion Warping + 背部 Niagara 喷射 + Control Rig FBIK 双手锁缘抬升 → `IDO_landing` 着陆 | 着地于 `topPos` 附近且 `z ≥ topPos.z - 0.08*H` |
| `take_cover` | `obstacleId`, `coverPos`, `threatPos`, `stance?: "crouch"\|"wall_hug"` | 绕至障碍物背面遮蔽位，进入 `CVR_move_*` 或 `IDO_wait_sit_lp` | 抵达遮蔽位且与 `threatPos` 之间射线被真实网格遮挡 |
| `attack_target` | `targetId?`, `targetPos: [x,y,z]`, `weapon: "gun"\|"shoulder"\|"both"\|"railgun"\|"melee"`, `meleeStyle?: "strike"\|"pile"\|"rod"`, `burstCount?` | 上身骨骼遮罩瞄准 3D 目标；播放对应 `ATK_*` 链并触发命中真实深度网格的 Niagara 火花与弹痕 Decal | 完成指定攻击轮次并收势 |
| `defend` | `threatPos?`, `durationSec` | 转向威胁方向进入 `DEF_hand_st → lp → ed` | 持续满 `durationSec` 或被打断 |
| `interact_pickup` | `targetId?`, `targetPos`, `hand?: "L"\|"R"` | 靠近目标播放 `BTN_pickup_L/R_st → ed` + 手臂 Control Rig IK 伸向目标 | 动作收势完成 |
| `patrol` | `waypoints: [x,y,z][]`, `loop: boolean` | 沿路点循环导航并配合 `J_neck_001..004` LookAt IK 扫视场景 | 非循环走完；循环运行至被打断 |
| `stop` | `pose?: "idle"\|"sit"` | 中止当前 StateTree 任务并平滑过渡至 `IDO_wait_lp` / `IDO_wait_sit_lp` | 进入静止姿态 |

---

## 4. 连续动作 VLA 协议：`vla_action_chunk`（G3 / M5 正式契约）

供端到端连续动作 VLA（如 `SmolVLA`、`GR00T-N1.5`、`π0.5`）以 `10–20 Hz` 向 UE 下发未来 \(K = 1 \sim 64\) 步连续动作块（默认 `K = 8 ~ 16`），由 UE 60 Hz 确定性执行器（Temporal Ensembling + `ABP_Zenith_HW2` 零滑步合成 + 安全边界兜底）平滑消费。

### 4.1 载荷字段
- `chunkId`（必填）：动作块唯一 ID；
- `commandId`（可选）：关联的 `user_command.commandId`；
- `horizonSteps`（必填，`1..64`）：`actions` 数组长度；
- `rateHz`（必填，`(0, 100]`）：动作步采样率（典型 `10.0` 或 `20.0` Hz）；
- `controlSpace`（必填）：
  - `"wanzer_12d_h_norm"`（**G3 首发标准**）：12 维 `H`-归一化连续控制向量，与 `ARScale` 解耦；
  - `"root_vel_and_ee"`（预留）：连续根部速度 + 末端效应器位姿块；
  - `"joint_targets"`（预留）：连续关节目标角块（M5+ 全身物理控制 WBC）。
- `imageMask`（可选）：生成该动作块时使用的策略相机掩码 `{ "exo_ar": bool, "head_ego": bool }`；
- `actions`（必填）：形状为 `[horizonSteps][12]` 的浮点二维数组。

### 4.2 12 维 `wanzer_12d_h_norm` 动作空间规范（严格 RH Z-up & `H` 归一化）

| 维索引 | 名称 | 取值范围 | 物理语义与 UE 映射 |
|---|---|---|---|
| `0` | `move_vx_h` | `[-1, 1]` | 机体局部前向速度（`+X` 前），按当前 `DashSpeed(H)` 归一化 |
| `1` | `move_vy_h` | `[-1, 1]` | 机体局部侧向速度（RH `+Y` 左），按当前 `DashSpeed(H)` 归一化 |
| `2` | `yaw_rate` | `[-1, 1]` | 机体偏航角速度（RH `+` 左转/CCW），按最大转向角速度归一化 |
| `3` | `dash_weight` | `[0, 1]` | 步行（`< 0.5`）↔ 助推滑步 Dash（`>= 0.5`）切换权重 |
| `4` | `aim_pitch_norm` | `[-1, 1]` | 上身 2D AimOffset 俯仰（`+` 抬头），映射至 `[-45°, +45°]` |
| `5` | `aim_yaw_norm` | `[-1, 1]` | 上身 2D AimOffset 偏航（RH `+` 向左），映射至 UE `[-45°, +45°]`（取反） |
| `6` | `fire_trigger` | `[0, 1]` | 开火 / 攻击触发信号（`>= 0.5` 触发攻击） |
| `7` | `weapon_id_norm` | `[0, 1]` | 离散武器槽位归一化值：`idx / 5.0`（`0:none, 1:gun, 2:shoulder, 3:both, 4:railgun, 5:melee`） |
| `8` | `climb_mantle_trigger` | `[0, 1]` | 攀爬 / 喷射跃升触发预留位（`>= 0.5` 触发；首版数据填 `0.0`，保障后续增量接入零协议破坏） |
| `9` | `cover_toggle` | `[0, 1]` | 掩体姿态保持（`>= 0.5`） |
| `10` | `defend_shield` | `[0, 1]` | 独立左臂举盾防御（`>= 0.5`） |
| `11` | `stop_flag` | `[0, 1]` | 显式停止 / 任务完成待机保持（`>= 0.5`） |

### 4.3 10 维 `proprioception`（`observation.state`）规范

| 维索引 | 名称 | 取值范围 | 物理语义 |
|---|---|---|---|
| `0..2` | `pos_x_h, pos_y_h, pos_z_h` | `R` | Protocol RH Z-up 世界坐标除以当前有效身高 `H`（米） |
| `3..4` | `yaw_sin, yaw_cos` | `[-1, 1]` | `sin(yaw_brain_rad)`, `cos(yaw_brain_rad)` |
| `5..6` | `vel_local_x_h, vel_local_y_h` | `[-1, 1]` | 机体局部前向/左向速度（RH）除以 `DashSpeed(H)` |
| `7` | `stance_norm` | `[0, 1]` | `EWanzerStance` 索引归一化（`idx / 7.0`） |
| `8..9` | `aim_pitch_norm, aim_yaw_norm` | `[-1, 1]` | 当前上身 AimOffset 俯仰与 RH 偏航归一化（`÷ 45°`） |
