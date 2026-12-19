# WanzerAR — Embodied AI AR Runtime for LEFT ALIVE Wanzers

将 `LeftAlive-Remake` 中提取的 **Wanzer（Wanderung Panzer）** 骨骼网格、PBR 材质与 110+ 原生动画序列，部署到摄像头拍摄的真实三维场景中，由 **分层具身智能（VLM / VLA + 物理与程序化运动控制）** 驱动，使其能够感知真实空间并响应自然语言/语音指令，完成**导航避障、台阶与障碍攀爬、寻找掩体、多武器攻击与防御**等闭环交互。

- **首发目标机体**：**Zenith HW2（`wap002` / `playerOldWAP`）**——前期所有渲染、IK、攀爬、武装特效、iOS USDZ 管线与具身评测均以 Zenith HW2 为唯一目标打磨到底，待闭环成熟后再扩展至其他 Wanzer。
- **目标运行平台**：**Windows · macOS · iOS**。

---

## 核心架构概览

```text
+-------------------------------------------------------------------------+
|                    Cross-Platform AR Clients (60 FPS)                   |
|  Windows / macOS: Tauri + WebGL2/WebGPU (Three.js + Rapier3D)           |
|  iOS:             Swift + ARKit (6DoF VIO + LiDAR Mesh + Occlusion)     |
|                   + RealityKit (PBR / USDZ / Environment Probe)         |
|  ---------------------------------------------------------------------  |
|  [Camera Feed] [Depth/Mesh] [60Hz Skill & AnimGraph + IK] [VFX / HUD]   |
+-----------------------------------+-------------------------------------+
                                    |
          Versioned Wire Protocol (WebSocket + Binary RGB-D Frames)
                   schemas/protocol.schema.json
                                    |
+-----------------------------------v-------------------------------------+
|                Embodied AI Brain Server (Python, Local/LAN/Cloud)       |
|  +-------------------------------------------------------------------+  |
|  | Tier 1: Spatial Perception (10-30 Hz)                             |  |
|  |   DA3 Metric Depth / ARKit Mesh -> 3D Scene Graph + Ledge Graph   |  |
|  |   Open-Vocab Grounding (Qwen3-VL / Grounded-SAM2 -> 3D Anchors)   |  |
|  +-------------------------------------------------------------------+  |
|  | Tier 2: System 2 Embodied Planner (0.5-2 Hz, Async)               |  |
|  |   Local Qwen3-VL-8B (RTX 5080) / Cloud VLM / Pluggable VLA Slot   |  |
|  |   Task Decomposition + Spatial Reasoning + Failure Replanning     |  |
|  +-------------------------------------------------------------------+  |
|  | Tier 3 (Phase 5): Sim-to-AR & VLA Training Pipeline               |  |
|  |   URDF/MJCF Export -> MuJoCo/Isaac Lab WBC & VLA Trajectory Finetune| |
|  +-------------------------------------------------------------------+  |
+-------------------------------------------------------------------------+
```

---

## 资产复用与版权边界

本项目**不存储**任何受版权保护的游戏原始文件或衍生 `.glb` / `.blend` / `.usdz` 资产。所有模型资产通过本地清单文件挂载自 [`LeftAlive-Remake`](../../Games/LeftAlive/LeftAlive-Remake)：

| 机体名 | 资产 ID | 骨骼数 | 动画数 | Meshopt GLB | 项目角色 |
|---|---|---:|---:|---:|---|
| **Zenith HW2**（经典均衡泛用机） | `wap002` | 131 | 110 | 8.6 MB | **唯一首发目标机体（M0–M4 核心聚焦）**，全 8 槽 PBR（`_a`/`_n`/`_smal`/`_e`）与 110/110 端到端验证动画 |
| **Volk**（新型实验机） | `wap001` | 126 | 110 | 8.5 MB | 远期扩展机体（Zenith 闭环完成后接入） |
| **Svarog**（Boss 机） | `wap004` | 138 | 77 | 6.2 MB | 仅作为**跳跃/滞空动画重定向源**（`wap_IDO_jump_*` → Zenith），远期扩展机体 |
| **Zhelanie P3**（重装火力机） | `wap003` | — | — | 未导出 | 远期扩展（需先在 `LeftAlive-Remake` 补齐 rig/anim 导出） |

快速挂载资产（规划阶段，待 M0 脚本落地）：

1. 复制 `assets/manifest.example.json` 为 `assets/manifest.json`（已 gitignore）。
2. 将 `sourceRoot` 指向本地 `LeftAlive-Remake/web/assets`（例如 `E:/Games/LeftAlive/LeftAlive-Remake/web/assets`）。

---

## 文档导航

| 文档 | 内容 |
|---|---|
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | 完整技术调研与系统架构（跨平台 AR、空间感知、分层 VLA/VLM、攀爬与运动合成、AR 渲染遮挡） |
| [`docs/SPEC.md`](docs/SPEC.md) | 工程规范、硬性约束（坐标系、`H` 尺度归一化、GLB/IBL 禁区、性能预算、测试要求） |
| [`docs/PROTOCOL.md`](docs/PROTOCOL.md) | Client ↔ Brain 通信协议、3D Scene Graph 结构与 Skill Primitives 契约 |
| [`docs/ROADMAP.md`](docs/ROADMAP.md) | 分阶段里程碑（M0 → M5）与可验证验收标准（DoD） |
| [`docs/adr/001-cross-platform-ar-runtime.md`](docs/adr/001-cross-platform-ar-runtime.md) | ADR-001：为什么采用「共享协议 + Win/Mac Web/Tauri + iOS ARKit/RealityKit」而非纯 WebXR 或先上 Unity |
| [`docs/adr/002-hierarchical-vla-brain.md`](docs/adr/002-hierarchical-vla-brain.md) | ADR-002：为什么采用「VLM 规划 + 60Hz 技能/IK 控制器 + 可插拔 VLA 槽位」 |
| [`schemas/protocol.schema.json`](schemas/protocol.schema.json) | 协议消息 JSON Schema（TS / Python / Swift 唯一契约源） |
| [`AGENTS.md`](AGENTS.md) | 面向开发者与 AI Coding Agent 的项目红线与踩坑手册 |

---

## 仓库目录规划

```text
WanzerAR/
├── README.md
├── AGENTS.md                         # 项目红线、硬约束与协作规范
├── docs/
│   ├── ARCHITECTURE.md               # 系统总架构与技术调研
│   ├── SPEC.md                       # 工程规范、尺度标准与验收基线
│   ├── PROTOCOL.md                   # Client <-> Brain 通信与技能协议
│   ├── ROADMAP.md                    # M0-M5 迭代路线图
│   └── adr/                          # 关键架构决策记录
├── schemas/
│   └── protocol.schema.json          # 跨语言消息契约 (Draft 2020-12)
├── assets/
│   └── manifest.example.json         # 本地资产挂载配置模板（不提交模型文件）
├── packages/                         # [M1+] 共享核心（protocol-types, sim-core, anim-core）
├── clients/                          # [M1+/M4+] 多端 AR 客户端
│   ├── desktop/                      #   Windows / macOS (Vite + Three.js + Rapier + Tauri)
│   └── ios/                          #   iOS (Swift + ARKit + RealityKit)
└── brain/                            # [M1+] Python 具身大脑服务（DA3 感知 + VLM/VLA 规划）
```
