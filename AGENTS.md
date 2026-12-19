# AGENTS.md — WanzerAR 项目硬约束与开发守则

本文档记录所有开发者与 AI Agent 在本仓库工作时**必须遵守的红线**。其中资产与渲染相关的多条约束继承自 `LeftAlive-Remake` 的实测排坑结论，违反会直接导致画面损坏或架构腐化。

---

## 1. 资产与渲染红线（绝对不可违反）

0. **首发目标锁定 Zenith HW2（`wap002`）**：M0–M4 期间所有默认加载、IK 调参、USDZ 导出、武器挂点与评测基准均以 **Zenith HW2 (`wap002`)** 为唯一验收目标；不提前为多机体切换增加复杂度（仅在 M3 允许从 Svarog `wap004` 重定向跳跃动画片段给 Zenith）。
1. **禁止提交受版权保护的游戏资产**：不得将 `.glb`、`.blend`、`.usdz`、`.dds`、`.obj`、游戏解包文件或模型权重提交到 Git。模型通过本地 `assets/manifest.json` 挂载自 `LeftAlive-Remake`。
2. **禁止在 meshopt / 量化 GLB 上调用 `skeleton.pose()`**：`wap001/002/004.meshopt.glb` 使用 `KHR_mesh_quantization` + `EXT_meshopt_compression`，调用 `skeleton.pose()` 会导致所有顶点飞出屏幕（draw call 正常但画面全空）。恢复绑定姿势必须通过**手动快照并还原骨骼 TRS**。
3. **强制启用 IBL + AgX Tone Mapping**：Wanzer 装甲材质的 metallic 约为 `0.55`（来自 `_smal` 通道），缺少环境贴图（PMREM / ARKit Environment Probe）时，朝上的胸甲和肩甲会直接过曝成纯白。Web 端使用 `AgXToneMapping`（exposure ≈ `1.12`）+ PMREM；iOS RealityKit 端启用 `AREnvironmentProbeAnchor` 兜底自定义 IBL。
4. **SkinnedMesh 必须 `frustumCulled = false`**：量化空间的绑定姿势包围球半径异常（~14784），开启视锥剔除会导致动画过程中机甲随机消失。
5. **模型原生朝向与尺寸**：原生坐标系为 **Y-up、米制、面向 `+Z`、脚底位于 `y ≈ 0`**，`wap002` 原生高度约 `9.3 m`。在 AR 中缩放必须通过外层 `arScale` 节点实现，所有物理和导航参数以机甲身高倍数 `H` 定义，禁止硬编码米制魔法数字。

---

## 2. 架构与模块边界

1. **`packages/sim-core` 严禁依赖渲染引擎**：禁止 `import 'three'` 或任何浏览器 DOM / WebGL API，确保 60 Hz 物理仿真、技能状态机、导航避障可在纯 Node 无头环境下运行单元测试与回放评估。
2. **Protocol 是跨端唯一契约**：修改 Client ↔ Brain 的消息结构时，必须先更新 `schemas/protocol.schema.json` 与 `docs/PROTOCOL.md`，再同步生成/更新 TypeScript、Python、Swift 类型定义。
3. **严格区分频率域**：
   - 渲染与骨骼/IK 动画：`60 FPS`（真实帧时间 `rdt`）
   - 物理与技能状态机：`60 Hz` 固定步长（`FixedStep`）
   - 深度与 3D 场景感知：`10–30 Hz` 异步更新
   - VLM / VLA 高层规划：`0.5–2 Hz` 异步非阻塞，**绝对禁止在主渲染/物理线程中同步等待模型推理**。
4. **技能不可重入陷阱**：`AnimGraph` 的状态转移无法重入当前状态；连射、连续近战等动作必须通过显式 `set()` 触发，且上/下半身分层（61 根上身骨骼 vs 70 根下身骨骼）用于实现移动中瞄准与开火。

---

## 3. 代码与交付规范

- **语言规范**：
  - 源码注释、日志字段、标识符一律使用英文；
  - 注释解释 **why**（尤其是反直觉参数、坐标系约定和物理约束），不解释显而易见的语法；
  - 用户可见 UI 文案、文档（`docs/`）与沟通使用中文。
- **验证要求**：
  - 逻辑修改必须通过单元测试（Node `sim-core` 测试 / `pytest` 脑端测试）；
  - 渲染与 AR 管线改动必须提供**可复现验证证据**（离线录制视频回放测试、无头渲染检查或实机指标，确保 console/page error 为空且机甲确实位于视口内）。
- **文档同步**：任何架构变更须新增或更新 `docs/adr/`，并保持 `docs/ROADMAP.md` 与 `README.md` 目录树一致。
