# WanzerAR 工程规范与硬性契约（SPEC — UE 5.9 版）

本文档定义 `WanzerAR` 仓库内 **UE 5.9 客户端（Win / macOS / iOS）** 与 **Python 具身大脑（`brain/`）** 必须遵守的坐标系、尺度归一化、资产导入、插件配置、性能预算与质量验证标准。

---

## 1. 首发目标锁定与坐标系规范

### 1.1 首发目标机体
- **M0–M4 唯一首发目标**：**Zenith HW2（`wap002` / `playerOldWAP`）**。
- 所有 SkeletalMesh、PhysicsAsset、Control Rig、AnimBP、Niagara 挂点与 L2 评测基准均以 Zenith HW2 为唯一验收对象。架构保留 `mechId` 扩展位供后续扩展。

### 1.2 坐标系与单位转换契约（硬红线）
UE 与机器人/AI 视觉生态坐标系存在天然差异，必须通过**单一集中转换层**消除隐患：

| 空间 | 手性 | 向上轴 | 单位 | 角色默认前向 |
|---|---|---|---|---|
| **UE 5.9 内部世界空间** | 左手系（LH） | **`+Z`** | **厘米（cm）** | **`+X`** |
| **Wire Protocol & Python Brain 空间** | 右手系（RH） | **`+Z`** | **米（m）** | **`+X`** |

- **唯一转换公式（封装于 `FWanzerCoordConvert`，禁止在业务代码中散写）**：
  - `UE (cm, LH Z-up) → Protocol/Brain (m, RH Z-up)`：
    - `P_brain = (X_ue * 0.01, -Y_ue * 0.01, Z_ue * 0.01)`
    - `Yaw_brain_rad = -FMath::DegreesToRadians(Yaw_ue_deg)`
  - `Protocol/Brain (m, RH Z-up) → UE (cm, LH Z-up)`：
    - `P_ue = (x_m * 100.0, -y_m * 100.0, z_m * 100.0)`
    - `Yaw_ue_deg = -FMath::RadiansToDegrees(Yaw_brain_rad)`
- **相机内参与深度约定**：上传给 Brain 的相机外参矩阵 `T_world_cam` 统一转换为 **Protocol RH Z-up 米制**（光轴方向明确遵循 OpenCV 相机系 `+Z forward, +X right, +Y down`），并附带内参 `[fx, fy, cx, cy]` 与图像宽高。

### 1.3 `ARScale` 与机甲身高单位 `H` 归一化
Zenith HW2 原生高度 `H_native = 930 cm (9.3 m)`。在 AR 场景中只允许通过根节点施加均匀缩放 `ARScale`（预设：`tabletop = 0.025`、`room = 0.13`、`outdoor = 1.0`，连续范围 `[0.015, 1.0]`）。

有效身高 `H = H_native * ARScale`。所有物理、导航、攀爬与战斗阈值**必须按 `H` 的倍数参数化**：

| 参数 | 规范公式 | 桌面比例 (`H≈23.2 cm`) | 室内比例 (`H≈121 cm`) |
|---|---|---:|---:|
| 胶囊半径 `CapsuleRadius` | `0.16 * H` | `3.7 cm` | `19.3 cm` |
| 胶囊半高 `CapsuleHalfHeight` | `0.34 * H` | `7.9 cm` | `41.1 cm` |
| 自动迈步上限 `MaxStepHeight` | `0.25 * H` | `5.8 cm` | `30.2 cm` |
| 单次攀爬区间 `ClimbHeightRange` | `[0.25 * H, 1.20 * H]` | `5.8 ~ 27.9 cm` | `30 ~ 145 cm` |
| 平台最小落脚直径 `MinLandingDia` | `0.65 * H` | `15.1 cm` | `78.6 cm` |
| NavMesh Agent Radius | `0.18 * H` | `4.2 cm` | `21.8 cm` |
| 步行基准速度 `WalkSpeed` | 实测步幅速度 × `ARScale`（Distance Matching 零滑步） | `~3.5 cm/s` | `~18.5 cm/s` |
| 冲刺基准速度 `DashSpeed` | `0.55 * H / s` | `12.8 cm/s` | `66.5 cm/s` |
| 近战有效距离 `MeleeRange` | `0.85 * H` | `19.7 cm` | `103 cm` |
| 远程标准射程 `RangedRange` | `[1.2 * H, 12.0 * H]` | `28 ~ 279 cm` | `1.45 ~ 14.5 m` |

---

## 2. UE 5.9 工程、插件与资产导入规范

### 2.1 引擎与核心插件基线
- **引擎路径**：`E:\GitHub\UEWorkspace\UnrealEngine`（UE 5.9.0 源码版，`EngineAssociation: {D02CB842-4AB4-427E-A8C7-42A6EF8E5676}`）。
- **核心启用插件清单**：
  - AR 与媒体：`AppleARKit`（iOS）、`WmfMedia`（Win64）、`AvfMedia`（Mac/iOS）
  - 端侧 AI 深度：`NNE`、`NNERuntimeORT`（CPU/DirectML）、`NNERuntimeRDG`（GPU 零拷贝）、`NNERuntimeCoreML`（Mac/iOS）
  - 动作与具身控制：`ControlRig`、`MotionWarping`、`StateTree`、`GameplayStateTree`、`IKRig`
  - 动态几何与导航：`GeometryScripting`（`UDynamicMeshComponent`）、`NavigationSystem`
  - 通信与特效：`WebSockets`（Runtime Module）、`Niagara`、`Json` / `JsonUtilities`
  - M5 预留：`LearningAgents`

### 2.2 Zenith 资产无损导入规范（版权隔离）
- **私有仓资产边界**：原始导出与中间文件（`assets/local/`、`.fbx`、`.ply`、`.onnx`、`assets/manifest.json`）不入库；已导入 UE 的 `.uasset`（`ue/Content/Wanzer/Imported/`、`ue/Content/AI/Models/`、`ue/Content/3DGS/Local/`）通过 Git LFS 提交，与 `.gitignore` / `AGENTS.md` 保持一致。
- **Blender → FBX/USD 导出规范**：
  1. 从 `LeftAlive-Remake/blender/Wap02_animated.blend` 通过 `tools/export_zenith_ue.py` 调用 Blender 5.1 后台导出；
  2. 导出前自动检查 `bpy.data.images` 不含 `0x0` 缺失贴图，并剔除 `BoneViz` / `skeleton_wire` / 临时灯光相机；
  3. 坐标系规范化：在 UE 中导入后满足 **Z-up、总高 `930 cm`、机甲正面朝向 `+X`、双足底贴合 `Z = 0`**；
  4. 贴图通道映射：`_a` → BaseColor（sRGB）、`_s` → Normal（注意 LEFT ALIVE 原生后缀 `_s` 为法线，已在 Blender 节点解包；以 Blender 烘焙/打包结果为准）、`_smal` → Roughness/Metallic（Linear）、`_e` → Emissive（sRGB）。
- **Svarog (`wap004`) 跳跃动画重定向（M3）**：仅导出 `wap_IDO_jump_*` 系列 clip，使用 UE `IKRig` + `IKRetargeter` 映射到 Zenith 骨架。

---

## 3. 代码边界与编码规范

### 3.1 UE C++（`ue/Source/WanzerAR/`）
模块清晰划分为 5 个子目录，避免蓝图意大利面条：
- `Core/`：`FWanzerCoordConvert`、`UWanzerScaleSubsystem`、`FWanzerProtocolTypes`（严格对应 `schemas/protocol.schema.json`）
- `AR/`：`IWanzerARProvider`、`UWanzerDesktopARProvider`（MediaPlayer + NNE DA3 + 2.5D Heightfield）、`UWanzerARKitProvider`（iOS ARKit Mesh/Depth/Probe）、`AWanzerSceneMeshActor`（`UDynamicMeshComponent` + LedgeAnchor 提取）
- `Network/`：`UWanzerBrainClientSubsystem`（UE `WebSockets` 断线重连、心跳、二进制关键帧上传、异步指令队列）
- `Skills/`：`UWanzerSkillController`、`StateTree` Tasks/Evaluators（8 个技能原语）、攀爬 `LedgeAnchor` 与 `MotionWarping` 目标注入
- `Mech/`：`AWanzerCharacter`、`UWanzerAnimInstance`（上下身分层权重、Distance Matching、Control Rig IK 参数输出）、武器与 Niagara VFX 触发器

**C++ 编码守则**：
- 遵循 Epic C++ Coding Standard；头文件保持最小依赖；
- 严禁在 `GameThread` 执行同步网络 IO、文件重解码或大张量 CPU 拷贝；
- 蓝图仅用于资产组装（AnimBP、Control Rig Graph、StateTree Asset、Niagara System、UMG HUD 布局），所有协议解析、坐标转换、空间几何算法与状态决策逻辑一律写 C++。

### 3.2 Python Brain（`brain/`）
- Python 3.12+（当前环境 3.13），全类型标注 + `pydantic v2`（字段严格对齐 `schemas/protocol.schema.json`），格式化与检查使用 `ruff`；
- 严格抽象三大后端接口：`PerceptionBackend`（桌面备用深度/点云）、`GroundingBackend`（Qwen3-VL / Grounded-SAM2）、`PlannerBackend`（LocalVLM / CloudVLM / VLAActionExpert / ScriptedMock）。

### 3.3 Git 提交规范
- Conventional Commits：`feat(scope): ...`、`fix(scope): ...`、`docs(scope): ...`、`refactor(scope): ...`、`test(scope): ...`、`chore(scope): ...`；
- 常用 `scope`：`ue-ar`、`ue-nne`、`ue-rig`、`ue-skill`、`ue-vfx`、`ue-net`、`brain`、`protocol`、`tools`、`ios`。

---

## 4. 性能与延迟预算（含 iOS 硬红线）

| 子系统 | 目标频率 | 耗时 / 资源预算 | 降级与保护策略 |
|---|---:|---:|---|
| **UE 主渲染（Win/Mac）** | `60 FPS` | `< 16.6 ms` | 动态缩放屏幕百分比或降低后处理分辨率 |
| **UE 主渲染（iOS Mobile）** | `60 FPS` | `< 16.6 ms`，包体 `< 250 MB`，贴图池 `< 400 MB` | **强制 Mobile Deferred，禁用 Lumen/Nanite/VSM**，启用 PSO 预缓存与精简 LOD |
| **桌面端 NNE 深度估计（RTX 5080）** | `20–30 Hz` | `< 20 ms`（RDG GPU 异步） | 降分辨率至 `518×392`，时间域 EMA 平滑防遮挡闪烁 |
| **DynamicMesh 碰撞与 NavMesh 重建** | `5–10 Hz` 增量 | `< 8 ms`（异步 TaskGraph） | 仅更新变化网格块（Dirty Tiles） |
| **Python Brain VLM 规划** | `0.5–2 Hz` 异步 | `< 1500 ms` | UE 端保持 60 FPS 安全姿态，超时 `3.0 s` 提示重连不卡主线程 |

---

## 5. 三层可复现验证规范（Eval-First）

1. **L1 自动化单元测试**：
   - UE Automation Tests：`FWanzerCoordConvert` 往返精度（误差 `< 1e-4`）、`H` 尺度公式、Protocol JSON 序列化/反序列化、`LedgeAnchor` 高度区间判定；
   - Python `pytest`：Schema 校验、2D→3D 反投影、VLM 异常 JSON 容错、SkillPlan 合法性校验。
2. **L2 离线视频回放评测（MediaPlayer Replay Benchmark）**：
   - 准备 5–10 段固定真实桌面/室内视频（`.mp4`），输入给 UE `WmfMedia` / `AvfMedia` 模拟摄像头；
   - 跑通标准指令集（避障、攀爬书堆/盒子、找掩体、肩炮/轨炮攻击），量化验收：**目标 3D 误差、遮挡边缘准确率、任务端到端成功率、平均帧率 ≥ 60 FPS**。
3. **L3 实机真机验证**：
   - Windows RTX 5080 实时摄像头 + 本地 Qwen3-VL 全本地闭环；
   - macOS Continuity Camera / 内置摄像头验证；
   - iOS 真机 ARKit + LiDAR Mesh + 人物/物体深度遮挡 + 局域网连接 PC Brain 验证。
