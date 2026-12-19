# WanzerAR 研发路线图（ROADMAP）

每个里程碑均设定明确的**可验证交付物（Definition of Done, DoD）**，遵循「先跑通闭环、再提真实感、再扩平台、最后上物理/VLA 训练」的渐进节奏。

---

> **首发目标锁定**：M0–M4 全部聚焦单一机体 **Zenith HW2（`wap002`）** 打透 AR 渲染、感知、攀爬、战斗与多端体验；其他机体（Volk `wap001` / Zhelanie P3 `wap003` / Svarog `wap004`）待 Zenith 闭环成熟后再扩展。

---

## M0 — 仓库初始化与资产桥接（当前阶段）
- [x] 新建仓库 `E:\GitHub\WanzerAR`，沉淀架构文档、工程规范、协议 Schema 与 ADR
- [x] 明确首发目标机体为 **Zenith HW2（`wap002`）** 并记入全套文档与清单配置
- [ ] 建立 Monorepo 基础工程（`packages/protocol-types`、`packages/sim-core`、`packages/anim-core`、`clients/desktop`、`brain/`）
- [ ] 实现资产本地挂载与校验脚本（校验 `LeftAlive-Remake/web/assets/wap002.meshopt.glb` 存在、无损加载、零版权资产入库）
- [ ] 从 `LeftAlive-Remake` 移植并清理 `catalog.ts`、`anim-graph.ts`、`anim-layers.ts`、`physics.ts` 到共享包，针对 Zenith HW2（131 骨骼 / 110 动画）通过纯 Node 单元测试

**DoD**：`npm test` 与 `pytest` 全绿；`sim-core` 无 Three.js 依赖守卫通过；本地 `assets/manifest.json` 对 Zenith HW2（`wap002`）校验通过。

---

## M1 — 桌面 AR 沙盒与深度遮挡（Windows 首通，兼顾 macOS）
- [ ] **视频源抽象层**：支持实时摄像头（`getUserMedia`）与离线录制视频文件（`.mp4`）无缝切换
- [ ] **桌面端空间感知（`brain/perception`）**：接入 Depth Anything 3 (`DA3METRIC-LARGE`)，在 RTX 5080 上实现 ≥ 15 Hz 度量深度估计 + 首帧主平面（桌面/地面）RANSAC 标定 + 2.5D 高度场障碍物提取
- [ ] **AR 融合渲染管线**：实现 5-Pass 渲染（相机背景 + 实时深度遮挡 Pre-Pass + Shadow Catcher 阴影平面 + `AgX 1.12` & IBL 的 `wap002` + Debug 高度场网格）
- [ ] **`arScale` 实时缩放与手动指令沙盒**：点击真实画面任意点，Wanzer 沿 2.5D 高度场自动 A\* 避障行走，支持桌面/室内比例切换且零滑步

**DoD**：使用真实桌面摄像头或录制测试视频，Wanzer 稳固站在桌面，可被前方水杯/手部正确遮挡，点击远端目标能绕过障碍物走过去；无头烟雾测试 0 报错。

---

## M2 — 具身大脑与 VLM 闭环控制（Embodied AI MVP）
- [ ] **通信协议落地**：实现 `clients/desktop` ↔ `brain/` WebSocket 双向通信与 JSON Schema 严格校验
- [ ] **3D Scene Graph + Set-of-Mark（SoM）**：融合开放词汇检测/分割（Qwen3-VL / Grounded-SAM2）与度量深度，生成带 `affordances` 的 3D 物体节点与带编号标注的关键帧
- [ ] **System 2 Planner（可插拔后端）**：支持本地 RTX 5080 的 `Qwen3-VL-8B`（vLLM/Ollama/OpenAI 兼容接口）与云端 VLM API（Gemini / OpenAI）自由切换
- [ ] **语音/文本交互与闭环重规划**：输入自然语言指令（如“绕过杯子走到键盘旁边，然后朝那个玩偶开肩炮”），大脑拆解为 `SkillPlan` 下发执行；途中人工放手挡路时客户端回报 `PATH_BLOCKED` 并触发自动重规划

**DoD**：在 5 段固定录制评测视频（L2 Replay Benchmark）上，10 条标准指令的任务端到端成功率 ≥ 80%，VLM 推理期间客户端渲染保持稳定 60 FPS 不卡顿。

---

## M3 — 攀爬（Climb/Mantle）、掩体与沉浸式战斗交互
- [ ] **跨机甲动作重定向**：把 `wap004` 的原生跳跃链（`wap_IDO_jump_*`）按骨骼名重定向至 `wap001`/`wap002`
- [ ] **三级攀爬系统**：
  - `≤ 0.25 H`：Rapier Autostep + 双足贴地 2-Bone Leg IK
  - `0.25 H ~ 1.2 H`：LedgeAnchor 自动检测 + 双臂 2-Bone 抓缘 IK + 背部推进器跃升 + `IDO_landing` 着陆缓冲
  - `> 1.2 H`：Ledge Graph 多级跳板规划与超限智能拒答
- [ ] **掩体与 AR 物理感战斗 VFX**：`take_cover` 障碍物背面藏身探头；多武器攻击射线与真实深度表面法线求交，在真实物体表面触发火花/灼痕/冲击波特效；集成空间音效（WebAudio）
- [ ] **桌面端原生打包**：接入 Tauri v2，产出 Windows 与 macOS 原生桌面安装包

**DoD**：在真实桌面完成“爬上书堆/收纳盒 → 在物体后找掩体 → 用肩炮/轨炮攻击指定目标 → 跳下返回”连续复合指令演示。

---

## M4 — macOS 调优与 iOS 原生 ARKit/LiDAR 客户端
- [ ] **Blender → USDZ 自动化管线**：从 `LeftAlive-Remake/blender/*.blend` 导出材质保真（PBR `_smal`/`_e`）且带核心动画的 `.usdz`
- [ ] **iOS 客户端（`clients/ios`，Swift + ARKit + RealityKit）**：
  - 60 Hz 6DoF 追踪、LiDAR `ARMeshAnchor` 实时三维碰撞网格、硬件级人物/物体深度遮挡、`AREnvironmentProbeAnchor` 真实环境反射
  - 实现与桌面端一致的 8 个 `Skill Primitives` 与 `PROTOCOL.md` WebSocket 客户端
  - 支持 mDNS 自动发现局域网内的 PC/Mac Brain Server，也支持直连云端 Brain API
- [ ] **macOS 优化**：适配 Apple Silicon（Continuity Camera 无线调用 iPhone 摄像头 + MLX 本地 VLM 推理后端）

**DoD**：iPhone 真机在客厅/桌面运行，60 FPS 流畅渲染、真实物体与人手完美遮挡，语音指挥 Wanzer 绕过家具并攀爬矮箱/沙发边缘。

---

## M5 — 物理全身控制（WBC）与 Wanzer 专属 VLA 微调（进阶探索）
- [ ] **轨迹采集飞轮**：客户端与无头仿真器自动录制标准化具身轨迹数据集（RGB-D + 本体感知 + 自然语言指令 + 技能/动作轨迹）
- [ ] **URDF / MJCF 导出**：从 `wap002_rig.json` 生成 ~24 DoF 物理骨骼模型，接入 MuJoCo / Isaac Lab
- [ ] **AMP / RL 物理运动策略**：以 110 段原生动画作为先验，训练不规则地形物理行走与攀爬策略
- [ ] **VLA Action Expert 接入**：微调 `Qwen-VLA` / `GR00T N1.7` / `π0.5` 并接入 `brain/planners/` 的 `vla_action_chunk` 协议槽位

**DoD**：完成至少 1 组复杂非结构化桌面/室内地形下的连续动作策略闭环评测，与 M2/M3 的 VLM+Skill 基线在相同 Benchmark 上对比成功率与响应延迟。
