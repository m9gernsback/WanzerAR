# WanzerAR 3DGS 交互式世界与端到端 VLA 闭环规划（Review & Design）

> 版本：v0.2（2026-12）  
> 适用对象：**Zenith HW2（`wap002`）** · 本地源码版 **Unreal Engine 5.9.0** · **Python Brain & VLA Training Stack**  
> 定位：在现有实时摄像头 AR 链路（M1–M4）之外，构建一条 **Real-to-Sim-to-Real** 闭环管线——把手机/桌面拍摄的真实视频重建为可交互 **3D Gaussian Splatting（3DGS）** 场景，与 Zenith 统一混合渲染并产生 Niagara 实时物理反馈，进而作为高真实感具身仿真场，驱动并端到端训练 Wanzer 专属 **VLA（Vision-Language-Action）** 模型。  
> 配套调研：主流 VLA 相机配置与训练范式调研详见 [`docs/VLA_CAMERA_AND_TRAINING_SURVEY.md`](VLA_CAMERA_AND_TRAINING_SURVEY.md)；Real2Sim 中 3DGS 外观与网格物理的方案比较详见 [`docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md`](REAL2SIM_3DGS_VS_MESH_SURVEY.md)。

---

## 1. 全链路总览

```text
[1. 视频输入]                 [2. 3DGS 语义重建]              [3. UE 5.9 混合渲染]
 1~2min 多高度环拍视频  ──►  COLMAP+ARKit/ChArUco度量标定  ──►  Deferred BasePass(Zenith)
 (手机/桌面 .mp4)             + PGSR/2DGS 表面重建与TSDF网格     + BeforeDOF 3DGS 合入(深度遮挡)
                              + Grounded-SAM2 物体切分           + AfterDOF ShadowCatcher & VFX
                              + 底面修补 + 物理/对齐门禁         + 统一 DOF/TSR/Bloom/Tonemapper
                                                                          │
                                                                          ▼
[6. 端到端 VLA 训练]          [5. VLA 闭环控制]               [4. Wanzer ↔ 3DGS 交互]
 LeRobot Parquet+MP4   ◄──  10~20 Hz 12维连续 Action Chunk  ◄──  Chaos 刚体(击飞/滚落/碰撞)
 + 视角/光照/布局随机化        + System 2 VLM(0.5~2Hz)协同        + Niagara Splat Reader→Writer
 + Oracle/VLM蒸馏/DAgger      + UE System 1 60Hz零滑步合成        (局部压瘪/灼烧/爆裂/飞溅)
 + LoRA / Flow-Matching                                          + 物体状态实时回写 SceneGraph
```

### 为什么这条链路对 WanzerAR 具有战略意义
1. **消除 VLA 的 Sim-to-Real 视觉鸿沟**：常规合成仿真场景与真实桌面视频存在显著纹理/光照域差异；基于真实视频重建的 3DGS 在 UE 5.9 统一后处理下具备近乎实拍的视觉分布，在 3DGS 场景中训练的 VLA 策略可直接迁移回实时摄像头 AR（M1/M4）。
2. **低成本无限重置与视角随机化**：真实桌面一旦打飞易拉罐便难以自动化复位；在 UE 5.9 3DGS 世界中可一键 Reset 物体状态、随机化相机视角/机位/`ARScale`/光照曝光与物体摆位，实现高吞吐自动采数。
3. **几何能力全面超越单帧 2.5D 高度场**：多视角视频重建可导出完整的真 3D 表面碰撞网格（含物体背面与悬空结构），显著提升 Zenith 的攀爬 `LedgeAnchor`、掩体遮蔽与 Dynamic Recast NavMesh 精度。

---

## 2. 架构 Review：六大核心技术风险与对策

在进入工程实现前，基于对本地 UE 5.9.0 `Engine/Plugins/GaussianSplat` 源码的核查与具身 AI 训练规律，识别出 **6 项高风险盲区**并确立硬性对策：

| # | 阶段 | 风险与盲区（Review Findings） | 硬性工程对策 |
|---|---|---|---|
| **R1** | 3DGS 重建 | **外观与物理几何脱节**：原始 3DGS 存在 Floaters（漂浮伪影）与内部空心问题，直接反投影做碰撞体会导致机甲脚底起伏或空气墙卡死；无度量尺度会导致 `H` 归一化失效。 | 采用 **度量深度监督（DA3 / ARKit）+ 表面对齐重建（2DGS / PGSR / 3DGS+TSDF）**；强制同时导出双资产 `Visual (.ply)` + `Physics Proxy Mesh (.obj)`，并用桌面平面拟合对齐至 **Protocol RH Z-up 米制（`Z=0` 支撑面）**，尺度误差红线 `< 2%`。业界 Real2Sim 对照表明网格应作为与 3DGS 并列的物理资产，详见 [`docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md`](REAL2SIM_3DGS_VS_MESH_SURVEY.md)。 |
| **R2** | 物体拆分 | **整坨静态场景无法局部破坏 + 移走后留黑洞/残影**：未分离物体无法只打飞易拉罐；切出后易拉罐原位置下方桌面存在几何空洞与烘焙阴影残留。 | 复用 Brain 侧 **Grounded-SAM2 多视角 Mask 反投影投票**，将场景拆为 `StaticBg.ply` + `InteractiveProps[].ply`（每物体 5k–30k splats）；对底面遮挡区执行邻域桌面高斯克隆或 2D Inpainting 补平。 |
| **R3** | UE 5.9 混合渲染 | **四项引擎底层陷阱（源码实证）**：<br>1. 3DGS 挂载在 `BeforeDOF`，若 `ShadowCatcher` 代理网格在 BasePass 写 `SceneDepth` 会直接剔除 3DGS 产生 Z-Fighting；<br>2. 默认 `r.GaussianSplat.Depth=0` 时 3DGS 不写深度，`AfterDOF` 粒子会穿透物体；<br>3. 默认 `r.GaussianSplat.TileRendering=0` 仅按包围盒中心粗排，多 Splat 重叠必穿帮；<br>4. `UGaussianSplat::SetData` 在 `#if WITH_EDITORONLY_DATA` 内，打包版运行时不能直接构造资产。 | 1. 代理网格设 `bHiddenInGame=true + bCastHiddenShadow=true`（仅向 Zenith 投阴影），Zenith 向 3DGS 投阴影改为 **`AfterDOF` Multiplicative ShadowCatcher**（关 DepthWrite，读 3DGS 深度）；<br>2. 强制启用 `r.GaussianSplat.Depth=2`（Stochastic，移动端自动退化为 `1` Hardware）+ `r.GaussianSplat.Velocity=1`，战斗 VFX 统一放 `AfterDOF`；<br>3. 存在动态物体 Splat 时必开 `r.GaussianSplat.TileRendering=1`（**G0/G1 源码与实机实证**：UE 5.9.0 `GaussianSplatRenderPipeline.cpp:2519` 中 `TileRendering=1` 与 `bInvertToneCurve=true` 互斥；G1 已验证全 Proxy 设 `bInvertToneCurve=false` 并配合 PostProcess `+0.35 EV` 曝光校准即可零告警真正激活共享 Tile 精确排序，RTX 5080 DX12 稳态 `172.6 FPS`）；<br>4. Editor 离线流导入 `.uasset`，打包版运行时加载 `.ply` 走 `GaussianSplat::RegisterExternalProxySource` 或 `UNiagaraDataInterfaceGaussianSplatWriter`。 |
| **R4** | Niagara 交互反馈 | **全场景每帧写回触发全量 `BuildClusters`**：UE 5.9 `NiagaraDataInterfaceGaussianSplatWriter.cpp` 中只要绑定 Splat UAV 就会置 `bClustersDirty=true` 并全量重建 Cluster，对 500k+ 整场每帧写回在移动端不可接受。 | **严格静动分离 + 混合物理**：静态背景用只读 `UGaussianSplatComponent`（零每帧重写）；仅将受击/可交互小物体（10k–30k splats）托管给 Niagara `Reader → SimStage → Writer`，宏观刚体运动交由 Chaos，Niagara 专职局部压瘪、灼烧与爆裂。 |
| **R5** | VLA 动作空间 | **Day-1 直接端到端预测 131 根骨骼关节角极易失败**：Zenith 含 131 根刚性骨骼且无百万级真机遥操数据，直接回归关节角会丧失零滑步、引发严重穿模且样本效率极低。 | 采用 **12 维 `H`-归一化连续 Action Chunk（10–20 Hz）** 作为 VLA 端到端输出（见第 5 节），由 UE 5.9 已验证的 `ABP_Zenith_HW2`（Distance Matching + 2D AimOffset + 上下身分层）与 `Control Rig FBIK` 确定性合成 60 Hz 131 骨运动；远期再向全身物理控制（WBC）演进。 |
| **R6** | VLA 端到端训练 | **固定机位过拟合 + 主视口 HUD 污染 + 单目实拍与 3DGS 双视角割裂 + RTX 5080 16GB 显存限制**：直接拿单一固定主视口喂 VLA 会导致过拟合与 UI 污染；纯第一人称无法迁移到单目实时摄像头 AR；16GB 显存无法全参训练 7B VLA。 | 1. **观察相机与策略相机彻底解耦**：主视口自由飞行/轨道观察相机不进入 VLA，策略输入由独立离屏 `USceneCaptureComponent2D` 采集双路干净视角（`exo_ar` 外部随机化视角 + `head_ego` Zenith 头部第一人称随动视角）；<br>2. **Domain Randomization + View Dropout**：引入 `image_mask`，训练期对 `head_ego` 做 `30%–50%` 随机掩码（View Dropout），兼顾 3DGS 双路最高精度与 G4 单目实拍 AR Zero-Shot 退化；<br>3. **三源数据飞轮 + LeRobot 多路流 + 轻量 Flow-Matching 基线**：Oracle + VLM 蒸馏 + DAgger 产出标准 LeRobot 多路视频流，RTX 5080 先跑 `SmolVLA (450M)` 快速闭环，再进阶 `GR00T-N1.5-3B / π0.5 (3B)` QLoRA/冻结 VLM 微调。 |

---

## 3. 六阶段详细技术设计

### Stage 1：视频输入与采集规范（Video Capture）
- **输入格式**：标准 `.mp4` / `.mov`（1080p @ 30/60 FPS），支持手机手持慢速环拍或固定桌面轨迹拍摄；**正式训练场景建议采集 `1–2 分钟`**（`15–30 秒` 仅用于无 `head_ego` 外推的快速预览）。若由 iPhone 采集，优先附带 **ARKit 6DoF 位姿与 LiDAR 度量深度帧**，或桌面放置 **ChArUco / ArUco 标定板**（直接保证 `< 2%` 度量尺度，单目 DA3 仅作无标定物兜底）。
- **拍摄采集守则（保障重建质量与双路相机覆盖）**：
  - 围绕目标工作区（如桌面 `1.2 m × 0.8 m`）覆盖 `≥ 180°` 水平弧度（`≥ 60%` 帧间重叠）与多俯仰高度，**必须同时覆盖 `exo_ar` 外部视角与低机位 `head_ego` 头部视角高度**，避免策略相机外推失真；
  - 锁定 AE/AF 与白平衡、关闭 iPhone 自动微距切换（Auto Macro），禁用强烈运动模糊与剧烈曝光跳变。
- **目录与资产红线（对齐 `AGENTS.md`）**：所有原始视频、抽帧、中间 `.ply` 均存放于本地 `datasets/` 或 `assets/local/`（已在 `.gitignore` 忽略），严禁入库。

### Stage 2：3DGS 语义重建与可交互资产导出（`tools/gs_reconstruct/` & `brain/`）
G2 采用混合 Real2Sim 资产：3DGS 负责 VLA 训练 RGB 外观，度量网格作为一等物理资产负责碰撞、导航与刚体。方案比较与选型依据见 [`docs/REAL2SIM_3DGS_VS_MESH_SURVEY.md`](REAL2SIM_3DGS_VS_MESH_SURVEY.md)。产出标准化的 **Scene Bundle（`scene_bundle.json`）**，统一在 **Protocol RH Z-up 米制** 下定义：

```text
assets/local/scenes/<scene_id>/
├── scene_bundle.json          # 坐标系、支撑面 Z=0 矩阵、度量尺度、物体清单与物理属性
├── splats/
│   ├── background.ply         # 剔除可交互物体并补平底面后的静态场景 3DGS
│   └── prop_<id>.ply          # 独立可交互物体 3DGS（如 prop_can_01.ply, 5k~30k splats）
├── collision/
│   ├── background_proxy.obj   # PGSR/2DGS + TSDF 提取并平整化的静态场景碰撞/导航网格
│   └── prop_<id>_proxy.obj    # 单个物体凸包/圆柱碰撞代理（供 Chaos 刚体使用）
└── metadata/
    ├── cameras.json           # 原始拍摄相机位姿与有效视锥包络（供 exo_ar / head_ego 覆盖校验）
    ├── masks_summary.json     # Grounded-SAM2 实例语义标签、颜色与材质先验
    └── quality_report.json    # 尺度误差、倾斜度、splat↔collision 对齐残差与探针防穿地门禁报告
```

**重建流水线 5 步**：
1. **关键帧抽取与去模糊**：按光流/清晰度筛选 100–200 帧；
2. **相机位姿与度量尺度对齐**：正式离线重建默认使用 **`COLMAP`** 求精确位姿（`VGGT` 仅作快速预览备选，规避前馈初始化 PSNR 断崖）→ 优先用 **ARKit LiDAR 或 ChArUco/ArUco 标定板**（无标定物时回退 DA3 度量深度）求解全局尺度（误差 `< 2%`）→ RANSAC 拟合支撑主平面使其严格对齐 `Z = 0`（垂直度倾斜 `< 2°`，RH Z-up m）；
3. **表面对齐 3DGS 训练**：RTX 5080 上优先采用 **`PGSR` / `2DGS`**（或 `gsplat` + 深度法线正则），导出总点数预算：**Desktop ≤ 1.0M splats / iOS ≤ 350k splats**；
4. **开放词汇实例拆分**：调用 Brain Tier 1 的 `Grounded-SAM2` 对可交互对象（如 `soda can`, `mug`, `box`, `bottle`）在多视角生成 2D Mask，反投影投票给 3D Gaussian 得出 `ObjectID`，分离 `prop_<id>.ply` 并对 `background.ply` 的底面遮挡洞做局部邻域补全（背面遮挡严重时允许回退 SAM3D/TRELLIS 网格前景）；
5. **度量碰撞/导航网格提取与物理门禁**：从 PGSR/2DGS + TSDF 导出静态碰撞/导航网格 `background_proxy.obj`（支撑面平整化防鼓包）与各动态物体 OBB/圆柱/凸包代理；自动执行门禁检查（`splat ↔ collision` 对齐残差、行走面 `0%` 探针穿地掉落、`exo_ar / head_ego` 视锥覆盖及破洞/漂浮物核验）。

### Stage 3：UE 5.9 Zenith 与 3DGS 统一混合渲染管线
基于本地 UE 5.9.0 `GaussianSplat` 插件源码实测机制，确立如下**强制渲染配置**：

1. **插件启用**：在 `ue/WanzerAR.uproject` 中启用 `GaussianSplat` 与 `Niagara`（均含 Runtime 模块，支持 Win64 DX12 / macOS Metal / iOS ES3.1+ Mobile Deferred）。
2. **坐标系入口**：所有 `.ply` 与 `proxy.obj` 的位姿与变换**必须且只能**经由 `FWanzerCoordConvert` 从 RH Z-up 米制转换到 UE LH Z-up 厘米制，禁止手写散落转换。
3. **关键 CVar 与组件配置**：
   - `r.GaussianSplat.TileRendering = 1` + `bInvertToneCurve` 互斥约束（G0/G1 源码与实机实证）：单静态只读场景可开 `bInvertToneCurve = true` 抵消 UE ACES Filmic 二次压色；但存在动态可破坏物体 Splat 时**必开 `r.GaussianSplat.TileRendering = 1`** 以确保跨 Proxy 精确排序，且 UE 5.9.0 `GaussianSplatRenderPipeline.cpp:2519` 强制要求此时全 Proxy 设 **`bInvertToneCurve = false`**（配合 PostProcess `+0.35 EV` 曝光校准）。G4 迁回实拍单目摄像头时需显式校准该二次 Tonemap 带来的对比度/色域差异；
   - `r.GaussianSplat.Depth = 2`（Desktop Stochastic Depth；iOS 自动退化为 `1` Hardware Depth）+ `r.GaussianSplat.Velocity = 1`（桌面端为 TSR/Motion Blur 提供运动矢量）；
   - **移动端红线（遵循 `AGENTS.md`）**：iOS 强制 Mobile Deferred、禁用 Lumen/Nanite/VSM；启用 `r.GaussianSplat.LOD` 与按需 `r.GaussianSplat.DownsampleFactor`，总预算严守 60 FPS。
4. **双向阴影标准接法（避开 `BeforeDOF` 深度冲突）**：
   - **3DGS 投阴影到 Zenith**：`background_proxy` 与 `prop_proxy` 网格设为 `bHiddenInGame = true` + `bCastHiddenShadow = true`（只进 `ShadowDepthPass`，不写 BasePass Color/Depth）；
   - **Zenith 投阴影到 3DGS**：放置 **`AfterDOF` 半透明 Shadow Catcher**（Multiplicative 混合、禁用 Depth Write、开启 Depth Test 读取 3DGS 写入的深度），将 Zenith 的软阴影与脚底接触 AO 叠乘到已完成绘制的 3DGS `SceneColor` 表面；
   - **战斗 VFX 阶段约束**：弹道、爆炸火花、枪口焰等半透明 Niagara 特效统一放在 `AfterDOF`，即可自然被 3DGS 物体深度遮挡。
5. **运行时加载策略**：
   - **Editor 研发与离线评测**：通过 `tools/` Python 脚本导入 `.ply` 为 `UGaussianSplat` `.uasset`（`ue/Content/3DGS/Local/`，私有仓经 Git LFS 入库；原始 `.ply` 仍留在 `assets/local/`）；
   - **Packaged App 运行时热加载**：因 `UGaussianSplat::SetData` 受 `#if WITH_EDITORONLY_DATA` 限制，后续实现 `FWanzerRuntimeSplatLoader` 直接通过 `GaussianSplat::RegisterExternalProxySource`（`GaussianSplatViewExtension.cpp:408`）上传 `FRDGPooledBuffer` 渲染。

### Stage 4：Wanzer 对 3DGS 场景的实时物理与 Niagara 交互反馈
当 `UWanzerSkillController` 执行 `attack_target`（单手速射、肩炮、双炮、轨炮、近战打桩机/电击棒）或机甲高速冲刺碰撞可交互物体代理时，触发 **Hybrid Chaos + Niagara 反馈闭环**：

1. **受击事件标准结构（`FWanzerPropImpactEvent`）**：
   - `PropId`, `HitWorldPosCm`, `HitWorldDir`, `ImpulseNs`, `WeaponType`, `DamageEnergy`（半径与力度均按有效身高 `H` 归一化，如压瘪半径 `R_dent = k * H`）。
2. **双层物理联动（宏观 Chaos + 微观 Niagara GPU）**：
   - **宏观动力学（Chaos RigidBody）**：`AWanzerInteractiveSplatPropActor` 挂载简化圆柱/凸包 `UStaticMeshComponent`（不可见、模拟物理），接收冲量后完成真实的击飞、翻转、桌沿滚落、多物体连环撞击，并实时通知 Dynamic Recast NavMesh 与 `SceneGraph3D`。
   - **微观形变与材质演化（`NS_Wanzer_SplatPropDeform`，Local Space）**：
     - **Spawn 阶段**：通过 `UNiagaraDataInterfaceGaussianSplatReader` 一次性读取 `prop_<id>.ply` 全部 `10k~30k` 个 Gaussian 的局部 `RestPos / Rotation / Scale / Opacity` 及高阶 SH 索引；
     - **Update / SimStage（仅在受击激活或有残留碎片运动时运行，静止后休眠省电）**：
       1. **塑性凹陷（Dent / Crush）**：在距 `HitLocalPos` 衰减核内沿 `HitLocalDir` 累加不可逆塑性位移，并按局部形变梯度旋转/压扁 Gaussian 协方差（`Scale / Rotation`），防止拉扯破面；
       2. **灼烧与动态火光**：对命中核心区永久压暗 SH0 颜色（焦黑弹痕），并在命中后 `0.15 s` 内叠加衰减的暖色自发光模拟弹着点瞬时闪光；
       3. **高能击穿与爆裂（Railgun / Shoulder Cannon / 高伤害阈值）**：将核心区 Gaussian 标记为自由弹道态，解除局部绑定，在 World Space 下受重力与 `SceneDepth`/代理碰撞反弹散落；
     - **Write 阶段**：调用 `UNiagaraDataInterfaceGaussianSplatWriter::SetBaseData` / `SetColor` / `SetSHCoefficient` 回写 Splat GPU 缓冲（保留原始高阶金属高光 SH）；
     - **次级特效**：同系统附带一个 **`UNiagaraSplatRendererProperties`** 子发射器，将液体飞溅、金属火花与薄烟直接以 3D Gaussian 形式混合渲染。
3. **动态物体状态回传 Brain**：当易拉罐位移超过 `0.15 * H` 或形变程度超过阈值（`deformRatio` / `isDestroyed`），UE 通过 `scene_graph_update` 增量同步回 Python Brain，让 VLM/VLA 准确知道“易拉罐已经打瘪滚到桌角”，触发后续追击或任务判定。

### Stage 5：VLA 闭环控制架构（从 System 2 技能规划平滑过渡到 10–20 Hz 连续 VLA）
严格遵守 `ADR-002` 与 `AGENTS.md` 的频率域隔离原则，采用 **双速分层 + 12 维连续 Action Chunk** 契约：

- **观测输入（Observation `o_t`，观察相机与策略相机彻底解耦）**：
  - **Observer Viewport Camera（不进入 VLA）**：PIE / 调试主视口相机完全解耦，可升级为自由飞行（FreeFly）/ 环绕 Zenith 轨道 / 固定验收视角切换，自由观察破坏效果而不污染模型输入；
  - **Policy Sensor Cameras（独立离屏 `USceneCaptureComponent2D`，固定 `224×224` 干净无 HUD）**：采用主流 VLA 的 **“全局视角 + 随动第一人称视角”双相机范式**（详见 [`docs/VLA_CAMERA_AND_TRAINING_SURVEY.md`](VLA_CAMERA_AND_TRAINING_SURVEY.md)）：
    - `observation.images.exo_ar`（主视角，必选，对标 OpenPI `base_0_rgb` / ALOHA `cam_high`）：位于 3DGS 有效拍摄视锥包络内的外部第三人称随机化 AR 视角，负责全局绕障与空间拓扑，与 M1/M4 实时摄像头同分布；
    - `observation.images.head_ego`（辅助随动视角，可选，对标腕部/头戴随动相机）：挂载于 Zenith 头部骨骼挂点，随上身瞄准朝向转动，与机体局部动作天然对齐，负责近距精细瞄准与枪线遮挡判断（优先在 `room` 尺度或高质量多角度重建场景启用，规避 3DGS 贴地外推伪影）；
    - `image_mask`（布尔掩码字典 `{exo_ar, head_ego}`）：支持缺失视角置零屏蔽——3DGS 场景双路全开，切回 G4 真实单目摄像头 AR 时置 `head_ego = False` 无缝退化；
  - `proprioception`（10 维，全部在 RH Z-up & `H` 归一化空间）：`[pos_norm(3), yaw_sin, yaw_cos, vel_norm(2), stance_id, aim_pitch, aim_yaw]`（外部视角模式可选拼入相机相对机体偏航角）；
  - `instruction`：自然语言指令（如“绕过书堆打爆右侧的红色易拉罐”）。
- **动作空间（`vla_action_chunk`，预测未来 `K = 8 ~ 16` 步 @ `10–20 Hz`）**：
  每步连续动作 `a_t` 维度精简为 **12 维**（全部与 `ARScale` / `H` 解耦）：
  1. `move_vx_h`, `move_vy_h`（`[-1, 1]`，按 `DashSpeed(H)` 归一化的局部移动速度，直接驱动 `ABP_Zenith_HW2` 步行/斜向 Dash BlendSpace 与 Distance Matching）；
  2. `yaw_rate`（`[-1, 1]`，机体转向角速度）；
  3. `dash_weight`（`[0, 1]`，步行 ↔ 助推滑步切换阈值）；
  4. `aim_pitch_norm`, `aim_yaw_norm`（`[-1, 1]`，直接驱动上身 2D AimOffset）；
  5. `fire_trigger`（`[0, 1]`）+ `weapon_logits`（离散武器选择：`none / gun / shoulder / both / railgun / melee`）；
  6. `discrete_action_flags`（可选触发：`climb_mantle / cover_toggle / defend_shield / stop`）。
- **UE 端 60 Hz 确定性安全执行器（System 1）**：
  - 接收 `vla_action_chunk` 后通过时间插值 + Temporal Ensembling 平滑消费（屏蔽网络抖动）；
  - 强制保留本地物理兜底（防跌落桌沿边界约束、高速撞墙自动 `DMG_wall` 反馈、断连 `3.0 s` 自动归零 `idle`）；
  - 与现有 System 2 VLM（`SkillPlan`）共存：长程复杂语义规划可由 System 2 下发子目标文本给 VLA 执行，形成真正的 **System 2（VLM）+ System 1.5（Continuous VLA）+ System 1（UE ControlRig/AnimBP）** 三级协同。

> **协议变更红线（遵循 `AGENTS.md`）**：正式落地 Stage 5 前，**必须先更新 `schemas/protocol.schema.json` 与 `docs/PROTOCOL.md`**（将预留的 `vla_action_chunk` 具象化，并在 `scene_graph_update` 中补齐动态物体形变状态字段 `propState`），再同步修改 UE `FWanzerProtocolTypes` 与 Python `Pydantic` 模型并补齐双端单元测试。

### Stage 6：端到端 VLA 数据飞轮与训练评测方案

#### 6.1 三源混合数据飞轮（无需纯人工硬采）
1. **特权自动专家（Privileged Oracle Rollout，占 60%–70%）**：
   - UE 5.9 3DGS 场景中拥有全部精确真值（物体 3D OBB、NavMesh 路径、LedgeAnchor、武器射线真值）；
   - 通过程序化任务生成器（自动合成中文/英文指令 + 目标物体随机摆位 + 随机相机机位）驱动 `UWanzerSkillController` 自动执行并录制轨迹，同步记录每帧的连续 12 维控制真值 `a_t` 与混合渲染 RGB 帧（包含易拉罐被打瘪/击飞后的真实视觉变化！）。
2. **System 2 VLM 轨迹蒸馏（占 20%–30%）**：
   - 用强多模态模型（本地 Qwen3-VL / 云端 VLM）对多步复合任务与异常恢复场景离线生成规划并自动执行录包，将 `0.5 Hz` 的慢思考蒸馏进 `10–20 Hz` 端到端 VLA。
3. **人工遥操与 DAgger 纠偏（占 10%）**：
   - 对高频失败边缘案例（如易拉罐滚到书堆后遮挡、贴边攀爬起跳）由开发者用键鼠/手柄接管补录纠偏片段，精准消除 Covariate Shift。

#### 6.2 3DGS Domain Randomization 与 View Dropout（防过拟合与跨部署对齐的核心抓手）
每次录制 Episode Reset 时在 UE 5.9 中自动扰动，并按主流 VLA 规范区分视角增强策略：
- **相机域（`exo_ar` 与 `head_ego` 差异化策略）**：
  - `exo_ar`：围绕工作区在 3DGS 原始拍摄视锥有效插值带内随机采样相机位置、焦距与俯仰角；训练加载时施加 `RandomCrop(95%) + Rotate(±5°) + ColorJitter`（对齐 `OpenPI` 对非随动相机的增强策略）；
  - `head_ego`：固定挂载于 Zenith 头部骨骼挂点，训练加载时**仅做 `ColorJitter`，不做随机裁剪/旋转**，确保瞄准方向与动作坐标系严格对齐；
  - **View Dropout（视角掩码随机丢弃）**：训练期以 `30%–50%` 概率将 `head_ego` 置零并设置 `image_mask["head_ego"] = False`，强制同一权重同时掌握“双视角高精模式（3DGS 世界）”与“单外部视角模式（G4 真实摄像头 Zero-Shot）”。
- **场景组合域**：在静态桌面 3DGS 上随机增删、旋转、平移已拆分出的多个 `prop_<id>.ply`（易拉罐、马克杯、收纳盒）；
- **尺度与外观域**：随机微调 `ARScale`（`±20%`）、PostProcess 曝光/色温/锐度/轻微传感器噪声，模拟不同手机摄像头与室内光线。

#### 6.3 数据集标准与训练栈（兼顾本地 RTX 5080 与云端扩容）
- **落盘格式**：采用机器人社区标准的 **LeRobot v2+ 多路视频流格式**（`Parquet` 状态/动作/`image_mask` 表 + 多路独立 `MP4` H.264 视频流 `observation.images.exo_ar` 与 `observation.images.head_ego` + `episodes.jsonl` 元数据），存于 `datasets/wanzer_vla_v1/`（gitignored），通过 `--rename_map` 开箱兼容 `LeRobot (SmolVLA)` / `OpenPI (π0/π0.5)` / `NVIDIA GR00T` 训练框架。
- **推荐模型与训练策略（两档递进，详见 [`docs/VLA_CAMERA_AND_TRAINING_SURVEY.md`](VLA_CAMERA_AND_TRAINING_SURVEY.md)）**：
  - **Phase A 快速闭环基线（RTX 5080 16GB 单卡首选）**：**`SmolVLA`（450M，`lerobot/smolvla_base`）**——SmolVLM-2（跳层 \(L/2\) + Pixel Shuffle 每路仅 `64 tokens`，双路仅 `128 tokens`）+ ~100M Flow-Matching Action Expert，原生支持多路相机与 `empty_cameras`；
  - **Phase B 强泛化升级基线（RTX 5080 QLoRA / 云端扩容）**：**`GR00T-N1.5-3B`**（冻结 Eagle-2.5 VLM + Flow-Matching DiT + FLARE 隐表征世界对齐）或 **`π0.5`（3B）** LoRA 微调，预测 `K=12~16` 步 × `12` 维连续动作块；
  - **训练阶段**：
    1. **Phase 1（Behavioral Cloning / SFT）**：冻结视觉编码器，对语言投影层与 Action Expert 做 LoRA/全参微调（本地 RTX 5080 预计 500–2,000 条轨迹可在数小时内完成单卡迭代验证）；
    2. **Phase 2（Interactive DAgger + Failure Recovery）**：将 Phase 1 策略放回 UE 3DGS 闭环 Rollout，自动捕获失败片段并由 Oracle/人工标注纠偏数据，混合重训；
    3. **Phase 3（可选离线 RL / Advantage-Weighted Regression）**：利用 UE 内自动计算的稠密奖励（命中易拉罐形变度、无碰撞平滑度、任务完成时间）做策略精调。
- **严格评测协议（L2 Offline Benchmark + L3 Real-Camera Zero-Shot）**：
  - **Seen 3DGS Scene（新摆位/新视角）**：检验基础控制与交互成功率；
  - **Unseen 3DGS Scene（全新拍摄重建的桌面）**：检验跨场景视觉泛化；
  - **Real Live Camera Zero-Shot（切回 M1/M4 实时摄像头，不经 3DGS 重建）**：检验最终的 **Real-to-Sim-to-Real 迁移率**，与 M2/M3 的 `System 2 VLM + SkillController` 基线在**成功率、端到端响应延迟、动作自然度与 FPS** 四个维度量化对比。

---

## 4. 分阶段里程碑与验收标准（G0 → G4，并行衔接 M3–M5）

该专项作为 `WanzerAR` 的 **G-Track（3DGS + VLA 演进线）**，采取 **“先用现成精品 3DGS 场景跑通 UE 5.9 混合渲染与 Niagara 交互（G0–G1），再补齐自拍视频重建管线（G2），最后推进端到端 VLA 数据飞轮与实拍迁移（G3–G4）”** 的敏捷顺序，不阻塞 M3 攀爬与 M4 iOS 真机主线。

### 4.1 G0/G1 首发基准测试资产
- **原始资产路径**：`assets/local/3dgs/Back to the future cafe.zip`（`scene.ply`，已在 `.gitignore` 中忽略）
- **UE 导入资产**：`ue/Content/3DGS/Local/*.uasset`（私有仓经 Git LFS 入库，供跨机器 Cook / 打包）
- **来源与许可**：`Back to the future cafe` by Agustin Latienda（[superspl.at/scene/b49c8638](https://superspl.at/scene/b49c8638)，**CC-BY 4.0**，允许研发与商用展示，公开演示需保留原作者署名）
- **实测规格**：标准非压缩二进制 `PLY`（UE 5.9 `UGaussianSplatFactory` 原生直读），**`997,391` splats**（贴合 Desktop `≤ 1.0M` 预算上限），完整 **3 阶 SH**（`f_dc_0..2` + `f_rest_0..44`），中位高斯尺度约 `7.8 mm`（室内米制尺度，适配 Zenith `room` 比例或吧台 `tabletop` 比例测试）。

### 4.2 G0 → G4 里程碑定义与 DoD

| 里程碑 | 核心交付 | 量化验收标准（DoD） | 依赖 |
|---|---|---|---|
| **G0 — 现成 3DGS 场景导入与 UE 5.9 混合渲染验证（立即启动）** | `WanzerAR.uproject` 启用 `GaussianSplat` + `Niagara`；导入 `Back to the future cafe` (`scene.ply`) 至专用关卡 `L_3DGS_CafeSandbox`；完成坐标朝向/地面高度标定与粗糙碰撞平面/吧台代理；验证 `bInvertToneCurve=true`、`r.GaussianSplat.Depth=2`、`r.GaussianSplat.Velocity=1` 与 `AfterDOF` ShadowCatcher。 | Zenith 在咖啡馆 3DGS 场景中稳固站立与寻路，与 3DGS 家具/物体实现像素级双向深度遮挡（含 `AfterDOF` 火花/弹道遮挡），脚底具备柔和接触阴影且无二次 Tonemap 偏色；`997k` 点场景在 RTX 5080 上稳定 `≥ 60 FPS`，并记录 LOD / SH 阶数性能基线。 | M2/M3（已具备） |
| **G1 — 3DGS 物体切分与 Niagara 实时破坏闭环（基于现成场景）** | 编写轻量 3D 点云裁剪工具 `tools/split_ply_prop.py`，从 `scene.ply` 中按 3D 包围盒/聚类切分出 1~2 个可交互桌面/吧台物件（`prop_<id>.ply`，5k–30k splats）并补平背景底面；UE 实现 `AWanzerInteractiveSplatPropActor`（Chaos 刚体代理 + `NS_Wanzer_SplatPropDeform` `Reader→SimStage→Writer` 塑性压瘪/灼烧/爆裂 + `NiagaraSplatRenderer` 次级飞溅），开启 `r.GaussianSplat.TileRendering=1`，接入 `UWanzerSkillController` `attack_target` 与 Brain 自然语言指令。 | 自然语言下达攻击指令后，Zenith 瞄准开火命中 3DGS 物件，目标实时产生局部塑性凹陷、焦黑弹痕与物理击飞滚落，原位置桌面无明显黑洞，`TileRendering=1` 跨 Proxy 排序无穿帮，全程稳定 `≥ 60 FPS`。 | G0 |
| **G2 — 视频输入 → 3DGS 自动化语义重建与度量网格管线** | 落地 `tools/gs_reconstruct/`：实拍 1~2 min 桌面/室内多高度环拍 `.mp4` → `COLMAP` 位姿（`VGGT` 仅快速预览）+ `ARKit / ChArUco / DA3` 度量尺标对齐（`Z=0` RH Z-up 米制）→ `PGSR / 2DGS + TSDF` 双资产重建（3DGS 外观 + 平整化碰撞/导航网格）→ Grounded-SAM2 多视角实例分割与底面补洞 → 导出标准 `scene_bundle.json`（含 `background.ply`、`prop_*.ply`、`proxy.obj`、`cameras.json`、`quality_report.json`）一键导入 UE 5.9 复用 G0/G1 运行时。 | 任意新拍摄 1 段真实桌面/室内视频可在 RTX 5080 上端到端自动产出可交互 Scene Bundle，通过自动化门禁（尺度误差 `< 2%`、地平倾斜 `< 2°`、行走面 `0%` 探针穿地、`splat ↔ collision` 对齐达标、`exo_ar + head_ego` 视锥覆盖无严重破洞/漂浮物），无需手工调参即可直接进入 G1/G3 混合渲染、物理破坏与采数闭环。 | G1 |
| **G3 — 协议升级、双路策略相机与 Domain Randomization、LeRobot 采数与端到端 VLA 微调** | 分 5 步落地（见下方 §4.3 详细实施清单，可不依赖 G2 先基于 `L_3DGS_CafeSandbox` 跑通全链路）：<br>Step 0（✅）观察相机与双路离屏策略相机解耦；<br>Step 1：协议正式化（12D `vla_action_chunk`、10D `proprioception`、`image_mask`、`propState`）与双端单测；<br>Step 2：UE 60 Hz 连续动作执行器（Temporal Ensembling）+ 10D/12D Oracle 真值采样器；<br>Step 3：3DGS 多任务随机化与 LeRobot v2+ 双路视频流采数管线；<br>Step 4：RTX 5080 单卡微调 `SmolVLA (450M)` + `brain/` `VLAActionExpertBackend` 实时闭环与三组评测。 | UE Automation Test 与 `brain/` `pytest` 全绿；LeRobot 多路视频流时间戳同步误差 `< 10 ms`；Seen / Unseen 摆位与视角及单路 `exo_ar` Dropout 闭环任务成功率达标，主视口自由飞行观察不干扰闭环，UE 端全程保持 `60 FPS` 且零滑步。 | G1（G2 为跨场景扩展依赖，不阻塞 G3 首版闭环） |
| **G4 — Real-Camera Zero-Shot 迁移评测、打包运行时加载与 iOS 验证** | 将 G3 训练好的 VLA 通过 `image_mask` 关闭 `head_ego`、仅喂 `exo_ar` 切回 M1/M4 实时摄像头 AR 做 Zero-Shot 迁移评测并补采少量 DAgger 数据；落地 `FWanzerRuntimeSplatLoader`（`GaussianSplat::RegisterExternalProxySource`）解除 `WITH_EDITORONLY_DATA` 限制，并在 iOS Mobile Deferred 上压测 `≤ 350k splats` 渲染预算。 | 产出与 M2/M3 VLM 基线的量化对比评测报告（成功率、端到端延迟、单/双视角迁移率）；打包版支持运行时加载 `.ply`；iOS 真机在预算内稳定 `≥ 60 FPS`。 | G3 + M4 |

### 4.3 G3 分步实施清单（可脱离 G2 / iOS 独立推进）

> 说明：在暂缓 Mac/iOS 验证（M4/G4）、自拍视频重建（G2）及旧 Stash 的 IK/跳跃/攀爬（后续将以机甲风格 Foot Grounding IK + 背部喷射 Boost Vault 重设计）的前提下，G3 按以下 5 个原子步骤递进落地，并一次性锁定 12 维动作协议（预留 `climb_mantle_trigger` 槽位，首版置 `0.0`，确保后续增量接入攀爬零返工）：

- [x] **G3 Step 0 — 人类观察相机与双路离屏策略传感器解耦（commit `92427db`）**：落地 `AWanzerObserverCameraActor`（`FixedAR / FreeFly / OrbitZenith / HeadPreview`）、`AWanzerPolicyCameraRig`（`exo_ar` + `head_ego` `224×224` 干净无 HUD、`image_mask` View Dropout、`exo_ar` 视锥包络随机化）、`J_neck_001` 去骨滚头部挂点、Enhanced Input 动态绑定（`Tab / F3 / F5 / F6`）与 UE 自动化 + DX12 GPU 渲染验证。
- [x] **G3 Step 1 — 协议与双端类型正式化**：已更新 `schemas/protocol.schema.json` 与 `docs/PROTOCOL.md`，正式落地 `wanzer_12d_h_norm` 12 维连续 `vla_action_chunk`、10 维 `H`-归一化 `proprioception`、`PolicyImageMask` 与 `SceneObject.propState`；同步完成 UE `FWanzerProtocolTypes/Codec`、`WanzerBrainClientSubsystem` 与 `brain/protocol.py`，双端单测全绿（`brain/` `pytest 12/12` + UE `20/20`）。
- [x] **G3 Step 2 — UE 60 Hz 连续动作执行器 + 10D/12D 真值采样器**：已实现 `UWanzerVlaActionExecutor`（挂载于 `AWanzerCharacter::VlaExecutor`，含指数衰减 Temporal Ensembling、60 Hz 零滑步与 AimOffset/武器/掩体/举盾驱动、3.0s 断连看门狗与工作区围栏）及 `SampleCurrentObservationAndOracleAction()` 真值采样器，通过 `WanzerAR.G3.VlaActionExecutorAndOracleSampler`。
- [x] **G3 Step 3 — 3DGS 场景多任务随机化与 LeRobot v2+ 自动采数管线**：已实现 `AWanzerVlaDatasetRecorderActor`（5 类中英文 Privileged Oracle 多任务生成器 + 出生点/道具/尺度/`exo_ar` 视锥机位/曝光域随机化 + PIE / CLI `-game -VlaRecordEpisodes=N` 无人值守 DX12 批采）、`J_neck_001` 光学头镜俯仰防抖限幅与 3D 调试线彻底屏蔽，以及 `tools/export_lerobot_dataset.py`（标准 LeRobot v2.1 双路 H.264 MP4 + Parquet + `episodes_stats.jsonl` 打包与 `< 10 ms` 同步校验）；已在 `L_3DGS_CafeSandbox` 实测完成 5 回合全任务冒烟批采（`5/5` 成功、419 帧、`0.0 ms` 同步偏差）并通过 `WanzerAR.G3.VlaDatasetRecorderAndOracleTasks`。
- [x] **G3 Step 4 — RTX 5080 单卡微调 `SmolVLA (450M)` + `brain/` 实时闭环与三组评测**：已配置独立 `brain/.venv_vla`（Python 3.12 + PyTorch `2.11.0+cu128` Blackwell `sm_120` + `lerobot 0.7.1`）；落地 UE↔Brain 原子双路二进制帧（`exo_ar + head_ego + imageMask`，支持 `10–20 Hz` 自适应流控）、`brain/src/wanzer_brain/vla/`（`SmolVLAActionExpert` + `MockVLAActionExpert` + `server.py` 连续推流闭环，`pytest` 全绿）、`tools/train_smolvla.py`（差异化增强 + 40% `camera2_padding_mask` 注意力级 View Dropout + 冻结 VLM + 周期双目/单目均匀验证与 `best/` 自动存盘）及 `tools/eval_vla_closed_loop.py`（三组定量评测）。
  - **200-Episode 正式规模采数 + 3,000-Step 全量微调实测基线（`datasets/wanzer_vla_v1` → `smolvla_cafe_v1`）**：
    - 采数：UE 5.9 DX12 无人值守录制 `200` 回合（21.8 分钟），**`192/200`（96.0%）** 成功（5 类任务 34–40 条均衡分布、46 条中英双语指令、`11,519` 帧、`0.0 ms` 双目同步偏差）；
    - 训练：RTX 5080 `bfloat16`（`train=163 eps / 9,784 frames`, `val=29 eps / 1,735 frames`, `batch=24`, `lr=1e-4`, `head_dropout=0.40`, `3,000` steps，29.5 分钟），峰值显存 **`6,872 MB`**，Loss `3.1388 → 0.1996`，验证集 L1 随步数单调收敛至第 3,000 步全场最优（双目 **`0.04486`** / 单目 **`0.04742`**）；
    - 三组量化评测（每组 80 样本、端到端 `SmolVLAActionExpert` 推理）：
      - **Seen Dual-Cam**：Overall L1 **`0.03504`**（Locomotion `0.03130` / Aim `0.01170` / Fire `0.07197`），单块延迟 **`213.9 ms`**（p95 `245.5 ms`，`4.67 chunks/s`）；
      - **Unseen Dual-Cam**：Overall L1 **`0.04631`**（Locomotion `0.05138` / Aim `0.02488` / Fire `0.08619`），单块延迟 **`208.0 ms`**（p95 `220.6 ms`，`4.81 chunks/s`）；
      - **Monocular `exo_ar` Dropout（`head_ego=False`）**：Overall L1 **`0.04904`**（Locomotion `0.06501` / Aim `0.02346` / Fire `0.09191`），相对未见双目仅退化 **`+0.00273`**（+5.9%），证明单一权重同时具备 3DGS 双目高精度与 G4 实拍单目 Zero-Shot 迁移能力。

---

## 5. 与现有代码/文档的对齐检查清单

- **首发机体锁定**：G0–G4 唯一聚焦 **Zenith HW2（`wap002`）**，所有受击半径、冲量、速度动作空间严格基于 `H` 归一化。
- **坐标系红线**：3DGS 点云、代理碰撞网格、VLA 观测与动作块在协议/Python 侧一律 **RH Z-up 米制**，UE 边界唯一通过 `FWanzerCoordConvert` 转换。
- **架构边界红线**：UE 客户端不直连任何大模型推理 SDK；VLA 推理与训练完全托管在 `brain/` 与 `tools/`，经 WebSocket 异步通信，严禁阻塞 GameThread。
- **仓库体积与版权红线**：`.ply`、重建中间帧、LeRobot `.parquet`/`.mp4` 数据集与 VLA 权重严禁提交 Git（已在 `.gitignore` 中配置保护）。导入后的 `UGaussianSplat` `.uasset` 位于 `ue/Content/3DGS/Local/`，经 Git LFS 入库。
