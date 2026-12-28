# ADR-003：3DGS 交互式世界模型与 12 维连续 VLA 动作空间设计

- **状态**：已采纳（2026-12，v1.1 增补决策 3）
- **决策者**：WanzerAR 架构 Review（UE 5.9 源码实证与主流 VLA 调研驱动）
- **关联文档**：[`docs/3DGS_VLA_PIPELINE.md`](../3DGS_VLA_PIPELINE.md)、[`docs/VLA_CAMERA_AND_TRAINING_SURVEY.md`](../VLA_CAMERA_AND_TRAINING_SURVEY.md)、[`docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md`](../REAL2SIM_3DGS_VS_MESH_SURVEY.md)、[`docs/adr/002-hierarchical-vla-brain.md`](002-hierarchical-vla-brain.md)

---

## 背景

在 M0–M3 打通实时摄像头 AR、110 段 Zenith 动画与 System 2 VLM 闭环后，项目需要规划面向 M5 的**高写实物理交互场景**与**端到端 VLA 训练数据飞轮**。

随着本地源码版 **UE 5.9.0** 原生内置 `GaussianSplat`（含 `GaussianSplatNiagara` 模块的 `Reader` / `Writer` DataInterface、`Splat Renderer` 及 `ES3.1+` 渲染管线），我们面临三个核心架构选择：
1. **3DGS 物理交互如何组织**（整场 Niagara 重写 vs 静动分离混合模拟）？
2. **端到端 VLA 输出什么动作空间**（直接预测 131 根骨骼关节角 vs 预测低维连续控制块交由 UE System 1 合成）？
3. **VLA 的视觉输入相机如何设计**（单一固定俯视主视口 vs 纯 Zenith 头部第一人称 vs 观察/策略解耦 + 双路相机与 View Dropout）？

---

## 决策 1：3DGS 场景交互采用“静态只读组件 + 动态物体 Chaos & Niagara Writer 混合模拟”

### 备选方案对比
| 方案 | 优点 | 缺点 | 结论 |
|---|---|---|---|
| **方案 1A：全场景单 Buffer 托管给 Niagara Splat Writer** | 无需在重建阶段拆分物体 | UE 5.9 源码中绑定 Writer UAV 会每帧触发全量 `AddBuildClustersPass`；对 500k–1M 点整场每帧重建在 iOS Mobile Deferred 上算力不可承受；缺少独立刚体碰撞边界 | ❌ 否决 |
| **方案 1B：静态背景用 `UGaussianSplatComponent`（只读）+ 可交互物体拆分后由 Chaos 刚体 + Niagara `Reader→Writer` 混合驱动** | 静态背景零每帧写入开销；动态物体仅 5k–30k splats，Niagara GPU 塑性压瘪/灼烧/爆裂与 Cluster 重建开销 `< 0.05 ms`；Chaos 保障真实击飞/滚落/连环碰撞；开启 `r.GaussianSplat.TileRendering=1` 保障跨 Proxy 精确遮挡 | 重建阶段需要多视角 Grounded-SAM2 物体分割与底面空洞补全 | ✅ **采纳** |

### 配套渲染约束（源自 UE 5.9 `BeforeDOF` 挂载机制）
- 代理碰撞网格设为 `bHiddenInGame=true + bCastHiddenShadow=true`（仅向 Zenith 投阴影，避免 BasePass 深度写入剔除 3DGS）；
- Zenith 向 3DGS 投阴影由 **`AfterDOF` Multiplicative ShadowCatcher** 完成；
- 启用 `r.GaussianSplat.Depth=2`（移动端自动回退为 `1`）与 `r.GaussianSplat.Velocity=1`，确保 Zenith、3DGS 与 `AfterDOF` Niagara 特效共享统一后处理；按 G1 源码实证约束，启用 `r.GaussianSplat.TileRendering=1` 时全 Proxy 设 `bInvertToneCurve=false` 并配合 PostProcess `+0.35 EV` 曝光校准（单静态只读场景可开 `bInvertToneCurve=true`），G4 实拍迁移时显式对齐该色域/Tonemap 偏移。

---

## 决策 2：端到端 VLA 采用“12 维 `H`-归一化连续 Action Chunk + UE System 1 动作合成”

### 备选方案对比
| 方案 | 优点 | 缺点 | 结论 |
|---|---|---|---|
| **方案 2A：像素 → 131 根骨骼关节角端到端 VLA** | 理论上完全绕开动画系统 | 维度极高（131 骨），需要百万级真机演示轨迹；极易丢失 Zenith 110 段原厂机甲质感、出现严重滑步与穿模；RTX 5080 16GB 难以完成训练闭环 | ❌ 否决（仅作为 M5+ 局部 WBC 探索） |
| **方案 2B：像素+指令+本体状态 → `10–20 Hz` 12 维连续 Action Chunk（移动速度、转向、Dash 权重、2D 瞄准、开火/武器、高层技能触发）→ UE 60 Hz AnimBP/ControlRig 合成** | 动作维度压缩一个数量级，500–2,000 条 3DGS 轨迹即可在 RTX 5080 上用 QLoRA/Flow-Matching 快速收敛；严格保留零滑步 Distance Matching、2D AimOffset 与物理安全边界；直接复用 `PROTOCOL.md` 预留的 `vla_action_chunk` 通道 | 动作表现受限于现有 110 段动画与 Control Rig 覆盖度（可通过 M3 攀爬与后续局部 IK 持续扩展） | ✅ **采纳** |

---

## 决策 3：观察相机与策略相机彻底解耦，采用“双路策略视角（`exo_ar` + `head_ego`）+ `image_mask` View Dropout”

### 备选方案对比
| 方案 | 优点 | 缺点 | 结论 |
|---|---|---|---|
| **方案 3A：直接截取当前固定俯视主视口作为 VLA 输入** | 实现最简单 | 单一机位必然过拟合；主视口 HUD 文字/调试线直接污染视觉特征；开发者无法自由移动视角观察场景 | ❌ 否决 |
| **方案 3B：仅在 Zenith 头部架设第一人称相机（纯 Ego）** | 画面与机甲局部动作天然对齐，样本效率高；与主视口天然解耦 | **无法 Zero-Shot 迁移到 G4 真实单目手机/桌面 AR**（实拍无整屋 3DGS 无法合成头部视角）；`tabletop` 贴地高度下易暴露 3DGS 低机位外推伪影；视野受限呈强 POMDP | ❌ 否决（不作唯一输入） |
| **方案 3C：主视口自由观察相机与离屏策略传感器解耦；策略采集双路 `exo_ar`（随机化外部第三人称）+ `head_ego`（Zenith 头部第一人称），配合 `image_mask` View Dropout** | 完美对齐 ALOHA / `π0` / `GR00T` / `SmolVLA` 工业主流范式；`exo_ar` 管全局绕障、`head_ego` 管精细瞄准；训练期对 `head_ego` 做 `30%–50%` Dropout，使同一权重在 3DGS 世界双路全开、在 G4 实拍单目 AR 自动退化为纯 `exo_ar` Zero-Shot；主视口支持自由飞行观察且零 HUD 污染 | UE 采数需多挂载 1~2 个轻量 `224×224` 离屏 `USceneCaptureComponent2D`，双路 Token 增加约 1 倍（在 Pixel Shuffle 64 tokens/帧下 RTX 5080 完全可控） | ✅ **采纳** |

---

## 后果与演进影响
1. **协议演进**：需在 G3 阶段先更新 `schemas/protocol.schema.json` 与 `docs/PROTOCOL.md`，正式落地 12 维 `vla_action_chunk`、`image_mask` 与动态物体形变状态字段 `propState`。
2. **Real-to-Sim-to-Real 数据闭环**：依托 UE 5.9 3DGS 世界的观察/策略解耦架构与自由视角随机化，通过“特权自动专家（Oracle）+ VLM 蒸馏 + 少量人工 DAgger”持续产出标准 **LeRobot v2+ 多路视频流（`observation.images.exo_ar` + `observation.images.head_ego` + Parquet）** 数据集，使本地 RTX 5080 具备先 `SmolVLA (450M)` 快速闭环、再 `GR00T-N1.5-3B / π0.5` 进阶微调与实拍迁移评测的完整能力。
3. **打包版运行时加载**：鉴于 `UGaussianSplat::SetData` 为 `WITH_EDITORONLY_DATA`，G0–G3 阶段优先在 Editor 模式验证全链路，G4 阶段按需通过 `GaussianSplat::RegisterExternalProxySource` 实现打包版运行时 `.ply` 加载。
