# WanzerAR — UE 5.9 Embodied AI AR Runtime for Zenith HW2

基于 **Unreal Engine 5.9（单套 C++/Control Rig/Niagara 代码库覆盖 Windows · macOS · iOS）** 与 **Python 具身智能大脑服务（VLM / VLA）**，将 `LeftAlive-Remake` 中提取的 **Zenith HW2（`wap002`）** 骨骼网格、PBR 材质与 110 段原生动画部署到摄像头拍摄的真实三维场景中，使其能够感知真实空间并响应自然语言/语音指令，完成**导航避障、攀爬翻越、掩体隐蔽、多武器攻击与防御**等闭环交互。

- **首发目标机体**：**Zenith HW2（`wap002` / `playerOldWAP`）**——M0–M4 聚焦单一机体打透全链路，闭环成熟后再扩展至其他 Wanzer。
- **前端引擎**：本地源码版 **Unreal Engine 5.9.0**（`E:\GitHub\UEWorkspace\UnrealEngine`）。
- **目标平台**：**Windows · macOS · iOS**。

---

## 核心架构概览

```text
+-----------------------------------------------------------------------------+
|            Unreal Engine 5.9 Unified AR Client (Win / macOS / iOS)          |
|  -------------------------------------------------------------------------  |
|  [Platform AR & Sensor Abstraction]                                         |
|   - iOS:     AppleARKit (6DoF VIO + LiDAR Scene Mesh + Depth Occlusion)     |
|   - Win/Mac: WmfMedia/AvfMedia (Webcam / Video Replay)                      |
|              + UE NNE (NNERuntimeRDG / ORT / CoreML -> Depth Anything 3)    |
|  -------------------------------------------------------------------------  |
|  [60 FPS Real-Time Embodied Execution & Rendering]                          |
|   - GeometryScripting / UDynamicMeshComponent -> Chaos Physics + DynNavMesh |
|   - Control Rig (FBIK) + Motion Warping + AnimBP Upper/Lower Layering       |
|   - StateTree (8 Skill Primitives) + Niagara Depth-Aware VFX + ShadowCatcher|
+--------------------------------------+--------------------------------------+
                                       |
         Versioned Wire Protocol (UE WebSockets + Binary Keyframe Stream)
                   schemas/protocol.schema.json (RH Z-up, meters)
                                       |
+--------------------------------------v--------------------------------------+
|             Embodied AI Brain Server (Python, Local RTX 5080 / LAN / Cloud) |
|  +-----------------------------------------------------------------------+  |
|  | Tier 1: Semantic Grounding & 3D Scene Graph (2-10 Hz)                 |  |
|  |   Open-Vocab Detection/Pointing (Qwen3-VL / Grounded-SAM2)            |  |
|  |   + Depth Back-Projection -> 3D Objects + Affordances + LedgeAnchors  |  |
|  +-----------------------------------------------------------------------+  |
|  | Tier 2: System 2 Embodied Planner (0.5-2 Hz, Async)                   |  |
|  |   Local Qwen3-VL-8B (RTX 5080) / Cloud VLM / Pluggable VLA ActionSlot |  |
|  |   Set-of-Mark Spatial Reasoning -> SkillPlan + Failure Replanning     |  |
|  +-----------------------------------------------------------------------+  |
|  | Tier 3 (M5): Physics WBC & VLA Data Flywheel                          |  |
|  |   UE LearningAgents / MuJoCo / Isaac Lab + Wanzer VLA Fine-Tuning     |  |
|  +-----------------------------------------------------------------------+  |
+-----------------------------------------------------------------------------+
```

---

## 资产复用与版权边界

本仓库为 **Private**。原始游戏文件、Blender/FBX/PLY 中间导出、原始 ONNX/权重与本地清单（`assets/manifest.json`）不入库；已导入 UE 的 `.uasset`（`ue/Content/Wanzer/Imported/`、`ue/Content/AI/Models/`、`ue/Content/3DGS/Local/`）通过 **Git LFS** 提交，便于 macOS / iOS 打包机直接 `git pull`。克隆后请执行 `git lfs install` 与 `git lfs pull`。模型源资产通过本地清单挂载自 `E:\Games\LeftAlive\LeftAlive-Remake`（Blender 源文件优先，导出无损 FBX/USD 进入 UE 5.9，避免 Web 量化损失）：

| 机体名 | 资产 ID | 骨骼数 | 动画数 | 源工程 | 项目角色 |
|---|---|---:|---:|---|---|
| **Zenith HW2**（经典均衡泛用机） | `wap002` | 131 | 110 | `Wap02_animated.blend` | **唯一首发目标机体（M0–M4 核心聚焦）**，8 槽 PBR + 110/110 验证动画 |
| **Svarog**（Boss 机） | `wap004` | 138 | 77 | `Wap04.blend` | 仅在 M3 作为**跳跃/滞空动画重定向源**（`wap_IDO_jump_*` → Zenith） |
| **Volk**（新型实验机） | `wap001` | 126 | 110 | `Wap01.blend` | 远期扩展机体 |
| **Zhelanie P3**（重装火力机） | `wap003` | — | — | 待导出 | 远期扩展机体 |

---

## 文档导航

| 文档 | 内容 |
|---|---|
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | UE 5.9 三端 AR 架构、NNE+RDG 零拷贝深度遮挡、Control Rig 攀爬、分层 VLA/VLM 大脑设计 |
| [`docs/SPEC.md`](docs/SPEC.md) | UE 5.9 工程规范、坐标系转换契约（LH Z-up cm ↔ RH Z-up m）、`H` 尺度归一化、iOS Mobile 性能红线 |
| [`docs/PROTOCOL.md`](docs/PROTOCOL.md) | UE Client ↔ Python Brain 通信协议、3D Scene Graph 与 8 个核心技能原语契约 |
| [`docs/ROADMAP.md`](docs/ROADMAP.md) | M0 → M5 里程碑、G0 → G4（3DGS+VLA 专项）与可验证验收标准（DoD） |
| [`docs/IOS_TOUCH_INPUT.md`](docs/IOS_TOUCH_INPUT.md) | iOS 触屏键位映射：场景手势、屏幕按钮与桌面快捷键对照 |
| [`docs/3DGS_VLA_PIPELINE.md`](docs/3DGS_VLA_PIPELINE.md) | **视频 → 3DGS 重建 → UE 5.9 混合渲染 → Niagara 交互反馈 → VLA 控制与端到端训练**全链路 Review 与规划 |
| [`docs/VLA_CAMERA_AND_TRAINING_SURVEY.md`](docs/VLA_CAMERA_AND_TRAINING_SURVEY.md) | 主流 VLA/机器人（ALOHA、`π0/π0.5`、`GR00T N1/N1.5`、`SmolVLA`、`OpenVLA-OFT`）相机配置、多路 LeRobot 数据流与训练范式调研及 WanzerAR 选型 |
| [`docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md`](docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md) | Real2Sim 场景重建调研：3DGS 外观、网格物理与混合表示比较，及 WanzerAR G2 选型 |
| [`docs/adr/001-cross-platform-ar-runtime.md`](docs/adr/001-cross-platform-ar-runtime.md) | ADR-001：为什么选用本地 **UE 5.9** 作为 Win/Mac/iOS 统一前端引擎 |
| [`docs/adr/002-hierarchical-vla-brain.md`](docs/adr/002-hierarchical-vla-brain.md) | ADR-002：分层具身大脑架构（System 2 VLM/VLA + System 1 UE StateTree/ControlRig） |
| [`docs/adr/003-3dgs-interactive-world-vla-loop.md`](docs/adr/003-3dgs-interactive-world-vla-loop.md) | ADR-003：3DGS 静动分离 Niagara 交互模拟与 12 维连续 VLA Action Chunk 设计 |
| [`schemas/protocol.schema.json`](schemas/protocol.schema.json) | 协议消息 JSON Schema（UE C++ / Python 唯一契约源） |
| [`AGENTS.md`](AGENTS.md) | 开发者与 AI Coding Agent 项目红线与工程守则 |

---

## 仓库目录规划

```text
WanzerAR/
├── README.md
├── AGENTS.md                         # 项目红线与 UE 5.9 / Python 开发守则
├── docs/
│   ├── ARCHITECTURE.md               # 系统总架构与技术调研
│   ├── SPEC.md                       # 工程规范、坐标系与性能预算
│   ├── PROTOCOL.md                   # Client <-> Brain 通信与技能协议
│   ├── ROADMAP.md                    # M0-M5 迭代路线图
│   ├── IOS_TOUCH_INPUT.md            # iOS 触屏键位映射
│   └── adr/                          # 架构决策记录
├── schemas/
│   └── protocol.schema.json          # 跨语言消息契约 (Draft 2020-12)
├── assets/
│   └── manifest.example.json         # 本地资产与本地 UE 5.9 引擎路径配置模板
├── tools/                            # [M0+] Blender -> FBX/USD 导出脚本、资产校验与离线回放评测脚本
├── ue/                               # [M0+] Unreal Engine 5.9 工程 (WanzerAR.uproject)
│   ├── Config/                       #   Win/Mac/iOS 分平台配置（含 iOS Mobile Deferred Profile）
│   ├── Source/WanzerAR/              #   C++ 核心模块（AR/NNE 深度、CoordConvert、WS Client、Skill/IK）
│   └── Content/                      #   UE 资产（Imported / AI Models / 3DGS Local 的 .uasset 经 Git LFS 入库）
└── brain/                            # [M1+] Python 具身大脑服务（3D Grounding + VLM/VLA Planner + Eval）
```
