# ADR-001：采用 Unreal Engine 5.9 作为跨平台（Windows / macOS / iOS）统一 AR 客户端引擎

- **状态**：已采纳（2026-12，取代早期 Web/Three.js 草案）
- **决策者**：WanzerAR 架构定型决策

---

## 背景与约束

应用需在 **Windows、macOS、iOS** 三端运行，以 **Zenith HW2（`wap002`）** 为首发核心机体，在摄像头真实场景中呈现高质感 PBR 机甲、真实物体深度遮挡、动态障碍避让、攀爬翻越、掩体与战斗特效，并由 VLM / VLA 具身大脑驱动。

明确放弃「必须复用 `LeftAlive-Remake` 的 Web/Three.js 代码框架」这一约束后，我们重新从**性能上限、渲染与特效品质、复杂攀爬 IK 能力、跨端统一代码库、以及本地已有基础设施**出发进行评估。

本地已验证基础设施：
- `E:\GitHub\UEWorkspace\UnrealEngine` 已具备编译完成的 **Unreal Engine 5.9.0 源码引擎**（`UnrealEditor.exe` 就绪，本机 `EngineAssociation: {D02CB842-4AB4-427E-A8C7-42A6EF8E5676}`）；
- 所需核心插件已核实全部存在：`AppleARKit`、`NNERuntimeORT`、`NNERuntimeCoreML`、`NNERuntimeRDG`、`ControlRig`、`MotionWarping`、`StateTree`、`GeometryScripting`、`LearningAgents`、`WmfMedia`、`AvfMedia`、`WebSockets`。

---

## 备选方案对比

| 方案 | 渲染/特效性能 | 攀爬 IK / 物理寻路 | 三端一致性 | iOS ARKit 体验 | 端侧 AI 深度零拷贝 | 结论 |
|---|---|---|---|---|---|---|
| **方案 A：Unreal Engine 5.9（单套 C++/ControlRig 客户端）+ Python Brain** | ⭐⭐⭐⭐⭐ 桌面 DX12/Metal + iOS Mobile Deferred + Niagara + DBuffer Decal | ⭐⭐⭐⭐⭐ **Control Rig (FBIK) + Motion Warping + Chaos + Dynamic Recast NavMesh** | ⭐⭐⭐⭐⭐ 一套代码覆盖 Win/Mac/iOS | ⭐⭐⭐⭐ 原生 `AppleARKit`（LiDAR Mesh + Depth Occlusion + Probe），需严控 Mobile 包体与内存 | ⭐⭐⭐⭐⭐ **NNE (`NNERuntimeRDG` / `ORT` / `CoreML`) 直接在 GPU 渲染图内跑 DA3 深度估计并零拷贝写遮挡 Buffer** | ✅ **采纳** |
| **方案 B：Unity 6 (URP + AR Foundation 6)** | ⭐⭐⭐⭐ 足够优秀 | ⭐⭐⭐⭐ Animation Rigging + NavMesh | ⭐⭐⭐⭐⭐ 一套 C# 覆盖三端 | ⭐⭐⭐⭐⭐ 包体小、功耗低、移动 AR 生态最成熟 | ⭐⭐⭐⭐ Sentis 支持 ONNX，但与 RDG/TRT 融合度逊于 UE | 🟡 未选（本机无 Unity 且追求更高渲染/IK 上限） |
| **方案 C：Three.js/Tauri + iOS Swift RealityKit 双端** | ⭐⭐⭐ 浏览器瓶颈且双端视觉难一致 | ⭐⭐⭐ 需手写 IK/寻路并双端重复维护 | ⭐⭐ 维护两套渲染器 | ⭐⭐⭐⭐ iOS 原生好，但桌面弱 | ⭐⭐⭐ 深度图经 WS 跨进程往返延迟高 | ❌ 否决 |

---

## 决策内容

1. **三端统一前端引擎**：选用本地源码版 **Unreal Engine 5.9.0**（工程位于 `ue/WanzerAR.uproject`），单套 C++ / AnimBP / Control Rig / StateTree / Niagara 代码库覆盖 **Windows、macOS、iOS**。
2. **保持 Client ↔ Brain 双平面解耦**：
   - **UE 5.9 客户端**负责 60 FPS 实时循环：相机采集、端侧实时深度（iOS `AppleARKit` / Win&Mac `UE NNE + RDG`）、动态碰撞网格（`UDynamicMeshComponent` + Chaos + Dynamic NavMesh）、Zenith 动画分层与 Control Rig FBIK 攀爬、StateTree 技能执行、Niagara 物理级 AR 特效；
   - **Python Brain Server（`brain/`）**负责 0.5–2 Hz 异步智能：开放词汇 3D Grounding、Qwen3-VL / 云端 VLM / 未来 VLA 规划与闭环重规划，经由 `schemas/protocol.schema.json` WebSocket 协议交互。
3. **无损资产导入**：直接从 `LeftAlive-Remake/blender/Wap02_animated.blend` 导出无损 **FBX / USD** 导入 UE 5.9，不再依赖 Web 量化 `.meshopt.glb`。

---

## 风险与硬性缓解措施

1. **iOS 性能、内存与包体风险**：
   - 从 M0 建工程第一天即锁定 iOS 平台配置为 **Mobile Deferred Renderer**（关闭 Lumen / Nanite / VSM），开启 Metal PSO 预缓存与贴图流送池硬上限，确保 iPhone 真机 60 FPS 且不触发 OOM。
2. **iOS ARKit 版本适配风险**：
   - 依托本地 **UE 5.9 源码版**（已包含 UE 5.6/5.7 期间修复的 SceneDepth Occlusion 断言与 iOS 26.x ARKit SLAM 内存冲突补丁），且可随时源码级修复苹果新 SDK 变动。
3. **macOS / iOS 打包依赖 Mac**：
   - Windows 端完成 90% 的功能/AI/离线视频回放研发，macOS 与 iOS 打包通过 Mac 主机（或 Remote Mac Build + Xcode + Metal Toolchain）按里程碑出包验证。
