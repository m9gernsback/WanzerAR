# WanzerAR 系统架构与技术调研方案

> 版本：v0.1（2026-12）  
> 目标：以 **Zenith HW2（`wap002`）** 为首发核心机体，基于 `LeftAlive-Remake` 抽取的 Wanzer 资产，构建跨 **Windows / macOS / iOS** 的 AR 具身智能（Embodied AI / VLA）应用。

---

## 1. 首发目标机体与现有资产审计

### 1.0 首发范围约束：聚焦 Zenith HW2（`wap002`）

前期研发（M0–M4）**明确以 Zenith HW2（游戏内部 ID：`wap002` / `playerOldWAP`）为唯一主目标机体**：
- 全部 60 Hz 物理胶囊参数、双足贴地 IK、双臂抓缘攀爬 IK、轮滑助推特效、多武器挂点（`J_[LR]_wrist_weapon_800/801`、`J_[LR]_upArm_weapon_802/803`）、iOS USDZ 导出与 L2 评测基准均围绕 **Zenith HW2 (`wap002`)** 精细调优；
- 不在早期为多机型兼容分摊复杂度（如 Volk `wap001`、Zhelanie P3 `wap003`、Svarog `wap004` 的外观与差异化武器配置延后至 Zenith 闭环跑通后扩展）；
- 唯一跨资产借用：M3 攀爬/跃升阶段可选从 **Svarog (`wap004`)** 按核心骨骼名重定向其原生跳跃链（`wap_IDO_jump_*`）供 Zenith 使用。

### 1.1 机甲模型与材质基线

| 机体名（游戏角色） | 资产 ID | 顶点数 / 三角面 | 骨骼数 | 动画数 | 材质槽 | Plain GLB | Meshopt GLB | 定位 |
|---|---|---:|---:|---:|---:|---:|---:|---|
| **Zenith HW2**（`playerOldWAP`） | `wap002` | 150,175 / 152,379 | 131 | 110 | 8 | 24.1 MB | 8.6 MB | **唯一首发目标机体**（110/110 端到端验证，强化滑步冲刺） |
| **Volk**（`playerWAP`） | `wap001` | 60,028 / 54,612 | 126 | 110 | 7 | 17.7 MB | 8.5 MB | 远期扩展机体 |
| **Svarog**（`bossWAP`） | `wap004` | 48,576 / 59,988 | 138 | 77 | 6 | 17.0 MB | 6.2 MB | **跳跃/滞空动作重定向源**；远期扩展 |

- **刚性蒙皮优势**：单顶点受单根骨骼主导（无复杂软组织蒙皮撕裂），非常适合程序化 IK 与物理刚体近似。
- **核心骨骼命名统一**（以 `wap002` 实测为准）：
  - 根与躯干：`root` → `J_pelvis_001` → `J_hip_400` / `J_neck_001..004` / `J_chest_parts*`
  - 双臂与武器挂点：`J_[LR]_shoulder_*` → `J_[LR]_upArm_*` → `J_[LR]_foreArm_*` → `J_[LR]_wrist_*` → `J_[LR]_wrist_weapon_800/801`、`J_[LR]_upArm_weapon_802/803`
  - 双腿与轮滑组件：`J_[LR]_upLeg_*` → `J_[LR]_leg_*` → `J_[LR]_foot_*` + `J_[LR]_tire_in/out_*`
- **PBR 材质与渲染强约束**：每套材质包含 Albedo（`_a`）、Normal、ORM（`_smal` 通道压缩，metallic ≈ `0.55`）与 Emissive（`_e`）。**必须启用 IBL（环境光贴图）与 AgX Tone Mapping**，否则朝上装甲板过曝白化。

### 1.2 原生动画覆盖度与关键缺口分析

`wap001`/`wap002` 拥有完整的 `_st`（起手）→ `_lp`（循环）→ `_ed`（收势）/ `_atk`（打击）三段式动作语法：

- **原生完备覆盖**：
  - 地面移动与转向：`IDO_wait_lp`、`IDO_wait_sit_lp`、`IDO_walk_f0/f1/f2`、`IDO_walk_b0/b1/b2`、`IDO_step_F/B/L/R`、`IDO_walk_turn0/90/180_L/R`、`IDO_turn_around`
  - 推进冲刺与着陆：`IDO_dash_st/lp/ed`、`IDO_dash_roller*`、`IDO_dash_swing_L/R_lp`、`IDO_landing`、`IDO_ik_foot`
  - 掩体与交互：`CVR_move_L/R_st/lp/ed`、`BTN_pickup_L/R_st/ed`、`DEF_hand_st/lp/ed`
  - 多武器攻击：`ATK_shot_comboatk_L/R`、`ATK_shot_hand_*`、`ATK_bothshot_ready_*`、`ATK_shoulder_*`、`ATK_railgun_*`、`ATK_strike[_pile|_rod][_dash]_L/R`
  - 受击与撞墙反馈：`DMG_wall_F/B`、`DMG_knockback_small_F/B`、`DMG_tackle_*`、`DMG_EMP_*`、`DMG_destroy_F[_air]`
- **关键缺口（架构必须正面解决）**：
  1. **原生资产没有 `climb` / `mantle` / `vault` 攀爬动画**。
  2. **`wap001`/`wap002` 没有跳跃起跳/滞空动画**，但 **`wap004` 拥有原生跳跃动画链**（`wap_IDO_jump_st`、`wap_IDO_jump_rise_st/ed`、`wap_IDO_jump_lp`、`wap_IDO_jump_down_lp/ed`、`wap_ATK_strike_jump_L`、`wap_ATK_railgun_air_*`），可通过核心骨骼名映射重定向到 `wap001`/`wap002`。
  3. **所有移动动画都是 In-Place（原地动作）**：必须沿用 `LeftAlive-Remake` 的实测步幅法（`stride / duration` 距离匹配）驱动位移，确保任意缩放比例与移速下**零滑步**。

---

## 2. 跨平台 AR 架构（Windows / macOS / iOS）

### 2.1 2026 年平台能力调研结论

三端硬件与系统接口高度不对称，这是选型时必须正视的现实：

| 维度 | Windows | macOS | iOS (iPhone / iPad Pro) |
|---|---|---|---|
| **浏览器 WebXR AR** | 仅接 OpenXR 头显，普通桌面摄像头无原生 AR | ❌ Safari / Chrome 均不支持 | ❌ **截至 2026 年底 iOS Safari 仍无 WebXR Device API**（仅支持静态 USDZ Quick Look，无 AI 控制循环） |
| **相机与 6DoF 位姿** | USB/集成摄像头 / 手机推流 / 离线视频；需软件视觉里程计或固定机位平面标定 | 同左，额外原生支持 iPhone 连续互通相机 | ✅ **原生 ARKit 60 Hz 6DoF VIO** |
| **真实场景深度与碰撞网格** | 软件单目度量深度（**Depth Anything 3 `DA3METRIC-LARGE` / `DA3-Streaming`**）+ 在线高度场/TSDF | 同左（Apple Silicon MPS / CoreML） | ✅ **原生 ARKit LiDAR Scene Mesh (`ARMeshAnchor`) + Smoothed Depth + 人物/环境遮挡** |
| **本地 AI 算力** | 强（如 RTX 5080 16GB，可本地并行跑 DA3 + Qwen3-VL-8B） | 中强（Apple Silicon 统一内存，可跑 MLX VLM） | 弱/受功耗限制（适合作为薄端连接局域网 PC/Mac Brain 或云端 API） |

### 2.2 推荐总体架构：双平面解耦（Thin AR Client + Embodied Brain）

为同时实现「Windows/macOS 零门槛高速迭代」「最大程度复用 `LeftAlive-Remake` 代码」以及「iOS 获得真正的 ARKit + LiDAR 级 AR 体验」，系统采用严格的**双平面解耦架构**：

1. **AR 客户端平面（Client Plane，固定 60 FPS）**
   - **Windows / macOS 客户端（`clients/desktop`）**：
     - 渲染内核：**Three.js (pinned 0.169.0+) + WebGL2/WebGPU**，直接复用 `LeftAlive-Remake` 已验证的 `catalog`、`anim-graph`、`anim-layers`（61/70 骨骼上下身分层）、`AgX 1.12 + PMREM` 渲染管线；
     - 物理内核：**Rapier3D (`@dimforge/rapier3d-compat`)**，运行在纯逻辑层 `packages/sim-core` 中；
     - 桌面外壳：**Tauri v2**（开发期可直接浏览器 `vite dev` 运行，零打包开销；发布时打包为 Windows `.exe` / macOS `.app`）；
     - 视频源抽象层支持 4 种输入：本地摄像头（WebRTC `getUserMedia`）、手机无线推流（WebRTC/MJPEG）、桌面录屏/虚拟相机、**离线视频文件回放（核心评测手段）**。
   - **iOS 客户端（`clients/ios`）**：
     - 采用 **Swift + ARKit + RealityKit** 原生薄端（参见 [ADR-001](adr/001-cross-platform-ar-runtime.md)）；
     - 消费由 `LeftAlive-Remake/blender/*.blend` 自动管线导出的带骨骼动画 `.usdz`（或自定义 RealityKit 资产包）；
     - 原生获取 60 Hz 6DoF 位姿、`ARMeshAnchor` 真实三维网格碰撞体、`AREnvironmentProbeAnchor` 实时环境反射光与硬件级人物/物体深度遮挡；
     - 通过同一套 WebSocket 协议连接局域网内的 PC/Mac Brain Server 或云端 VLM API。
   - **备选逃生阀**：若后续需求强偏向“三端完全一套渲染与特效代码且不介意引入重型引擎”，由于 Brain、Protocol、Skill 契约与资产均独立，可无缝平滑接入 Unity 6 (AR Foundation) 客户端而无需重写 AI 大脑。

2. **具身智能大脑平面（Brain Plane，`brain/`，Python 3.12+）**
   - 可部署在 **本地 Windows GPU（RTX 5080 16GB）**、**局域网主机（供 iOS 手机低延迟直连）** 或 **云端 GPU/API**；
   - 负责重计算任务：桌面端单目深度估计与 3D 场景重建、开放词汇语义目标定位（Grounding）、VLM/VLA 推理规划与闭环纠错。

---

## 3. 具身智能与 VLA 分层架构

### 3.1 2026 年 VLA 演进趋势与本项目的落点

2026 年主流 VLA 呈现三类范式：单体式（`π0`）、双系统慢-快耦合式（NVIDIA `GR00T N1.7` / `GR00T 2`、10 Hz VLM + 120 Hz Action Expert）、分层编排式（Google `Gemini Robotics 1.5/2.5` ER Orchestrator + VLA Executor、`Qwen-VLA` 多本体通用策略）。

但对于 **Wanzer（131 根骨骼、虚构重型机甲、桌面/室内开放环境 AR）** 而言，直接拿现有在机械臂/人形机器人上预训练的端到端 VLA 输出关节角并不可行（本体不匹配且缺乏训练数据）。因此本项目采用 **“三层分层具身架构 + 可插拔 VLA 进化槽位”**（详见 [ADR-002](adr/002-hierarchical-vla-brain.md)）：

```text
[User Voice/Text] + [RGB-D Keyframe] + [3D Scene Graph] + [Wanzer Proprioception]
                                      |
                                      v
+------------------------------------------------------------------------------+
| Layer 2 (System 2, 0.5-2 Hz Async): Embodied VLM / VLA Planner               |
|  - Set-of-Mark (SoM) 视觉标记 + 3D 场景图联合推理                              |
|  - 任务拆解 -> 有序 SkillPlan (JSON) + 失败重规划                              |
|  - 可插拔后端: Local Qwen3-VL-8B | Cloud Gemini/GPT/Claude | VLA ActionSlot  |
+------------------------------------------------------------------------------+
                                      | SkillDirective (WebSocket)
                                      v
+------------------------------------------------------------------------------+
| Layer 1 (System 1, 60 Hz Deterministic): Skill & Motion Controller (Client)  |
|  - 路径规划: 2.5D/3D Heightfield A* + 动态避障 + 攀爬边缘图 (Ledge Graph)     |
|  - 动作合成: AnimGraph (_st/_lp/_ed) + 上下半身骨骼分层 + 距离匹配              |
|  - 程序化 IK: 双足贴地 IK + 攀爬抓缘 2-Bone IK + 躯干/武器瞄准 LookAt IK       |
|  - 物理仿真: Rapier3D / RealityKit Collision (全参数按机甲身高 H 归一化)       |
+------------------------------------------------------------------------------+
                                      | SkillFeedback / FailureReason
                                      v
                       回传 Layer 2 形成感知-规划-执行闭环
```

### 3.2 空间感知与 3D 场景图构建（Tier 1）

要让 Wanzer 真正“看懂真实场景并执行避障、攀爬、掩体、攻击”，仅靠 2D 框远远不够，必须构建 **3D 语义-几何场景图（`SceneGraph3D`）**：

1. **几何重建**：
   - **Desktop (Win/Mac)**：
     - 使用 **Depth Anything 3 (`DA3METRIC-LARGE` 或 `DA3-Streaming`)** 在 RTX 5080 上以 FP16/TensorRT 实时估计逐帧度量深度与相机位姿；
     - 首帧/标定阶段通过 RANSAC 拟合主支撑平面（桌面/地面）建立世界坐标系（`Y-up`，主平面 `y = 0`）；
     - 持续将深度点云反投影融合为轻量 **2.5D 多层高度场（Layered Heightfield / 2.5D Voxel Grid）**，自动提取：
       - **可通行区域（Walkable Surfaces）**；
       - **障碍物包围体（Obstacle Colliders）**，同步给客户端 Rapier3D；
       - **可攀爬边缘（Climbable Ledges）**：相邻高度差在 `[0.25 H, 1.2 H]` 且顶部存在宽度 ≥ `0.8 H` 平坦支撑面的边沿，自动生成带法线和抓握点的 `LedgeAnchor`。
   - **iOS**：直接读取 ARKit `ARPlaneAnchor` 与 LiDAR `ARMeshAnchor`，使用同一套几何分析器提取 Walkable / Obstacle / LedgeAnchor。
2. **开放词汇语义定位（Open-Vocabulary Grounding）**：
   - 接收用户指令（如“爬上那个白色的收纳盒，然后攻击旁边的绿色水杯”）；
   - 由 **Qwen3-VL / Grounded-SAM 2 / Gemini Robotics-ER** 对关键帧执行 2D Pointing / Bounding Box 定位，结合度量深度图与相机内参反投影为 3D 物体节点（`id`, `label`, `bbox3d`, `topSurfaceY`, `affordances: ["walkable", "climbable", "cover", "target"]`）；
   - 在反馈给规划器的图像上叠加 **Set-of-Mark（SoM）编号标注**（如 `[O1: 白色收纳盒]`, `[O2: 绿色水杯]`, `[W: Wanzer]`），显著降低 VLM 空间幻觉。

### 3.3 关键具身技能的实现策略（特别是攀爬、避障与攻击）

#### A. 避障与导航（`navigate_to`）
- 在 2.5D 多层高度场上运行 **3D 感知 A\*（支持跨层 Ledge 跳转边）**，生成路径点列；
- 局部运动层结合 Rapier `KinematicCharacterController` + 射线前方探测（检测动态障碍，如用户突然伸手或移动水杯）；
- 若前方突然被阻挡，立即触发减速/急停或 `wap_DMG_wall_F` 轻微碰撞反馈，向上层上报 `OBSTRUCTION_DETECTED` 触发局部重绕或重规划。

#### B. 攀爬与越障（`climb_ledge`）—— 填补原生无攀爬动画缺口
针对不同障碍高度（以当前 AR 缩放后的机甲身高 `H` 为单位）采用三级策略：

| 障碍高度区间 | 典型现实物体（桌面 `H≈23cm`） | 运动实现方案 |
|---|---|---|
| **低矮障碍** `≤ 0.25 H` | 手机、薄书、键盘边沿、笔 | Rapier `enableAutostep(0.25 * H)` + 双足贴地 2-Bone Leg IK（基于 `J_[LR]_upLeg → leg → foot`），步态自然抬脚迈上 |
| **中高障碍攀爬** `0.25 H ~ 1.2 H` | 厚书堆、纸巾盒、音箱、显示器底座 | **机甲特色「抓缘 + 短距助推翻越（Thruster-Boost Mantle）」**：<br>1. 走至边缘并对齐法线；<br>2. 触发蓄力与起跳（优先重定向 `wap004` 的 `wap_IDO_jump_st / jump_rise_st`，兜底 `wap_IDO_dash_st`）并点燃背部喷射粒子 VFX；<br>3. 攀附阶段启动 **双臂 2-Bone FABRIK/Analytical IK**，将 `J_L/R_wrist` 锁定在 `LedgeAnchor` 真实边缘两点，配合骨盆质心贝塞尔抬升曲线翻上平台；<br>4. 脚底触及顶部高度场时切换 `wap_IDO_landing` 播放着陆缓冲与震地特效 |
| **超高障碍** `> 1.2 H` | 显示器顶端、高书架 | Ledge Graph 搜索多级跳板路径（如 桌面 → 书本 → 音箱 → 顶层）；若无可行跳板，向用户明确反馈“高度超出攀爬极限，无法直接到达” |

#### C. 掩体与攻击（`take_cover` / `attack_target` / `defend`）
- **掩体（`take_cover`）**：根据目标/威胁方向计算真实障碍物背面的遮蔽位，移动到位后切入 `wap_CVR_move_L/R_st/lp/ed` 或半蹲 `wap_IDO_wait_sit_lp`，并可侧身探头射击；
- **多武器攻击（`attack_target`）**：利用已验证的 **61 根上身骨骼 / 70 根下身骨骼分层系统**，实现边走/边侧移边瞄准真实 3D 目标；上身躯干 `J_chest` / `J_neck` 通过增量瞄准 IK 对准目标 3D 坐标，按武器语义触发：
  - 机枪速射：`ATK_shot_comboatk_L/R`（直接 `set()` 重触发）
  - 肩炮蓄力：`ATK_shoulder_st → lp → atk → ed`
  - 电磁轨炮：`ATK_railgun_st → lp → atk → ed`
  - 近战突刺/打桩机/电击棒：`ATK_strike[_pile|_rod][_dash]_L/R`
  - 真实感弹着点：射线与真实场景深度网格求交，在真实物体表面法线处生成火花、弹痕贴花与冲击波环（**物理级 AR 交互沉浸感核心**）。

### 3.4 面向原生 VLA 与物理全身控制（WBC）的演进路线（Phase 5）

本架构并非止步于「VLM 调技能脚本」：
1. **自动数据飞轮**：Phase 2–3 运行期间，客户端与无头仿真器按统一格式记录每条成功任务的 `(rgb_seq, depth_seq, proprioception, instruction, skill_trace, root_vel_action_chunk)`；
2. **URDF / MJCF 导出与物理策略**：从 `LeftAlive-Remake/assets/wap002_rig.json` 导出精简 24-DoF 关节模型，在 MuJoCo / Isaac Lab 中以 110 段原生动画作为 AMP 风格运动先验，训练真正抗扰动、可物理攀爬复杂不规则地形的 RL Whole-Body Controller；
3. **VLA 微调接入**：将 `brain/planners/` 下的 `VLAProvider` 槽位替换为基于采集轨迹微调的 `Qwen-VLA` / `GR00T N1.7` / `π0.5` 连续动作策略，客户端协议保持零破坏升级。

---

## 4. AR 视觉融合与渲染管线

为了让 `wap002` 在真实摄像头画面中**像真的站在桌面上**而不是“贴在视频上的纸片”，渲染管线固定分为 5 个 Pass：

1. **Pass 1 — Live Camera Feed**：全屏背景绘制 undistorted 相机帧（支持离线视频帧替代）。
2. **Pass 2 — Real-World Depth Occlusion Pre-Pass**：
   - 将真实场景的度量深度图（iOS ARKit `smoothedSceneDepth` / Desktop DA3 深度图，经时间域 EMA 平滑 + 语义边缘羽化防闪烁）写入 GPU 深度缓冲区（ColorWrite=Off, DepthWrite=On）；
   - 当 Wanzer 走到真实水杯、显示器或用户的手后面时，自动被真实物体**精确遮挡**。
3. **Pass 3 — Invisible Shadow Catcher**：
   - 在重建的真实地面/桌面高度场上渲染透明 Shadow Catcher 材质，承接 Wanzer 脚底接触阴影与主光源方向投射阴影。
4. **Pass 4 — Wanzer PBR & Dynamic AR IBL**：
   - 保持 `AgX Tone Mapping (exposure ≈ 1.12)`；
   - 金属材质 IBL 优先从真实环境生成：iOS 使用 `AREnvironmentProbeAnchor`，桌面端从相机画面估算低频球谐/环境贴图并与默认 `RoomEnvironment` PMREM 混合，防止画面过暗或装甲过曝。
5. **Pass 5 — Depth-Aware VFX & Spatial HUD**：
   - 仅对高光/发光体（阈值 `> 1.1` 线性空间）施加 Bloom，避免整个真实画面起雾；
   - 可切换的开发者 AR 调试层：3D 高度场网格、可攀爬边缘高亮线、A\* 规划路径、SoM 物体 3D 包围盒、VLM 思维链与当前技能队列。

---

## 5. 本地与云端算力部署拓扑

针对当前研发机器（**Windows + NVIDIA RTX 5080 16GB VRAM**）与跨端目标（macOS / iOS）：

| 部署模式 | 运行位置 | 显存 / 算力配置 | 适用阶段与终端 |
|---|---|---|---|
| **单机全本地模式（研发主力）** | Windows PC (RTX 5080 16GB) | `DA3METRIC-LARGE` (FP16 ~1.5 GB) + `Qwen3-VL-8B-AWQ/FP8` (~6–8 GB) + 桌面客户端渲染 (~2 GB)，总显存占用 < 12 GB | M1–M3 Windows 开发与离线视频评测 |
| **局域网脑端模式（iOS 最佳体验）** | iOS 手机做 AR 客户端 ↔ 局域网 PC/Mac 跑 Brain Server | iOS 硬件提供 LiDAR 深度与 6DoF（省去 PC 端 DA3），PC 专注跑 VLM/VLA 推理，端到端局域网延迟 < 30 ms | M4 iOS 实机演示与测试 |
| **纯轻端 + 云端 API 模式** | macOS / iOS / 无独显 Windows ↔ Cloud VLM API | 客户端本地轻深度模型（CoreML/ONNX Small）或 ARKit，规划走 Gemini / OpenAI / Qwen 云端 API | 任意轻薄本 / 移动网络外场演示 |
