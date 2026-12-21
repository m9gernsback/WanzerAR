# WanzerAR 系统架构与技术方案（UE 5.9 + Embodied AI）

> 版本：v0.2（2026-12，定型为 **UE 5.9 + Zenith HW2 (`wap002`) + Python Brain**）  
> 目标：以 **Zenith HW2（`wap002`）** 为首发核心机体，基于本地 **Unreal Engine 5.9.0** 与分层具身智能（VLM / VLA），构建跨 **Windows · macOS · iOS** 的高性能 AR 具身机甲应用。

---

## 1. 首发目标机体与资产基线

### 1.1 首发范围锁定：Zenith HW2（`wap002`）

M0–M4 研发**唯一聚焦 Zenith HW2（游戏内部 ID：`wap002` / `playerOldWAP`）**：
- 所有 SkeletalMesh、PhysicsAsset、Control Rig (FBIK)、Motion Warping、武器挂点（`J_[LR]_wrist_weapon_800/801`、`J_[LR]_upArm_weapon_802/803`）、Niagara 推进器/弹道特效与 L2 离线视频评测基准均围绕 **Zenith HW2** 精调；
- 其他机型（`Volk / wap001`、`Zhelanie P3 / wap003`、`Svarog / wap004`）延后至 Zenith 闭环完成后扩展；仅在 M3 允许借用 **Svarog (`wap004`)** 的原生跳跃链（`wap_IDO_jump_*`）通过 UE **IK Retargeter** 重定向至 Zenith。

### 1.2 Zenith HW2 资产实测基线与无损导入路径

直接从 `E:\Games\LeftAlive\LeftAlive-Remake\blender\Wap02_animated.blend` 导出无损 **FBX / USD** 导入 UE 5.9（彻底避开 WebGL 量化 `.meshopt.glb` 的精度损失）：

- **几何与骨骼**：150,175 顶点 / 152,379 三角面，**131 根刚性蒙皮骨骼**（单顶点单主骨骼，极其适合 FBIK 与刚体物理），原生身高 **`930 cm (9.3 m)`**。
- **核心骨骼链**（导入 UE 时保持原骨骼名以便自动化绑定）：
  - 根与躯干：`root` → `J_pelvis_001` → `J_hip_400` / `J_chest_parts*` / `J_neck_001..004`
  - 双臂与武器挂点：`J_[LR]_shoulder_*` → `J_[LR]_upArm_*` → `J_[LR]_foreArm_*` → `J_[LR]_wrist_*` → `J_[LR]_wrist_weapon_800/801`、`J_[LR]_upArm_weapon_802/803`
  - 双腿与轮滑组件：`J_[LR]_upLeg_*` → `J_[LR]_leg_*` → `J_[LR]_foot_*` + `J_[LR]_tire_in/out_*`
- **8 槽 PBR 材质**：每槽包含 Albedo (`_a`)、Normal、ORM (`_smal`，metallic ≈ `0.55`)、Emissive (`_e`)，映射到 UE `M_Wanzer_Master` 主材质（兼容 Desktop 与 Mobile Deferred）。
- **110 段原生动画**：完备覆盖步行（`IDO_walk_*`）、原地步进/转向、助推滑步（`IDO_dash_*`）、着陆（`IDO_landing`）、掩体（`CVR_move_*`）、多武器射击与近战（`ATK_*`）、举盾（`DEF_hand_*`）、拾取（`BTN_pickup_*`）与受击（`DMG_*`）；均遵循 `_st → _lp → _ed / _atk` 三段语法。
- **原生动画缺口**：Zenith 原生无 `climb / mantle / jump` 动画，将在 UE 5.9 中通过 **Control Rig (FBIK) + Motion Warping + Svarog 跳跃重定向** 彻底补齐（见第 4.2 节）。

---

## 2. 跨平台 AR 架构（UE 5.9 单端统一 + 传感器抽象层）

### 2.1 三端传感器抽象接口（`IWanzerARProvider`）

UE 5.9 工程内部屏蔽平台差异，向上游统一输出 **相机背景纹理 + 6DoF 相机位姿 + 实时度量深度图 + 场景重建碰撞网格 + 环境光探针**：

| 能力 | **iOS（AppleARKit 原生）** | **Windows（RTX 5080）** | **macOS（Apple Silicon）** |
|---|---|---|---|
| **视频源** | `AppleARKit` 相机帧（60 Hz） | `WmfMedia` 摄像头 / 手机推流 / **离线 `.mp4` 回放** | `AvfMedia` 摄像头 / iPhone 连续互通相机 / **离线 `.mp4` 回放** |
| **6DoF 相机追踪** | 原生 ARKit VIO（60 Hz） | 固定机位主平面标定 + 可选视觉里程计 / DA3 位姿 | 同左 |
| **实时度量深度** | ARKit `SmoothedSceneDepth`（LiDAR） | **UE NNE (`NNERuntimeRDG` / `NNERuntimeORT` DirectML / TRT)** 进程内 GPU 跑 **Depth Anything 3**（零拷贝写入深度纹理） | **UE NNE (`NNERuntimeCoreML`)** Apple Neural Engine 跑轻量深度模型 |
| **3D 碰撞与寻路网格** | `EARSceneReconstruction::MeshWithClassification` → Chaos + Dynamic NavMesh | 深度图反投影 → **2.5D 多层高度场** → `UDynamicMeshComponent` → Chaos + Dynamic NavMesh | 同左 |
| **环境反射与光估** | `AREnvironmentProbeAnchor` 实时 IBL | 相机画面低频 Cubemap/SH 实时估算 + 默认 SkyLight 兜底 | 同左 |

### 2.2 双平面解耦：UE 5.9 客户端 ↔ Python Brain Server

- **UE 5.9 客户端（60 FPS 硬实时平面）**：
  - 拥有渲染、深度遮挡、动态碰撞网格、Dynamic Recast NavMesh、Control Rig FBIK、AnimBP 上下半身分层、Motion Warping、StateTree 技能执行器与 Niagara 特效；
  - 即使 Brain 短暂断连或高延迟，UE 端仍保持 60 FPS 流畅渲染、物理稳定与本地安全兜底。
- **Python Brain Server（`brain/`，0.5–2 Hz 异步智能平面）**：
  - 接收 UE 通过 `WebSockets` 发送的低频关键帧（RGB + 可选压缩深度 + 相机内外参）、本体状态与初步几何摘要；
  - 执行 **开放词汇语义定位（Open-Vocab Grounding）** 与 **System 2 VLM/VLA 任务规划**，下发结构化 `SkillPlan` 给 UE `StateTree` 执行；
  - 支持三种部署拓扑：
    1. **Windows 单机全本地（RTX 5080 16GB）**：UE 5.9 + NNE DA3 + 本地 `Qwen3-VL-8B (AWQ/FP8)` 同机运行（总显存预算 < 13 GB）；
    2. **局域网脑端（iOS 最佳体验）**：iPhone 跑 UE 5.9 原生 ARKit 客户端 ↔ 局域网 mDNS 自动连接 PC/Mac 上的 Python Brain；
    3. **轻端 + 云端 VLM API**：任意 MacBook / iPhone 外场直连 Gemini / OpenAI / Qwen 云端规划接口。

---

## 3. 具身智能与 VLA 分层架构

沿用经过 2026 年 `Gemini Robotics 1.5/2.5`、`GR00T 2`、`Qwen-VLA` 验证的 **三层分层架构 + 可插拔 VLA 进化槽位**（详见 [ADR-002](adr/002-hierarchical-vla-brain.md)）：

```text
[User Voice/Text + Screen Tap Ray] + [RGB-D Keyframe] + [SceneGraph3D] + [Zenith State]
                                          |
                                          v
+------------------------------------------------------------------------------------+
| Tier 2 (System 2, 0.5-2 Hz Async, Python Brain): VLM / VLA Orchestrator            |
|  - Open-Vocab Grounding (Qwen3-VL / Grounded-SAM2) + 2D->3D 反投影 + SoM 编号标注   |
|  - 任务拆解 -> SkillPlan (JSON) + 失败码闭环重规划                                   |
|  - Pluggable Backends: Local Qwen3-VL-8B | Cloud VLM API | Future VLA ActionSlot   |
+------------------------------------------------------------------------------------+
                                          | WebSocket (PROTOCOL.md, RH Z-up meters)
                                          v
+------------------------------------------------------------------------------------+
| Tier 1 (System 1, 60 Hz Deterministic, UE 5.9 C++): Skill & Motion Runtime         |
|  - FWanzerCoordConvert (RH Z-up m <-> UE LH Z-up cm)                               |
|  - UStateTreeComponent: 执行 8 个正交 Skill Primitives 并实时回报进度/失败码         |
|  - 导航与攀爬图: Dynamic Recast NavMesh + NavLinkProxy (自动生成可攀爬 Ledge 跳转)   |
|  - 动作合成: AnimBP (上下身分层 + 步幅速度匹配) + Control Rig (FBIK) + MotionWarping |
+------------------------------------------------------------------------------------+
```

---

## 4. UE 5.9 内 Zenith 关键具身技能实现

### 4.1 避障、动态导航与全量 Locomotion `ABP_Zenith_HW2`（`navigate_to` / `patrol` / `interact_pickup` / `stop`）
- 真实场景重建出的 `UDynamicMeshComponent` / ARKit Mesh 实时标记为 NavMesh 影响体，启用 **Runtime Dynamic Recast NavMesh**；
- 路径跟随结合 `UCharacterMovementComponent` 与动态卡死重规划（`0.45 s` 进度监测 + 自动重算）；
- **完整 Locomotion 状态机（40 段原生动画，M2 替换 M1 SingleNode 兜底）**：
  - **步行起停与后撤（10 段）**：前进 `walk_f0_R → walk_f1_L/R → walk_f2_L/R` 与锁定目标后撤 `walk_b0_L → walk_b1_L/R → walk_b2_L/R`，配合 **Stride Warping + Distance Matching** 按 `ARScale` 精确匹配步幅，确保桌面比例（23 cm）和室内比例（1.2 m）下严格零滑步；
  - **转向与四向微步（11 段）**：行进/原地转向（`walk_turn0/90/180_L/R`、`turn_around`）与四向微调步进（`step_F/B/L/R`，用于精准对位与贴齐攀爬边缘法线）；
  - **助推滑步与斜向 Dash 链（10 段）**：标准起止 `dash_st → dash_lp → dash_pre_ed / dash_ed`、左斜向起止 `dash_L_st / L_ed`、**按速度与朝向夹角驱动的左右斜向漂移 BlendSpace**（`dash_swing_L_lp / R_lp`）以及轮滑急停制动（`dash_roller[_L]_ed`）；
  - **待机、着陆与拾取入场（9 段）**：`wait_lp / wait_sit_lp`、`IDO_landing`、`IDO_ik_foot`、`BTN_pickup_L/R_st/ed`、`BTN_wap_in_ed`（AR 出场启动演出）。

### 4.2 攀爬与越障（`climb_ledge`）—— UE Control Rig + Motion Warping 方案
针对障碍物高度（以 Zenith 当前有效身高 `H = 930cm * ARScale` 归一化）实施三级策略：

| 高度区间 | 桌面比例 (`H≈23cm`) 实例 | UE 5.9 实现机制 |
|---|---|---|
| **低矮障碍** `≤ 0.25 H` | 手机、薄书、键盘边沿 | `MaxStepHeight = 0.25 * H` + **Control Rig Foot Placement IK**（结合 `wap_IDO_ik_foot` 基准与高度场射线检测，动态抬脚与脚踝贴合坡面） |
| **中高障碍攀爬** `0.25 H ~ 1.2 H` | 厚书堆、纸巾盒、音箱、收纳盒 | **机甲「抓缘 + 短距助推翻越（Thruster-Boost Mantle）」**：<br>1. 场景几何分析器在高度差 `[0.25H, 1.2H]` 且顶部平台宽度 ≥ `0.65H` 的边缘自动生成 `LedgeAnchor` 与动态 `NavLink`；<br>2. Zenith 走至边缘对齐法线，**Motion Warping** 将起跳/跃升根运动精准对齐到真实边缘与顶部落脚点（优先使用从 Svarog `wap004` 重定向的 `wap_IDO_jump_rise_*`，兜底 `wap_IDO_dash_st` + Niagara 背部喷射尾焰）；<br>3. 攀附阶段 **Control Rig Full-Body IK** 将 `J_L_wrist_304`、`J_R_wrist_204` 锁定在 `LedgeAnchor` 真实边缘两点，随骨盆质心平滑翻越；<br>4. 触顶切换 `wap_IDO_landing` 播放着陆缓冲与地面震尘粒子 |
| **超高障碍** `> 1.2 H` | 显示器顶端、高隔板 | Dynamic NavMesh + Ledge NavLink 自动搜索多级跳板（桌面 → 书本 → 音箱 → 顶层）；若仍不可达则返回 `LEDGE_TOO_HIGH`，由 VLM 向用户解释原因 |

### 4.3 掩体、战斗 AimOffset、AR 物理反馈与表面特效（`take_cover` / `attack_target` / `defend`，70 段原生动画）
- **上下身分层与原生 AimOffset**：在 Zenith `AnimBlueprint` 中使用 `Layered Blend Per Bone`（以 `J_chest` / `J_neck` / 双肩骨骼为界，严格划分上身 61 骨与下身 70 骨），并直接使用原生 `ATK_shot_hand_downup / rightleft`、`ATK_bothshot_atk_downup`、`ATK_railgun_downup` 构建 UE AimOffset，实现步行与斜向 Dash 过程中实时瞄准 3D 目标；
- **全武器与冲刺近战蒙太奇（37 段，含上述 4 段 AimOffset）**：映射 Zenith 原生单手速射（`ATK_shot_*`）、肩炮（`ATK_shoulder_*`）、双炮齐射（`ATK_bothshot_*`）、轨炮（`ATK_railgun_*`）及徒手/打桩机/电击棒的常规与冲刺近战（`ATK_strike[_pile|_rod][_dash|_hit]_L/R`、`ATK_tackle_ed`）；
- **掩体与防御（9 段）**：`CVR_move_L/R_st/lp/ed`（贴障碍背面左右滑移探头）与 `DEF_hand_st/lp/ed`（举盾）；
- **AR 现实物理受击与战损反馈（24 段）**：高速滑步遭遇人手/物体突发阻挡时触发 `DMG_wall_F/B`；配合 `DMG_knockback_small_F/B`、`DMG_S_head`、`DMG_tackle_F/B_*`、`DMG_EMP_*`、`DMG_break_*`、`DMG_defect_*` 与 `DMG_destroy_*` 构成完整的物理碰撞与战损演出层；
- **真实表面交互 VFX**：武器射线与真实场景 `UDynamicMeshComponent` / ARKit Mesh 求交，命中点直接生成 **Niagara 碰撞火花粒子（沿真实深度法线反弹）+ DBuffer 临时灼痕贴花 + 空间音效**。

---

## 5. UE 5.9 AR 渲染管线与跨端画质分级

为确保 Zenith 在摄像头画面中具备电影级融合感，同时保证 iPhone 稳定 60 FPS：

1. **5-Pass AR 合成管线**：
   - **Camera Background Pass**：全屏绘制摄像头纹理（iOS ARKit / Desktop MediaPlayer）；
   - **Real-World Depth Occlusion Pass**：通过 Custom Material / RDG Pass 将真实度量深度图（经时间域 EMA 防抖与边缘羽化）写入 SceneDepth，**让真实世界的水杯、人手、家具精确遮挡 Zenith**；
   - **Shadow Catcher Pass**：对重建的真实支撑平面赋予透明 Shadow Catcher 材质，承接 Zenith 软阴影与脚底 AO；
   - **Zenith PBR Pass**：Zenith 8 槽 PBR 装甲配合实时环境 SkyLight / Reflection Capture（iOS 接 `AREnvironmentProbeAnchor`）；
   - **VFX & Spatial Debug Pass**：Niagara 粒子 + Bloom（高阈值仅作用发光体与弹道）+ 可切换开发者叠加层（高度场线框、LedgeAnchor、NavMesh、SoM 3D 框、VLM 思维链 HUD）。
2. **双渲染配置（Day-1 强制隔离）**：
   - **Desktop Profile (Win DX12 / Mac Metal)**：支持高质量实时光影、Niagara GPU 碰撞粒子、高分辨率 NNE RDG 深度估计；
   - **iOS Mobile Profile (Metal)**：强制 **Mobile Deferred Renderer**、关闭 Lumen / Nanite / VSM、启用 Memory-Mapped Metal Shader Library + PSO 预缓存、贴图流送池硬上限管控。

---

## 6. M5 演进：UE LearningAgents / MuJoCo 物理 WBC 与 VLA 微调

- **自动数据飞轮**：M2–M3 起由 UE 客户端与 Brain 协同录制 `(RGB-D, Zenith Proprioception, Instruction, Skill/Action Trace)` 标准数据集；
- **物理全身控制（WBC）**：可基于 UE 5.9 内置 **`LearningAgents`** 插件（直接复用 Zenith Chaos 物理资产与 110 段动画做模仿学习/AMP）或导出 URDF/MJCF 到 MuJoCo/Isaac Lab 训练抗扰动攀爬与全地形运动策略；
- **专属 VLA 接入**：微调 `Qwen-VLA` / `GR00T` / `π0.5` 后接入协议预留的 `vla_action_chunk` 通道，无缝升级控制层。
