# ADR-001：跨平台（Windows / macOS / iOS）AR 客户端运行架构选型

- **状态**：已采纳（2026-12）
- **决策者**：WanzerAR 项目初始化架构设计

---

## 背景与约束

应用需要运行在 **Windows、macOS、iOS** 三个平台，核心呈现为「摄像头真实场景中的 AR 具身机甲」，要求支持空间定位、深度遮挡、物理碰撞、攀爬与攻击交互，并复用 `LeftAlive-Remake` 中已提取的 Wanzer 资产与代码积累。

调研确认的 2026 年硬性平台事实：
1. **iOS Safari 截至 2026 年底依然不支持 WebXR `immersive-ar`**；AR Quick Look 仅能展示静态 `.usdz`，无法运行自定义 AI 控制循环、实时通信与交互式技能状态机。
2. **iOS 原生 ARKit + RealityKit** 拥有最强的移动端空间能力：60 Hz 6DoF VIO、LiDAR 实时三维网格重建（`ARMeshAnchor`）、硬件级人物/物体深度遮挡与环境光探针（`AREnvironmentProbeAnchor`）。
3. **Windows / macOS** 没有内置 ARKit/LiDAR，必须依赖软件单目度量深度（如 Depth Anything 3）和桌面摄像头/连续互通相机。
4. 当前研发主机为 Windows + RTX 5080 + Node 24 + Python 3.13 + Blender 5.1，尚未安装 Unity；同时 `LeftAlive-Remake` 已沉淀大量经过实测的 **Three.js + TypeScript + Rapier3D** 代码（包括 `catalog.ts`、`anim-graph.ts`、`anim-layers.ts` 与 `AgX + PMREM` 渲染配置）。

---

## 备选方案对比

| 方案 | 优点 | 缺点 | 结论 |
|---|---|---|---|
| **方案 1：纯 Web（Three.js + WebXR）** | 代码量最小，开发极快 | iOS Safari 无 WebXR AR，iOS 端无法获得 6DoF 与 LiDAR 深度，违背多平台真 AR 目标 | ❌ 否决 |
| **方案 2：Unity 6 (URP + AR Foundation 6 + glTFast)** | 一套 C# 代码覆盖三端；原生接 ARKit；自带 AvatarMask 与 NavMesh | 需重装/维护 Unity 工程体系；无法直接复用 `LeftAlive-Remake` 的 TS 仿真/动画图；对 Python AI 生态迭代不如轻量 Web/Tauri 敏捷 | 🟡 保留为后续备选 |
| **方案 3：双平面解耦 + Win/Mac (Tauri + Three.js/Rapier) + iOS (Swift ARKit/RealityKit 薄端)** | M0–M3 在 Win/Mac 零引擎阻力极速落地并 100% 复用 `LeftAlive-Remake` 资产与核心逻辑；M4 iOS 端获得天花板级原生 ARKit + LiDAR 遮挡体验；AI 大脑、协议、评测基准三端 100% 共享 | 需在 M4 维护一份精简的 Swift 客户端薄壳（约 1,500–2,500 行，仅负责 AR 感知渲染与 8 个技能原语执行，不含 AI 逻辑）以及 Blender→USDZ 导出脚本 | ✅ **采纳** |

---

## 决策内容

采纳 **方案 3**：
1. 确立 **Client ↔ Brain 双平面解耦架构**，以 `schemas/protocol.schema.json` 作为唯一跨端契约；
2. 桌面端（Windows / macOS）采用 **Vite + TypeScript + Three.js + Rapier3D + Tauri v2**，将纯仿真/导航/技能状态机抽离至零渲染依赖的 `packages/sim-core`；
3. iOS 端在 M4 采用 **Swift + ARKit + RealityKit** 薄客户端，通过局域网 WebSocket（mDNS 发现）或云端直连同一个 Python Brain Server；
4. 所有受版权保护的 `.glb` / `.usdz` 资产通过本地清单挂载，不入仓库。

---

## 复审触发条件（Re-evaluation Triggers）

若在推进至 M3 结束准备启动 iOS 端时出现以下情况之一，则触发重新评估是否切换为 **Unity 6 (AR Foundation)**：
- 需要大量跨端完全一致的复杂自定义 Shader / 粒子破坏系统，维护两套客户端渲染器（Three.js + RealityKit）的成本显著高于引入 Unity；
- 目标平台扩展到 Android ARCore 与 Vision Pro / Quest XR 头显，需要单一渲染引擎统一覆盖 5+ 终端。
