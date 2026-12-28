# Real2Sim 场景重建调研：3DGS 与网格方案比较（Survey & WanzerAR 选型）

> 版本：v0.2（2026-12）  
> 调研范围：实拍视频 / 多视角照片 → 仿真场景 → RGB 视觉策略与 VLA 训练。覆盖 3DGS Real2Sim、网格 Real2Sim，以及 2025–2026 工业与论文中的混合表示。  
> 关联文档：[`docs/3DGS_VLA_PIPELINE.md`](3DGS_VLA_PIPELINE.md) · [`docs/VLA_CAMERA_AND_TRAINING_SURVEY.md`](VLA_CAMERA_AND_TRAINING_SURVEY.md) · [`docs/adr/003-3dgs-interactive-world-vla-loop.md`](adr/003-3dgs-interactive-world-vla-loop.md) · [`docs/ROADMAP.md`](ROADMAP.md)

---

## 1. 核心调研结论

WanzerAR 当前规划是：把一段实拍视频重建为 **3D Gaussian Splatting（3DGS）**，导入 UE 5.9 后训练 VLA。业界 Real2Sim 也确实存在“视频 → 3D 网格场景 → 训练”的路线。对照 2025–2026 的工业管线与机器人论文，并结合 WanzerAR 已完成的 G0/G1（混合渲染与 Niagara 局部破坏）与 G3（`L_3DGS_CafeSandbox` 上 200-episode / 3,000-step `SmolVLA` 微调与实时闭环）实测进展，结论如下：

1. **业界主流是混合表示，而不是在 3DGS 与网格之间二选一。** 外观层用 3DGS（或 2DGS / PGSR 等表面正则化变体）拟合实拍 RGB；物理层用对齐网格承担碰撞、导航、刚体与关节。NVIDIA NuRec、Niantic Scaniverse、OVER、PolaRiS、GSWorld、LEGS、RoboSimGS、VR-Robo 均采用这一分工。
2. **纯网格重建仍然存在，但它主要服务几何与物理。** 常见场景包括：策略输入是点云 / 深度而非 RGB、仿真器历史上只渲染网格（如 Habitat）、任务强依赖关节物体或引擎原生重光照。这些设定与 WanzerAR G4 要迁回的 **实时摄像头 RGB** 并不相同。
3. **对 RGB 视觉策略，纯网格渲染通常会留下更大的视觉 Sim-to-Real 鸿沟——但单靠原始 3DGS 也不足以自动迁移。** RL-GSBridge、VR-Robo、LEGS 的对照实验均显示 3DGS 外观明显优于未调优网格渲染（需注意部分对照混杂了碰撞几何缺陷或渲染器/颜色校准差异）；同时 SplatSim、DISCOVERSE 与 LEGS 证明，**颜色校准与适度图像增强是与 3DGS 同等重要的第一性要素**。
4. **WanzerAR 的 AR 部署形态进一步强化“3DGS 背景 + 对齐网格物理”的合理性，但也暴露了 Tonemap 对齐风险。** 不同于传统真机机器人，G4 部署时 Zenith 机甲、VFX 与阴影仍由 UE 5.9 渲染，仅背景切换为实时摄像头 RGB；因此训练期必须保证 3DGS 背景色调与实拍相机分布对齐（重点关注 G1 为开启 `TileRendering=1` 将 `bInvertToneCurve` 设为 `false` 带来的二次 ACES 压色偏移）。
5. **对 WanzerAR 的选型：保持 3DGS 作为 VLA 训练外观层，G2 将度量碰撞/导航网格与物理质检门禁提升为与 3DGS 并列的一等交付。** 网格渲染可作为消融基线，不宜作为主训练外观。

---

## 2. 两条管线分别在做什么

两条路线的输入都可以是一段实拍视频。差别在于仿真里分别用什么承担“眼睛”和“身体”。

### 2.1 方案 A：视频 → 3DGS → 导入 UE 训练

重建目标是新视角合成。高斯点拟合拍摄照片中的颜色、高光与杂乱纹理，UE 再叠加 Zenith、Chaos 与 Niagara。物理通常另挂隐藏代理网格。WanzerAR [`docs/3DGS_VLA_PIPELINE.md`](3DGS_VLA_PIPELINE.md) 的 G0–G4 属于这条路线；目前 G0 / G1 已验证混合渲染与局部破坏，G3 已基于咖啡馆 3DGS 场景跑通 200 回合自动采数、`SmolVLA (450M)` 全量微调与 UE 实时闭环。

### 2.2 方案 B：视频 → 3D 网格场景 → 训练

重建目标是可仿真几何。常见路径是摄影测量 / MVS、神经 SDF，或从 2DGS / PGSR 渲染深度后做 TSDF 融合，再贴纹理导入 Isaac Sim、Habitat 或 UE。网格天然支持碰撞、NavMesh、关节与破坏，渲染走引擎 PBR。

### 2.3 为什么两者必须拆开看

3DGS 优化的是光度误差，不直接给出封闭碰撞表面。网格能提供接触几何，但纹理网格很难还原实拍中的视角相关高光、杂物和相机 ISP。因此 2025–2026 的 Real2Sim 系统普遍一次采集、导出两套对齐资产。

---

## 3. 业界落地现状

### 3.1 工业管线已经按“splat 看、mesh 撞”打包

| 来源 | 时间 | 重建产物 | 训练入口 | 分工 |
|---|---|---|---|---|
| NVIDIA Omniverse NuRec 手机流程 | 2025-10 | COLMAP + **3DGUT 高斯** → USDZ | Isaac Sim 5.0+ | 高斯负责外观；另加地面与代理网格做物理和阴影 |
| NVIDIA NuRec 立体相机产线 | 持续更新 | FoundationStereo 深度 + **nvblox 网格** + 3DGRUT 高斯 | Isaac Sim | 网格与高斯一起导出为机器人可用场景 |
| Niantic Scaniverse USDZ | 2026-07 | 360 视频 → **Gaussian splat + 对齐网格** | Isaac Sim / Isaac Lab | splat 提供实拍光照与杂物；mesh 提供可导航表面 |
| OVER USDZ / OverMaps360-50 | 2026-07 / 09 | 手机 / 360 扫描 → splat + 三档 LOD 碰撞网格 + 米制尺度 | Isaac Sim / MuJoCo | 同一资产服务感知与物理，并引入 **8 项自动化物理门禁认证**（垂直度 `< 2°`、splat-碰撞残差、0% 探针穿地等） |

Scaniverse 与 OVER 的表述与 WanzerAR 的需求直接对应：视觉策略的输入是相机画面，训练环境的外观与物理同样重要；网格继续承担碰撞、表面拓扑和机器人要跨越的高差，并且应从同一次重建导出、通过物理门禁验收，避免外观与物理错位。

### 3.2 机器人论文中的代表系统

| 系统 | 外观 | 物理 | 用途 | 与 WanzerAR 的关系 |
|---|---|---|---|---|
| PolaRiS | 2DGS 背景 + TRELLIS 网格物体 | TSDF 碰撞网格 + Isaac Sim | VLA 评测 | 短视频重建 + 网格物理，接近 G2 目标形态 |
| GSWorld | Gaussian-on-Mesh（GSDF） | ManiSkill 物理引擎 | 操作训练 / DAgger / RL | 外观绑定网格，便于物体运动后同步渲染 |
| LEGS | 静态 3DGS 背景 + 颜色校准 SAM3D 网格前景 | MuJoCo 网格前景 | 人形 VLA 微调 | 静动分离思路相似，但动态前景直接渲染网格（非 `prop_*.ply`），且强依赖两阶段颜色校准 |
| RoboSimGS | 静态 3DGS 背景 + ARCode 网格前景 | 可交互物体网格 + MLLM 物理/关节推理 | 零样本操作迁移 | 背景高斯、前景纹理网格 |
| VR-Robo | Planar 3DGS（表面正则化高斯） | 裁剪并后处理的地形网格 | 四足 RGB 导航 | 直接对比了 SuGaR 纹理网格基线 |
| SplatSim | 刚体绑定的 3DGS | PyBullet | RGB Diffusion Policy | 证明 GS 外观 + 图像增强可支撑零样本 RGB 迁移 |
| EmbodiedSplat | 训练时用网格渲染 | Habitat 网格（DN-Splatter + Poisson 抽出） | 导航微调 | 网格从 3DGS 抽出，服务几何导航 |
| DRAWER | Neural SDF 网格 + 3DGS 双表示 | Isaac Sim 关节 / UE 刚体 | 点云策略（含 UE 交互演示） | 重建本身含 3DGS，但机器人策略输入为点云（几何路线），未评测 RGB 策略 |
| YUBI-Real2Sim | 3DGS 背景 + TRELLIS 2.0 网格物体 | MuJoCo + CoACD | 策略排序评测 | 说明重建质量与视锥覆盖决定仿真是否可信 |

### 3.3 纯网格路线仍然成立的条件

纯网格或几何主导的 Real2Sim 在下面三类任务中仍然合理：

1. **策略不依赖 RGB 外观。** 例如 DRAWER 虽然在重建阶段同时保留了 Neural SDF 网格与 3DGS（并在 Unreal Engine 中演示了射击交互），但其机器人策略训练将 Isaac Sim 场景渲染为裁剪点云喂给 3D Diffusion Policy，真机迁移仅给予定性演示。
2. **仿真器与任务以几何导航为主。** EmbodiedSplat 用 iPhone + Polycam 扫描，经 DN-Splatter 重建并用 Poisson 抽出网格，放入 Habitat 做 ImageNav 微调。
3. **任务需要引擎原生重光照、关节或破坏。** 网格进入 UE / Isaac 后可直接走 PBR、灯光和刚体流程。

WanzerAR 的 G3 / G4 训练与迁移目标是 RGB VLA，观测对齐真实摄像头。因此主训练外观应保留 3DGS；网格负责 Zenith 站立、攀爬、掩体、NavMesh 与可交互物体的 Chaos 刚体。

---

## 4. 面向训练闭环的横向比较

| 维度 | 3DGS 外观 | 纯网格场景 | 对 WanzerAR 的含义 |
|---|---|---|---|
| RGB 与实拍接近程度 | 高，直接拟合拍摄照片（但仍需色域校准与增强） | 中低，纹理 + PBR 难还原高光、杂物与相机 ISP | G4 实拍迁移优先 3DGS，且需管好 Tonemap/曝光对齐 |
| 碰撞 / 攀爬 / NavMesh | 不能直接使用，需另提网格 | 原生支持 | 两条路线都要高质量度量网格 |
| 可交互刚体、击飞、滚落 | 需拆物体并绑定代理（或用生成网格前景） | 原生刚体 | 网格负责物理 |
| 局部压瘪、灼烧、碎屑 | Niagara 可改 splat（G1 已验证） | 网格破坏更成熟 | 视觉反馈仍适合 `prop_*.ply` + Niagara |
| 重光照、动态阴影 | 光照烘焙在颜色里 | 引擎灯光可重打 | 网格更利于光照随机化；3DGS 靠曝光/色温/色彩矩阵扰动 |
| 外推新视角 | 离开拍摄视锥后容易漂浮、发糊 | 几何更稳，外观仍可能失真 | `head_ego` 必须落在多高度拍摄视锥内 |
| 跨场景泛化 | 本质偏单场景特化 / 数据放大器，跨新场景需多场景库 | 易程序化换材质/换资产，但域差大 | G4 若要泛化到未扫描新桌面，需多场景 3DGS + 物体重组 |
| UE 5.9 集成 | 已有 `GaussianSplat` + Niagara，G0 / G1 / G3 跑通 | 原生 StaticMesh，路径更短 | 训练在桌面 RTX 5080，3DGS 链路已成熟 |
| iOS 预算 | 需压到 `≤ 350k` splats | 网格更常规 | 部署 AR 仍以实拍背景为主 |
| 采集与重建成本 | 快速预览可 `15–30 s`，但覆盖 `exo_ar + head_ego` 通常需 `1–2 min` 慢速多高度环拍 | 同等视频可出网格，弱纹理区易鼓包、常需修补 | G2 应一次标定、双资产导出并过自动化物理门禁 |

---

## 5. 定量证据

下列数字来自不同机器人、任务、渲染基线和试验次数，只能说明方向，不能横向加总成一个总分。引用时必须保留原文任务语境与混淆变量。

### 5.1 RGB 策略上，未调优网格渲染掉点明显，但 3DGS 也依赖校准与增强

| 工作 | 对照设置 | 3DGS / 混合外观 | 纹理网格 / 纯网格基线 | 关键语境与混淆变量 |
|---|---|---|---|---|
| RL-GSBridge | 视觉 RL 抓取（KUKA iiwa），仿真 → 真机 | `Small_cube`: `96.88% → 96.88%`<br>`Bear`: `87.50% → 100.00%` | `Small_cube`: `96.88% → 12.50%`<br>`Bear`: `93.75% → 25.00%` | 网格基线为 **PyBullet 默认着色网格**（非 UE PBR 或高精度摄影测量纹理） |
| VR-Robo | Unitree Go2 RGB 寻的，真机 Easy / Medium / Hard | `100%` / `93.33%` / `100%`（仿真 `100%`） | `20%` / `6.67%` / `0%`（**仿真已降至 `22.00%`**） | SuGaR 网格在弱纹理地面/墙面产生鼓包，**既拉低 PSNR（`29.73` vs `27.73`）也物理阻碍机器人移动**；掉点混杂了碰撞几何损坏与视觉差异 |
| LEGS | Unitree G1 人形 VLA（`ψ0` / `π0.5` / `GR00T N1.6`），三任务各 10 次 | 校准 3DGS 背景 + 网格前景 `60/90`（`66.7%`） | SAM3D 纯网格背景（无颜色校准）`30/90`（`33.3%`） | 衡量的是“3DGS 背景 + 两阶段颜色校准 + 固定相机曝光”整体前端收益，而非剥离校准后的纯 3DGS 单因子 |
| SplatSim | 仅用 GS 仿真 RGB 训练 Diffusion Policy（UR5，4 任务各 40 次） | 真机平均 `86.25%`（**无图像增强仅 `21%`**） | 未作为主对照 | 真机数据训练对照为 `97.5%`；证明 **3DGS 必须搭配图像增强才能兑现迁移收益** |

补充两项关键边界证据（来自 engrXiv 2026-12 预印本综述汇总）：
- **原始 3DGS 本身不足以零样本迁移**：除 SplatSim（`21% → 86.25%`）外，DISCOVERSE 的图像增强同样把真机成功率从 `55%` 拉升到 `86.5%`；但过度破坏背景纹理也会反伤策略（例如 R2R2R 中重度背景/纹理增强令 `π0-FAST` 从 `73.3%` 降至 `35.3%`）。
- **LEGS 的混合前景色域对齐值得直接借鉴**：LEGS 的动态前景物体与机器人本身是网格，作者通过“单物体线性 RGB 缩放 + 24 色卡 3×3 全局颜色校正矩阵”将前景网格与背景 3DGS 统一映射到部署相机色彩空间。

### 5.2 网格对几何任务仍然有效

- **EmbodiedSplat（ICCV 2025）**：iPhone + Polycam 扫描（单场景约 20–30 min 采集）后经 DN-Splatter + Poisson 抽出网格，放入 Habitat 微调导航策略，真机成功率绝对提升 `20–40` 个百分点，仿真与真机相关性 `0.87–0.97`。该工作训练时渲染的是网格，证明的是“个性化几何场景有助于导航迁移”。
- **DRAWER（CVPR 2025）**：视频重建 Neural SDF + 3DGS 双表示及关节结构，导入 Isaac Sim 生成轨迹并用点云训练 3D Diffusion Policy，未报告 RGB VLA 成功率。

### 5.3 3DGS 场景的验收边界与泛化预警

1. **重建质量决定仿真可信度（YUBI-Real2Sim，arXiv 2026-10 / CoRL 2026 Workshop）**：干净 3DGS 重建能复现 `8/9` 的策略排序，但绝对成功率平均仍偏差 `31.4` 个百分点。注入破洞、漂浮物后排序一致率降到 `7/9`；随机去掉 `30%` 视角后降到 `6/9`。这说明：
   - 3DGS 仿真更适合做**策略相对排序与数据放大**，不宜直接把仿真成功率等同于真机成功率；
   - PSNR / SSIM 无法单独可靠筛出不可信场景，必须结合视角覆盖、破洞、漂浮物与几何对齐做任务级验收。
2. **单场景特化 vs 跨场景泛化，以及轻量 VLA 的长程风险**：`2026-12` 预印本综述（*3D Gaussian Splatting for Robotic Real-to-Sim*, engrXiv preprint）指出：
   - 现有 3DGS Real2Sim 更多扮演**已知部署场景的数据放大器 / 个性化工具**，跨未见场景泛化证据有限（如 ReaDy-Go 未见场景仅 `70%` 静态 / `50%` 动态）；
   - 在等量分布内数据下，合成数据并非自动优于真机数据；**DREAM 论文中 `SmolVLA` 在长程任务上出现明显负向结果（`6.7%` vs `26.7%`）**；PolaRiS 亦指出需要少量仿真 co-training（约 350 条轨迹、1k steps）才能获得稳定排序。这对 WanzerAR 后续从 G3 `SmolVLA (450M)` 向 G4 实拍与复杂长程任务推进是重要预警。
3. **前馈位姿初始化尚不足以替代 COLMAP**：同一综述引用的 GASE 实测显示，在 Mip-NeRF 360 上 `COLMAP` 初始化 3DGS 的 PSNR 为 `29.24`，而 `VGGT / DA3 / Pi3` 前馈初始化仅约 `21–22`，作者判断“尚不足以实用部署”。

---

## 6. 各自的关键短板

### 6.1 3DGS 路线

1. **外观与碰撞是两套资产。** 对不齐时会出现“看见能踩、物理踩空”。多数系统因此单独维护 TSDF / 凸分解 / NavMesh 代理，但论文普遍缺乏对“视觉-碰撞错位”的量化报告。
2. **拍摄时光照被烤进颜色。** 物体挪走后，阴影和反射往往留在原地。现有操作仿真多用 2D 颜色扰动与全局曝光校准，尚无成熟的在线可重打光操作仿真方案。
3. **离开原始拍摄视锥后质量下降。** 腕部或头部近景尤其明显（插值与外推视角 PSNR 差距可达 `3–12 dB`）。GSWorld 因此没有把腕部相机用于 RL；R2S-EGO vs GaussGym（`82.5%` vs `10.0%`）也证明腿式机器人第一人称视角覆盖是首要失效点。WanzerAR 的 `head_ego` 必须落在高质量重建覆盖内。
4. **原始 3DGS 抽不出可靠表面。** 几何评测中，PGSR / 2DGS 一类表面正则化方法明显好于原版 3DGS；原版 3DGS 更适合作为外观层。

### 6.2 纯网格路线

1. **弱纹理区域容易鼓包、破洞。** 摄影测量和从高斯抽出的纹理网格都可能出现结构缺陷，既影响视觉也会卡住物理碰撞，常需后处理修补。
2. **引擎渲染分布与手机摄像头不一致。** 材质、曝光、噪声和混叠会被 RGB 策略当成任务特征。
3. **若要把外观做到接近实拍，通常还要再叠加神经渲染。** 工业管线最终仍回到“网格 + 高斯 / 神经重建”。

---

## 7. 面向 WanzerAR（Zenith HW2）的选型

结合现有进度（G0/G1 混合渲染与 Niagara 破坏已验证、G3 已在 `L_3DGS_CafeSandbox` 完成 200-episode / 3,000-step `SmolVLA` 微调与实时闭环）、UE 5.9 `GaussianSplat` 插件特性，以及 G4 要迁回的实时摄像头 AR，确定如下方案。

### 7.1 保持 3DGS 作为背景外观层，并显式管理 AR 色域/Tonemap 对齐

WanzerAR G4 的部署形态是 **UE 渲染的虚拟 Zenith + 弹道/Niagara VFX + ContactShadow 叠加在真实手机/桌面摄像头 RGB 背景上**。因为虚拟前景在 Sim 与 Real 中来自同一套 UE 资产，只要训练背景贴近实拍 RGB，视觉域差就会大幅收窄——这进一步强化了使用 3DGS 作为背景外观层的收益。

但必须正视一个 **UE 5.9 工程实证风险**：G1 为激活 `r.GaussianSplat.TileRendering=1`，被迫将所有 Proxy 设为 `bInvertToneCurve=false` 并用 `+0.35 EV` 曝光补偿（见 [`docs/3DGS_VLA_PIPELINE.md`](3DGS_VLA_PIPELINE.md) R3）。这会导致训练期 3DGS 背景经过**二次 ACES Filmic 压色**，而 G4 实时摄像头背景未经过二次压色。后续 G3→G4 迁移前必须做专项色域校准（参考 LEGS 的相机色彩映射或统一色调映射/ColorJitter 覆盖该对比度偏移）。

### 7.2 G2 把度量网格与离线重建精度做成硬交付

碰撞、攀爬 `LedgeAnchor`、掩体和 NavMesh 都依赖几何。G2 不应只导出粗糙代理，而应一次标定、双资产导出：

1. **位姿与尺度标定优先保精度**：离线高质量重建默认用 **`COLMAP`**（`VGGT` 仅作快速预览备选，避免 `29.24` vs `~21–22` PSNR 断崖）；度量尺度（红线 `< 2%`）优先使用 **iOS ARKit LiDAR 位姿/深度或桌面 ChArUco / ArUco 标定板**，单目 DA3 深度回归仅作为无标定物时的兜底，支撑面对齐 Protocol RH Z-up 米制 `Z = 0`；
2. **表面正则化重建 + TSDF 网格提取**：优先采用 **PGSR 或 2DGS + TSDF** 抽出封闭、平整的静态碰撞与导航网格（必要时对支撑平面做 RANSAC 平整化，避免 VR-Robo 式地面鼓包）；
3. **`scene_bundle.json` 完整交付**：同时记录 splat、对齐碰撞/导航网格、物体清单、拍摄相机覆盖包络与质检报告，供 G1/G3 运行时直接加载。

### 7.3 明确区分可交互物体的 `prop_*.ply` 路线与纯网格前景备选

背景使用只读 splat + 静态碰撞网格；可交互物体（如易拉罐、点唱机）继续优先采用 **独立 Chaos 刚体代理网格 + 对应 `prop_*.ply`**。需注意：**这与 LEGS / RoboSimGS / PolaRiS 等系统不同**——后者动态前景直接渲染为纹理网格（SAM3D / ARCode / TRELLIS），而 WanzerAR 保留 `prop_*.ply` 是为了支撑 G1 已验证的 **Niagara GPU 局部塑性压瘪、焦黑灼烧与高能爆裂**，并保持与 3DGS 背景一致的实拍质感。

当实拍视频中某个小物体背面/底面遮挡严重、难以干净切分 `prop_*.ply` 时，可将 **单图/多图生成网格（SAM3D / TRELLIS）+ 颜色校准** 作为 G2 刚体物体的工程备选方案。

### 7.4 正视“单场景特化 vs 跨场景泛化”，网格渲染仅作消融基线

- 若 G4 验收目标是**未曾扫描过的新桌面 Zero-Shot 迁移**，仅靠单个咖啡馆或单个自拍 3DGS 场景训练必然过拟合；需要在 G2 跑通后快速累积多场景 3DGS 资产库，并结合 Digital Cousins（随机替换/重排桌面可交互物体 + 适度曝光/色温扰动）扩充视觉多样性；
- 鉴于 DREAM 中 `SmolVLA` 在长程合成任务上的退化案例，G3/G4 在扩展到复杂多步任务时，应同步评估 `GR00T-N1.5-3B / π0.5` 及少量真机/实拍 DAgger co-training；
- 纹理网格渲染仅保留为**可选消融基线**（同场景对比 3DGS 训练 vs 网格训练迁回实拍的成功率），不替代 3DGS 作为主数据飞轮。

### 7.5 把拍摄覆盖与 OVER 风格物理门禁写入 G2 验收

1. **拍摄时长与多高度视锥覆盖**：桌面/室内正式采集建议放宽至 **`1–2 min` 慢速环拍**（锁曝光/白平衡、关闭微距自动切换），确保同时覆盖 `exo_ar` 外部视角与低机位 `head_ego` 头部视角高度；`15–30 s` 仅适用于无 `head_ego` 外推的快速冒烟；
2. **自动化物理与对齐门禁（借鉴 OVER 8 项认证）**：
   - 垂直度/地平倾斜 `< 2°`，度量尺度误差 `< 2%`；
   - `splat ↔ collision` 视觉表面与碰撞网格对齐残差校验（消除“看见能踩、物理踩空”）；
   - 可行走支撑面落球/探针测试 `0%` 穿地掉落，接触穿透受控；
3. **光照与外观随机化边界**：继续用曝光、色温与适度 ColorJitter（不把原版 3DGS 当作可重打光资产，同时避免 R2R2R 式过度破坏语义纹理的强增强）；
4. **任务级重建验收**：除 PSNR/SSIM 外，必须人工/脚本核验工作区与 `head_ego` 视锥内无严重破洞与漂浮物。

---

## 8. 参考资料

1. **NVIDIA — Reconstruct a Scene in Isaac Sim Using Only a Smartphone**：[NVIDIA Technical Blog, 2025-10-23](https://developer.nvidia.com/blog/reconstruct-a-scene-in-nvidia-isaac-sim-using-only-a-smartphone/)；立体相机产线见 [NuRec stereo workflow](https://docs.nvidia.com/nurec/reconstruct/generate-robotics-scenes-from-stereo-camera-data)
2. **Niantic Spatial — Scaniverse USDZ Export**：[Addressing the Robotics Sim-to-Real Gap with USDZ Export, 2026-07-06](https://www.nianticspatial.com/blog/usdz-scaniverse)
3. **OVER — USDZ Export & OverMaps360-50 Physics Certification**：[Turn Any Real-World Space Into a Robot Training Ground For Free (2026-07-17)](https://www.overthereality.ai/blog/usdz)；8 项物理门禁见 [Introducing OverMaps360-50 (2026-09-30)](https://www.overthereality.ai/blog/introducing-overmaps360-50)
4. **PolaRiS**：[Scalable Real-to-Sim Evaluations for Generalist Robot Policies (arXiv:2512.16881)](https://arxiv.org/abs/2512.16881)
5. **RL-GSBridge**：[3D Gaussian Splatting Based Real2Sim2Real Method for Robotic Manipulation Learning (arXiv:2409.20291)](https://arxiv.org/abs/2409.20291)
6. **SplatSim**：[Zero-Shot Sim2Real Transfer of RGB Manipulation Policies Using Gaussian Splatting](https://splatsim.github.io/)
7. **VR-Robo**：[A Real-to-Sim-to-Real Framework for Visual Robot Navigation and Locomotion (arXiv:2502.01536)](https://arxiv.org/abs/2502.01536)
8. **LEGS**：[Fine-Tuning Teleop-Free VLAs for Humanoid Loco-manipulation in an Embodied Gaussian Splatting World (arXiv:2606.01458)](https://arxiv.org/abs/2606.01458)
9. **RoboSimGS**：[High-Fidelity Simulated Data Generation for Real-World Zero-Shot Robotic Manipulation Learning with Gaussian Splatting (arXiv:2510.10637)](https://arxiv.org/abs/2510.10637)
10. **GSWorld**：[Closed-Loop Photo-Realistic Simulation Suite for Robotic Manipulation (arXiv:2510.20813)](https://arxiv.org/abs/2510.20813)
11. **DRAWER**：[Digital Reconstruction and Articulation With Environment Realism (CVPR 2025, arXiv:2504.15278)](https://arxiv.org/abs/2504.15278)
12. **EmbodiedSplat**：[Personalized Real-to-Sim-to-Real Navigation with Gaussian Splats from a Mobile Device (ICCV 2025, arXiv:2509.17430)](https://gchhablani.github.io/embodied-splat/)
13. **YUBI-Real2Sim**：[3DGS Scene Verification for Reliable Policy Evaluation (arXiv:2610.17521, CoRL 2026 Workshop)](https://arxiv.org/abs/2610.17521)
14. **Survey（Preprint）**：[3D Gaussian Splatting for Robotic Real-to-Sim: Methods, Evaluation, and Challenges (engrXiv Preprint, 2026-12-16)](https://doi.org/10.31224/9111)
15. **表面正则化高斯与 TSDF 网格提取**：**2DGS** [2D Gaussian Splatting for Geometrically Accurate Radiance Fields (arXiv:2403.17888)](https://arxiv.org/abs/2403.17888) · **PGSR** [Planar-based Gaussian Splatting for Efficient and High-Fidelity Surface Reconstruction (arXiv:2406.06521)](https://arxiv.org/abs/2406.06521)
